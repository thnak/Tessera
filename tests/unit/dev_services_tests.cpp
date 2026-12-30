// SPDX-License-Identifier: MIT

// A dev session with an app's C++ behind it (tools/dev): observables and their changes, calls,
// awaited async calls that answer later, `bind::` handlers, a `VirtualList` over service rows,
// the app's router, and C++ state that survives a reload. The bridge registrations here are what
// `tessera_dev_bridge` writes (dev_bridge_gen_tests checks that).

#include "dev_commands.hpp"
#include "dev_session.hpp"
#include "tessera/appfw/service_id.hpp"
#include "tessera/runtime/task_time.hpp"
#include "tessera/testing/err_stream.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace dev = tessera::dev;
namespace bridge = tessera::dev::bridge;
namespace appfw = tessera::appfw;
namespace runtime = tessera::runtime;
namespace fs = std::filesystem;

int failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "dev_services: " << message << "\n";
        ++failures;
    }
}

struct Row {
    int id = 0;
    std::string title;
    bool operator==(const Row&) const = default;
};

class Api {
public:
    static constexpr appfw::ServiceId kServiceId = appfw::service_id("demo.api");

    explicit Api(tessera::ui::UpdateScheduler& scheduler)
        : rows_(scheduler, {{1, "first"}}),
          picked_(scheduler, "none"),
          typed_(scheduler, "") {}

    [[nodiscard]] appfw::Observable<std::vector<Row>>& rows() noexcept {
        return rows_;
    }
    [[nodiscard]] appfw::Observable<std::string>& picked() noexcept {
        return picked_;
    }
    [[nodiscard]] appfw::Observable<std::string>& typed() noexcept {
        return typed_;
    }
    void add(const std::string& title) {
        std::vector<Row> rows = rows_.get();
        rows.push_back({static_cast<int>(rows.size()) + 1, title});
        rows_.set(std::move(rows));
    }
    void pick(int id) {
        picked_.set("picked " + std::to_string(id));
    }
    void type(const std::string& text) {
        typed_.set(text);
    }
    runtime::Task<std::string> load(runtime::TaskContext context, std::string key) {
        (void)co_await runtime::delay(context, 0.5);
        if (key == "bad") {
            throw std::runtime_error("no such key");
        }
        co_return "loaded " + key;
    }

private:
    appfw::Observable<std::vector<Row>> rows_;
    appfw::Observable<std::string> picked_;
    appfw::Observable<std::string> typed_;
};

template<class T> bridge::Value to_Row(const T& value) {
    tessera::compiler::eval::Record record;
    record.type = "Row";
    record.fields.push_back({"id", bridge::to_int(value.id)});
    record.fields.push_back({"title", bridge::to_string(value.title)});
    return bridge::Value::of_record(std::move(record));
}

const auto nothing = [](const auto&) { return bridge::Value::null(); };

void register_bridges(bridge::Registry& registry) {
    registry.observable<Api>(
        "demo::Api", "rows", [](auto& s, std::string_view) -> auto& { return s.rows(); },
        bridge::to_list([](const auto& v) { return to_Row(v); }));
    registry.observable<Api>(
        "demo::Api", "picked", [](auto& s, std::string_view) -> auto& { return s.picked(); },
        bridge::to_string);
    registry.observable<Api>(
        "demo::Api", "typed", [](auto& s, std::string_view) -> auto& { return s.typed(); },
        bridge::to_string);
    registry.method<Api>("demo::Api", "add", &Api::add, nothing, bridge::from_string);
    registry.method<Api>("demo::Api", "pick", &Api::pick, nothing, bridge::from_number);
    registry.async_method<Api>("demo::Api", "load", &Api::load, bridge::to_string,
                               bridge::from_string);
}

class DemoApp final : public dev::App {
public:
    explicit DemoApp(const dev::AppContext& context)
        : api_(context.scheduler) {
        (void)services_.provide<Api>(api_);
        (void)services_.freeze();
    }
    appfw::ServiceContext& services() override {
        return services_;
    }
    bool native(const dev::NativeEvent& event) override {
        if (event.binding != "typed") {
            return false;
        }
        api_.type(std::string(event.value));
        return true;
    }

private:
    Api api_;
    appfw::ServiceContext services_;
};

std::unique_ptr<dev::App> make_demo(const dev::AppContext& context, std::string&) {
    return std::make_unique<DemoApp>(context);
}

constexpr std::string_view kManifest = R"json({"version":1,"services":[{
  "id":"demo.api","name":"Api","cpp":{"type":"demo::Api","header":"api.hpp"},
  "methods":[{"name":"add","params":[{"name":"title","type":"string"}],"returns":"void"},
    {"name":"pick","params":[{"name":"id","type":"int"}],"returns":"void"},
    {"name":"load","params":[{"name":"key","type":"string"}],"returns":"string","async":true}],
  "observables":[{"name":"rows","type":"list<Row>"},{"name":"picked","type":"string"},
    {"name":"typed","type":"string"}]}]})json";

constexpr std::string_view kApp =
    R"tsx(import { useState, useService, useObservable } from "tessera";
type Row = { id: int; title: string };
function Line({ rowId, title, onPick }: { rowId: int; title: string; onPick: (id: int) => void }): Node {
  return (<View onClick={() => onPick(rowId)}><Text>{title}</Text></View>);
}
export function App(): Node {
  const api = useService<Api>();
  const rows = useObservable(api.rows);
  const picked = useObservable(api.picked);
  const typed = useObservable(api.typed);
  const [out, setOut] = useState<string>("idle");
  const [both, setBoth] = useState<string>("-");
  // Note: bind::typed
  const onTyped = (e: TextChangeEvent): void => {};
  const load = async () => {
    try {
      const a = await api.load("a");
      setOut(a);
      const b = await api.load("bad");
      setOut(b);
    } catch (e) {
      setOut(e.message);
    }
  };
  return (<View>
    <VirtualList itemSize={20}>
      {rows.map((r) => (<Line key={r.id} rowId={r.id} title={r.title} onPick={(id: int) => api.pick(id)} />))}
    </VirtualList>
    <Text>{picked}</Text>
    <Text>typed {typed}</Text>
    <Text>{out}</Text>
    <Text>{both}</Text>
    <TextInput aria-label="field" value={typed} onChange={onTyped} />
    <Button label="add" onClick={() => api.add("second")} />
    <Button label="load" onClick={load} />
    <Button label="both" onClick={() => Promise.all([api.load("p"), api.load("q")])
                                   .then(([p, q]) => setBoth(`${p}+${q}`))
                                   .catch((e) => setBoth(e.message))} />
  </View>);
}
)tsx";

void write_file(const fs::path& path, std::string_view text) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
}

std::string read_back(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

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

void test_services(const fs::path& root) {
    write_file(root / "tessera.json", R"({"app":{"entry":"ui/App.tsx","namespace":"dev.demo"}})");
    write_file(root / "ui/services.json", kManifest);
    write_file(root / "ui/App.tsx", kApp);
    dev::DevOptions options;
    options.project = root;
    options.backend = "null";
    options.program = {&make_demo, &register_bridges, nullptr};
    auto opened = dev::DevSession::open(std::move(options));
    expect(opened.has_value(), "the session opens: " + (opened ? std::string() : opened.error()));
    if (!opened) {
        return;
    }
    dev::DevSession& session = **opened;
    expect(session.running(), "the project builds");
    for (const dev::DevDiagnostic& entry : session.diagnostics()) {
        expect(false, "unexpected " + entry.code + ": " + entry.message);
    }
    if (!session.running()) {
        return;
    }
    expect(shows(session, "first") && shows(session, "none"), "observables are read");

    expect(session.click_text("add").empty() && shows(session, "second"),
           "a call changes the list and the tree follows");
    expect(session.click_text("second").empty() && shows(session, "picked 2"),
           "a row callback passes its argument");

    expect(session.click_text("load").empty() && shows(session, "idle"),
           "an awaited call that has not answered leaves the run suspended");
    expect(session.advance(600).empty() && shows(session, "loaded a"),
           "the answer resumes it inside `try`");
    expect(session.advance(600).empty() && shows(session, "no such key"),
           "a thrown error reaches `catch`");
    expect(session.click_text("both").empty() && session.advance(600).empty() &&
               shows(session, "loaded p+loaded q"),
           "a join waits for every call");

    const auto tree = session.snapshot();
    for (const auto& node : tree->nodes) {
        if (node.name == "field") {
            expect(session.click_at(node.bounds.x + 2.0F, node.bounds.y + 2.0F).empty(),
                   "the field is pressed");
        }
    }
    expect(session.type("abc").empty() && shows(session, "typed abc"),
           "a bind:: handler reaches the app");

    write_file(root / "ui/App.tsx", std::string(kApp) + "\n// edited\n");
    expect(session.reload() && shows(session, "second") && shows(session, "picked 2") &&
               shows(session, "loaded p+loaded q"),
           "a reload keeps the services and the cells");
}

// A mock in the app's dev binary: opt-in by id, one method and one observable replaced, the rest
// stays the real C++.
void test_override(const fs::path& root) {
    write_file(root / "tessera.json", R"({"app":{"entry":"ui/App.tsx","namespace":"dev.demo"}})");
    write_file(root / "ui/services.json", kManifest);
    write_file(root / "ui/App.tsx", kApp);
    write_file(root / "mocks/api.mock.ts", R"ts(export default defineMock({
  interface: "demo.api",
  methods: {
    load: (args, ctx) => ({ error: { code: "E_DOWN", message: "mocked " + args[0] } }),
  },
  observables: {
    picked: (args, ctx) => ({ value: "real was " + ctx.real }),
  },
});
)ts");
    for (const bool override_on : {false, true}) {
        dev::DevOptions options;
        options.project = root;
        options.backend = "null";
        options.program = {&make_demo, &register_bridges, nullptr};
        if (override_on) {
            options.mock_overrides = {"demo.api"};
        }
        auto opened = dev::DevSession::open(std::move(options));
        expect(opened.has_value() && (*opened)->running(), "the app runs beside its mock");
        if (!opened || !(*opened)->running()) {
            return;
        }
        dev::DevSession& session = **opened;
        if (!override_on) {
            expect(shows(session, "none"), "without --mock the real service answers");
            continue;
        }
        expect(shows(session, "real was none"), "a mocked observable reads ctx.real");
        expect(session.click_text("add").empty() && shows(session, "second"),
               "an unmocked method stays real");
        expect(session.click_text("second").empty() && shows(session, "real was picked 2"),
               "and the real value still reaches the mock");
        expect(session.click_text("load").empty() && shows(session, "mocked a"),
               "a mocked async method fails as the mock says");
    }
}

} // namespace

// A window-like run: whole lists scroll, the app fills its viewport, and a screenshot does not
// wait for the GPU inside the command.
void test_live(const fs::path& root) {
    write_file(root / "tessera.json",
               R"({"app":{"entry":"ui/App.tsx","namespace":"dev.scroll"},
                   "window":{"width":200,"height":120}})");
    write_file(root / "ui/App.tsx", R"tsx(
export function App(): Node {
  return (<View className="page">
    <VirtualList className="rows" itemSize={20}>
      {["r1", "r2", "r3", "r4", "r5", "r6", "r7", "r8", "r9", "r10"].map((r) => (
        <View key={r}><Text>{r}</Text></View>))}
    </VirtualList>
  </View>);
}
)tsx");
    write_file(root / "ui/app.css",
               ".page, .rows { display: flex; flex-direction: column; flex-grow: 1; "
               "min-height: 0px; }\n");
    write_file(root / "ui/App.tsx", "import \"./app.css\";\n" + read_back(root / "ui/App.tsx"));
    dev::DevOptions options;
    options.project = root;
    options.backend = "null";
    options.live = true;
    auto opened = dev::DevSession::open(std::move(options));
    expect(opened.has_value() && (*opened)->running(), "the live session runs");
    if (!opened || !(*opened)->running()) {
        return;
    }
    dev::DevSession& session = **opened;
    expect(session.scroll(10.0F, 10.0F, 0.0F, 50.0F).empty(), "the list scrolls");
    expect(!session.scroll(10.0F, 10.0F, 0.0F, -500.0F).empty() ||
               !session.scroll(10.0F, 10.0F, 0.0F, -500.0F).empty(),
           "and stops at its start");

    const fs::path png = root / "shot.png";
    expect(session.screenshot(png).empty() && session.screenshot_pending(),
           "a live screenshot only starts");
    const auto done = session.poll_screenshot();
    expect(done.has_value() && done->empty() && fs::exists(png), "the poll writes it");

    const dev::DevReply reply =
        dev::handle_request(session, R"({"protocolVersion":1,"id":"7","cmd":"scroll","dy":30})");
    expect(reply.line.find("\"ok\":true") != std::string::npos, "scroll is a command");
    const std::string failed =
        dev::failed_reply(R"({"protocolVersion":1,"id":"9","cmd":"screenshot"})", "no disk");
    expect(failed.find("\"9\"") != std::string::npos && failed.find("no disk") != std::string::npos,
           "a late failure answers the same request");
}

int main() {
    const fs::path root = fs::temp_directory_path() / "tessera-dev-services-test";
    std::error_code error;
    fs::remove_all(root, error);
    test_services(root);
    fs::remove_all(root, error);
    test_live(root);
    fs::remove_all(root, error);
    test_override(root);
    fs::remove_all(root, error);
    return failures == 0 ? 0 : 1;
}
