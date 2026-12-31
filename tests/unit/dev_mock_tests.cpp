// SPDX-License-Identifier: MIT

// The dev session's mock services (tools/dev/mock, docs/specs/studio-mock-services-v1.md): what a
// mock script runs, what it is refused with and where, binding, results, errors, unmocked members,
// delayed replies, `ctx`, limits, saved sessions, reload and the trace.

#include "dev_commands.hpp"
#include "dev_session.hpp"
#include "mock/module.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/input.hpp"

#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

namespace {

namespace dev = tessera::dev;
namespace mock = tessera::dev::mock;
namespace fs = std::filesystem;

int failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "dev_mock: " << message << "\n";
        ++failures;
    }
}

void write_file(const fs::path& path, std::string_view text) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
}

// Runs `body` as the one method of a mock and returns its `value` as JSON, or the failure code.
std::string evaluate(std::string_view body) {
    const std::string source = "export default defineMock({ interface: \"t.t\", methods: { "
                               "run: (args, ctx) => {" +
                               std::string(body) + "} } });";
    mock::Random random;
    auto module = mock::Module::load(source, random);
    if (!module) {
        return module.error().front().code + " " + module.error().front().message;
    }
    mock::Interpreter& interpreter = (*module)->interpreter();
    interpreter.set_random(&random);
    interpreter.begin(100'000);
    try {
        const mock::Value result =
            interpreter.call((*module)->methods().get("run"), std::span<const mock::Value>{});
        const auto json = mock::to_json(result);
        interpreter.end();
        return json ? mock::canonical_json(*json) : json.error();
    } catch (const mock::Failure& failure) {
        return failure.code + " " + failure.message;
    }
}

void expect_value(std::string_view body, std::string_view wanted) {
    const std::string got = evaluate(body);
    expect(got == wanted, "`" + std::string(body) + "` gave " + got);
}

void test_language() {
    expect_value(
        "let n: int = 0; for (let i = 0; i < 4; i++) { if (i === 2) { continue; } n += i; }"
        " return n;",
        "4");
    expect_value(
        "let n = 3; let out = \"\"; while (n > 0) { out = `${out}${n}`; --n; } return out;",
        R"("321")");
    expect_value("const items = [3, 1, 2]; items.push(4); items.sort((a, b) => a - b);"
                 " return items.map((x) => x * 2).filter((x) => x > 2).join(\"-\");",
                 R"("4-6-8")");
    expect_value("const row = { id: 1, tags: [\"a\"] }; row.tags.push(\"b\");"
                 " const next = { ...row, id: row.id + 1 }; delete next.tags; return next;",
                 R"({"id":2})");
    expect_value("function fact(n) { return n < 2 ? 1 : n * fact(n - 1); } return fact(5);", "120");
    expect_value("const key = \"b\"; switch (key) { case \"a\": return 1; case \"b\": return 2; "
                 "default: return 3; }",
                 "2");
    expect_value("try { throw new Error(\"no\"); } catch (e) { return e.message; }",
                 R"("the mock threw: no")");
    expect_value("return { keys: Object.keys({ a: 1, b: 2 }), n: Math.max(1, 5, 2),"
                 " j: JSON.parse(\"[1,2]\").reduce((s, x) => s + x, 0), u: undefined,"
                 " t: typeof \"x\", o: \"abc\".toUpperCase().slice(1) };",
                 R"({"j":3,"keys":["a","b"],"n":5,"o":"BC","t":"string"})");
    expect_value(
        "const [head, tail] = [1, 2]; return head;",
        "TESSERA_MOCK_SYNTAX array destructuring is only supported as `const [a, b] = await "
        "Promise.all([...])` in an async handler (TESSERA_JSX_SUBSET_STATEMENT)");
    expect(evaluate("while (true) {} return 1;").starts_with("TESSERA_MOCK_TIMEOUT"),
           "an endless loop stops");
    expect(evaluate("let s = \"x\"; for (;;) { s = s + s; }").starts_with("TESSERA_MOCK_"),
           "a string that doubles stops");
    expect(evaluate("return [1].frobnicate();").starts_with("TESSERA_MOCK_HANDLER_ERROR"),
           "a missing method is named");
}

struct Refusal {
    std::string_view source;
    std::string_view code;
    std::uint32_t line;
    std::uint32_t column;
};

void test_refusals() {
    const Refusal cases[] = {
        {"import x from \"y\";", "TESSERA_MOCK_IMPORT_UNSUPPORTED", 1, 1},
        {"const f = async () => 1;", "TESSERA_MOCK_ASYNC_UNSUPPORTED", 1, 11},
        {"class A {}", "TESSERA_MOCK_SYNTAX", 1, 1},
        {"export default defineMock({ interface: \"a.b\", methods: {\n  go: () => fetch(\"x\") } "
         "});",
         "TESSERA_MOCK_SANDBOX_VIOLATION", 2, 13},
        {"const d = eval(\"1\");", "TESSERA_MOCK_DYNAMIC_CODE", 1, 11},
        {"const d = missing;", "TESSERA_MOCK_SYNTAX", 1, 11},
        {"const d = 1;", "TESSERA_MOCK_EXPORT_MISSING", 1, 1},
    };
    for (const Refusal& refusal : cases) {
        mock::Random random;
        const auto module = mock::Module::load(std::string(refusal.source), random);
        const bool refused = !module && !module.error().empty();
        expect(refused, "refused: " + std::string(refusal.source));
        if (!refused) {
            continue;
        }
        const mock::Problem& first = module.error().front();
        expect(first.code == refusal.code &&
                   (refusal.code == "TESSERA_MOCK_EXPORT_MISSING" ||
                    (first.line == refusal.line && first.column == refusal.column)),
               std::string(refusal.source) + ": " + first.code + " " + std::to_string(first.line) +
                   ":" + std::to_string(first.column));
    }
    // TypeScript types of any shape are erased.
    expect(mock::Module::load("type Row = { id: int; name?: string } | null;\n"
                              "interface Ctx extends Base<Row[]> { at(n: int): Row }\n"
                              "const rows: Record<string, Row[]> = {};\n"
                              "export default defineMock({ interface: \"a.b\", methods: {\n"
                              "  go(args: unknown[], ctx: Ctx): { value: Row } {\n"
                              "    return { value: rows[\"a\"] as unknown as Row }; } } });",
                              *std::make_unique<mock::Random>())
               .has_value(),
           "type annotations are accepted");
}

constexpr std::string_view kServices =
    R"({"version":1,"services":[{"id":"demo.shop","name":"ShopService",)"
    R"("cpp":{"type":"demo::ShopService","header":"shop.hpp"},)"
    R"("methods":[{"name":"buy","params":[{"name":"n","type":"int"}],"returns":"void"},)"
    R"({"name":"clear","params":[],"returns":"void"},)"
    R"({"name":"load","params":[],"returns":"string","async":true},)"
    R"({"name":"total","params":[],"returns":"int","async":true}],)"
    R"("observables":[{"name":"info","type":"Info"},{"name":"rows","type":"list<Info>"}]}]})";

constexpr std::string_view kApp =
    "import { useService, useObservable } from \"tessera\";\n"
    "type Info = { title: string; count: int; };\n"
    "export function App(): Node {\n"
    "  const shop = useService<ShopService>();\n"
    "  const info = useObservable(shop.info);\n"
    "  const rows = useObservable(shop.rows);\n"
    "  const [busy, setBusy] = useState<string>(\"idle\");\n"
    "  const [sum, setSum] = useState<int>(-1);\n"
    "  const load = async () => {\n"
    "    setBusy(\"loading\");\n"
    "    try { const text = await shop.load(); setBusy(text); }\n"
    "    catch (e) { setBusy(e); }\n"
    "  };\n"
    "  const add = async () => {\n"
    "    try { const n = await shop.total(); setSum(n); } catch (e) { setBusy(e); }\n"
    "  };\n"
    "  return (<View><Text>{info.title} {info.count}</Text><Text>state {busy}</Text>\n"
    "    <Text>sum {sum}</Text>\n"
    "    {rows.map((row) => <Text key={row.title}>row {row.title}</Text>)}\n"
    "    <Button label=\"buy\" onClick={() => shop.buy(2)} />\n"
    "    <Button label=\"clear\" onClick={() => shop.clear()} />\n"
    "    <Button label=\"load\" onClick={load} />\n"
    "    <Button label=\"total\" onClick={add} /></View>);\n"
    "}\n";

constexpr std::string_view kMock = R"ts(const ROWS = [{ title: "tea", count: 1 }];
export default defineMock({
  interface: "demo.shop",
  methods: {
    buy: (args, ctx) => {
      ctx.session.count = (ctx.session.count ?? 0) + args[0];
      return { value: null };
    },
    load: (args, ctx) => ctx.callIndex === 0
      ? { error: { code: "E_DOWN", message: "the shop is down" }, delayMs: 500 }
      : { value: `ready at ${ctx.nowMs}`, delayMs: 500 },
  },
  observables: {
    info: (args, ctx) => ({ value: { title: "cart", count: ctx.session.count ?? 0 } }),
    rows: () => ({ value: ROWS }),
  },
});
)ts";

bool shows(const dev::DevSession& session, std::string_view text) {
    const auto tree = session.snapshot();
    if (!tree) {
        return false;
    }
    for (const auto& node : tree->nodes) {
        if (node.text == text) {
            return true;
        }
    }
    return false;
}

bool reports(const dev::DevSession& session, std::string_view code, std::string_view part = {}) {
    for (const dev::DevDiagnostic& entry : session.diagnostics()) {
        if (entry.code == code && entry.message.find(part) != std::string::npos) {
            return true;
        }
    }
    return false;
}

std::string ask(dev::DevSession& session, std::string_view command) {
    const std::string line = R"({"id":"1","cmd":")" + std::string(command) + R"("})";
    return dev::handle_request(session, line).line;
}

bool has(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

void test_session(const fs::path& root) {
    write_file(root / "tessera.json", R"({"app":{"entry":"ui/App.tsx","namespace":"dev.mock"}})");
    write_file(root / "ui/services.json", kServices);
    write_file(root / "ui/App.tsx", kApp);
    write_file(root / "mocks/shop.mock.ts", kMock);
    dev::DevOptions options;
    options.project = root;
    options.backend = "null";
    auto opened = dev::DevSession::open(options);
    expect(opened.has_value() && (*opened)->running(), "a mocked screen builds");
    if (opened) {
        for (const dev::DevDiagnostic& entry : (*opened)->diagnostics()) {
            tessera::testing::err() << entry.code << ": " << entry.message << "\n";
        }
    }
    if (!opened || !(*opened)->running()) {
        return;
    }
    dev::DevSession& session = **opened;
    expect(shows(session, "cart 0") && shows(session, "row tea"), "the observables are the mock's");
    expect(session.click_text("buy").empty() && shows(session, "cart 2"),
           "a call changes what an observable reads");
    expect(session.save_state("two").empty(), "the state saves");
    expect(session.click_text("buy").empty() && shows(session, "cart 4"), "and again");

    expect(session.click_text("load").empty() && shows(session, "state loading"),
           "a delayed reply leaves the loading state on screen");
    expect(session.advance(499).empty() && shows(session, "state loading"), "until it is due");
    expect(session.advance(1).empty() && shows(session, "state the shop is down"),
           "an error reaches the handler's catch");
    expect(session.click_text("load").empty() && session.advance(500).empty() &&
               shows(session, "state ready at 500"),
           "callIndex and nowMs reach the handler");

    expect(session.click_text("total").empty() && shows(session, "sum 0"),
           "an unmocked awaited method answers the default");
    expect(session.click_text("clear").empty(), "an unmocked call is accepted");

    const std::string trace = ask(session, "mocks.trace");
    expect(has(trace, R"("schema":1)") && has(trace, R"("method":"buy","args":[2])") &&
               has(trace, R"("code":"E_DOWN")") &&
               has(trace, R"("method":"clear","args":[],"response":null,"simTimeMs":1000,)"
                          R"("unmocked":true)"),
           "the trace records calls in order: " + trace);
    const std::string list = ask(session, "mocks.list");
    expect(has(list, R"("path":"mocks/shop.mock.ts")") && has(list, R"("status":"bound")"),
           "the list shows the binding: " + list);

    expect(session.load_state("two").empty() && shows(session, "cart 2"),
           "a saved state holds ctx.session");
    expect(session.click_text("load").empty() && session.advance(500).empty() &&
               shows(session, "state the shop is down"),
           "and the counters: callIndex starts over");

    // A save applies; the session stays.
    std::string edited(kMock);
    edited.replace(edited.find("\"cart\""), 6, "\"bag\"");
    write_file(root / "mocks/shop.mock.ts", edited);
    expect(session.changed_on_disk() && session.reload() && shows(session, "bag 2"),
           "an edited mock applies over its session");
    session.reset_mocks();
    expect(shows(session, "bag 0"), "a reset forgets the session");

    // A bad file, a wrong type and an unknown member are named; the screen stays.
    write_file(root / "mocks/shop.mock.ts", "export default defineMock({\n  interface: 3x");
    expect(session.reload() && session.running() &&
               reports(session, "TESSERA_MOCK_SYNTAX", "mocks/shop.mock.ts:2:"),
           "a syntax error names its place");
    edited = std::string(kMock);
    edited.replace(edited.find("value: ROWS"), 11, "value: 7");
    write_file(root / "mocks/shop.mock.ts", edited);
    expect(session.reload() && reports(session, "TESSERA_MOCK_SYNTAX", "`rows` is not a"),
           "a value of the wrong type is named");
    edited = std::string(kMock);
    edited.replace(edited.find("    buy:"), 8, "    nope:");
    write_file(root / "mocks/shop.mock.ts", edited);
    expect(session.reload() && reports(session, "TESSERA_MOCK_METHOD_UNKNOWN", "nope"),
           "an unknown method is named");
    write_file(root / "mocks/shop.mock.ts", kMock);
    write_file(root / "mocks/twin.mock.ts", kMock);
    expect(session.reload() && reports(session, "TESSERA_MOCK_DUPLICATE_INTERFACE"),
           "two mocks of one interface are refused");
    fs::remove(root / "mocks/twin.mock.ts");
    fs::remove(root / "ui/services.json");
    expect(!session.reload() || reports(session, "TESSERA_MOCK_INTERFACE_UNKNOWN"),
           "without a manifest a mock is unbound");
}

// The sample's tracked sources only. A native build of samples/notes stages a copy of the component
// library into its gitignored packages/, which the project loader prefers over the checkout's; a
// copy left from an older build would decide this test.
void copy_sample(const fs::path& from, const fs::path& to) {
    fs::create_directories(to);
    fs::copy_file(from / "tessera.json", to / "tessera.json");
    for (const char* folder : {"ui", "mocks", "locales"}) {
        fs::copy(from / folder, to / folder, fs::copy_options::recursive);
    }
}

// The example mock of samples/notes over the sample's own screens: its rows show, and Ctrl+S
// leaves the save error on the status bar.
void test_notes_sample(const fs::path& base) {
    dev::DevOptions options;
    options.project = base / "notes";
    options.backend = "null";
    options.state_dir = base / "notes-state";
    copy_sample(fs::path(TESSERA_DEV_MOCK_SAMPLES) / "notes", options.project);
    auto opened = dev::DevSession::open(options);
    expect(opened.has_value() && (*opened)->running(), "samples/notes builds under its mock");
    if (!opened || !(*opened)->running()) {
        return;
    }
    dev::DevSession& session = **opened;
    expect(shows(session, "Shopping list") && !shows(session, "Save failed"),
           "the mock's rows show");
    expect(session.key("s", static_cast<std::uint32_t>(tessera::ui::Modifier::Control)).empty() &&
               shows(session, "Save failed"),
           "Ctrl+S fails to save");
    for (const dev::DevDiagnostic& entry : session.diagnostics()) {
        expect(!entry.code.starts_with("TESSERA_MOCK_"), entry.code + ": " + entry.message);
    }
}

} // namespace

int main() {
    const fs::path base = fs::temp_directory_path() / "tessera_dev_mock";
    std::error_code ignored;
    fs::remove_all(base, ignored);
    test_language();
    test_refusals();
    test_session(base / "shop");
    test_notes_sample(base);
    fs::remove_all(base, ignored);
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    return 0;
}
