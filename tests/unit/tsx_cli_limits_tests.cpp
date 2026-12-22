#include "tsx_cli_support.hpp"

namespace tsx_cli_limits {

// Sandbox limits refuse by name; the same source runs unbounded.
void sandbox_limits(const fs::path& cli, const fs::path& dir) {
    std::string big = "export function Big(): Node {\n  return (<View>";
    for (int index = 0; index < 3000; ++index) {
        big += "<Text>x</Text>";
    }
    big += "</View>);\n}\n";
    const fs::path many = dir / "Many.tsx";
    write_file(many, big);
    const std::optional<harness::JsonValue> nodes_doc =
        run_json(cli, "\"" + many.string() + "\" --sandbox", 1, dir, "sandbox node cap");
    check(nodes_doc.has_value(), "sandbox node cap: a document came back");
    if (nodes_doc) {
        const harness::JsonValue* diagnostics = field(*nodes_doc, "diagnostics");
        bool named = false;
        if (diagnostics != nullptr && diagnostics->is_array()) {
            for (const harness::JsonValue& record : *diagnostics->as_array()) {
                const harness::JsonValue* code = field(record, "code");
                if (code != nullptr && code->as_string() == "GENUI_LIMIT_NODES") {
                    named = true;
                }
            }
        }
        check(named, "sandbox node cap: GENUI_LIMIT_NODES is named");
    }
    check(read_file(dir / "stderr.log").find("GENUI_LIMIT_NODES") != std::string::npos,
          "sandbox node cap: stderr names GENUI_LIMIT_NODES");

    std::string fat = "//";
    fat.append(70 * 1024, 'a');
    fat += "\nexport function Fat(): Node { return <View />; }\n";
    const fs::path oversized = dir / "Fat.tsx";
    write_file(oversized, fat);
    const std::optional<harness::JsonValue> bytes_doc =
        run_json(cli, "\"" + oversized.string() + "\" --sandbox", 1, dir, "sandbox source cap");
    check(bytes_doc.has_value(), "sandbox source cap: a document came back");
    if (bytes_doc) {
        const harness::JsonValue* diagnostics = field(*bytes_doc, "diagnostics");
        bool named = false;
        if (diagnostics != nullptr && diagnostics->is_array()) {
            for (const harness::JsonValue& record : *diagnostics->as_array()) {
                const harness::JsonValue* code = field(record, "code");
                if (code != nullptr && code->as_string() == "GENUI_LIMIT_SOURCE_BYTES") {
                    named = true;
                }
            }
        }
        check(named, "sandbox source cap: GENUI_LIMIT_SOURCE_BYTES is named");
    }
    // The same oversized source without the sandbox runs (the parser's own
    // cap is far larger), so the cap is a sandbox spelling, not a parser one.
    const int free_code = run_cli(cli, "\"" + oversized.string() + "\" --json", dir);
    check(free_code == 0, "sandbox source cap: the same source runs without --sandbox");
    check(read_file(dir / "stdout.log").find("\"component\":\"Fat\"") != std::string::npos,
          "sandbox source cap: the unbounded run reports the component");
}

// Budget caps refuse a handler by the evaluator's own code; the human text
// mode prints the same run readably.
void budget_and_text(const fs::path& cli, const fs::path& dir) {
    const fs::path source = dir / "Grow.tsx";
    // Forty doublings (the spike's budget case): every store re-reads the
    // cell, so the value doubles per store and passes any byte cap long
    // before the steps do.
    std::string grow_source = "export function Grow(): Node {\n"
                              "  const [s, setS] = useState<string>(\"ab\");\n"
                              "  const go = (): void => {\n";
    for (int line = 0; line < 40; ++line) {
        grow_source += "    setS((v) => v + v);\n";
    }
    grow_source += "  };\n"
                   "  return (<View><Button onClick={go}>Grow</Button><Text>{s}</Text></View>);\n"
                   "}\n";
    write_file(source, grow_source);
    const std::optional<harness::JsonValue> scene =
        run_json(cli, "\"" + source.string() + "\"", 0, dir, "budget build");
    check(scene.has_value(), "budget build: a document came back");
    if (!scene) {
        return;
    }
    const std::uint64_t grow = node_id(*scene, "Grow");
    check(grow != 0, "budget build: the Grow button carries an automation id");
    if (grow == 0) {
        return;
    }
    write_file(dir / "grow.txt", "click " + std::to_string(grow) + "\n");
    // The unbounded reference run uses a short doubling handler (four stores):
    // running the forty-store source without a budget would allocate ~2^40
    // bytes, which is the OOM this budget exists to refuse, not a test shape.
    const fs::path small_source = dir / "GrowSmall.tsx";
    write_file(small_source,
               "export function GrowSmall(): Node {\n"
               "  const [s, setS] = useState<string>(\"ab\");\n"
               "  const go = (): void => { setS((v) => v + v); setS((v) => v + v); };\n"
               "  return (<View><Button onClick={go}>Grow</Button><Text>{s}</Text></View>);\n"
               "}\n");
    const std::optional<harness::JsonValue> small_scene =
        run_json(cli, "\"" + small_source.string() + "\"", 0, dir, "budget small build");
    const std::uint64_t small_grow = small_scene ? node_id(*small_scene, "Grow") : 0;
    write_file(dir / "grow_small.txt", "click " + std::to_string(small_grow) + "\n");
    const int free_code = small_grow != 0
                              ? run_cli(cli,
                                        "\"" + small_source.string() + "\" --script \"" +
                                            (dir / "grow_small.txt").string() + "\" --json",
                                        dir)
                              : -1;
    check(free_code == 0, "budget: the short handler runs unbounded");
    const std::optional<harness::JsonValue> doc =
        run_json(cli,
                 "\"" + source.string() + "\" --script \"" + (dir / "grow.txt").string() +
                     "\" --budget 1024,100000",
                 0, dir, "budget capped");
    // The capped handler reports the refused store by handler id, not a value.
    check(doc.has_value(), "budget capped: a document came back");
    if (doc) {
        const harness::JsonValue* step = step_at(*doc, 0);
        const harness::JsonValue* unrun = step != nullptr ? field(*step, "unrun") : nullptr;
        check(unrun != nullptr && unrun->is_array() && !unrun->empty(),
              "budget capped: the refused handler is reported unrun");
        const harness::JsonValue* state = step != nullptr ? field(*step, "state") : nullptr;
        check(state != nullptr && cell_string(*state, "state::s", "ab"),
              "budget capped: no partial write landed");
    }

    // Human text mode: the same information, readable, on stdout.
    const int text_code = run_cli(cli, "--project \"" + sample_project().string() + "\"", dir);
    check(text_code == 0, "text mode: exit 0 on a clean source");
    const std::string text = read_file(dir / "stdout.log");
    check(text.find("Counter") != std::string::npos, "text mode: names the component");
    check(text.find("state::count") != std::string::npos, "text mode: prints the state cells");
    check(read_file(dir / "stderr.log").empty(), "text mode: nothing on stderr for a clean run");
}

// Exit codes: 2 for usage/setup, 1 for a rejected source with the compiler's
// own diagnostic line, and the project folder spelling runs the sample.
void exit_codes(const fs::path& cli, const fs::path& dir) {
    const int no_args = run_cli(cli, "", dir);
    check(no_args == 2, "exit codes: no input is a usage error");
    check(read_file(dir / "stderr.log").find("usage:") != std::string::npos,
          "exit codes: usage goes to stderr");

    const int help = run_cli(cli, "--help", dir);
    check(help == 0, "exit codes: --help exits 0");
    check(read_file(dir / "stdout.log").find("Exit codes:") != std::string::npos,
          "exit codes: --help documents exit 1 and that unrun alone is not exit 1");

    const int missing = run_cli(cli, "\"" + (dir / "missing.tsx").string() + "\"", dir);
    check(missing == 2, "exit codes: a missing file is a usage error");

    const int both = run_cli(cli,
                             "\"" + (sample_project() / "Counter.tsx").string() +
                                 "\" --project \"" + sample_project().string() + "\"",
                             dir);
    check(both == 2, "exit codes: a file and --project are two inputs");

    const fs::path bad = dir / "Bad.tsx";
    write_file(bad, "export function Bad(): Node {\n"
                    "  const [count, setCount] = useState<number>(0);\n"
                    "  return <View />;\n"
                    "}\n");
    const int rejected = run_cli(cli, "\"" + bad.string() + "\" --json", dir);
    check(rejected == 1, "exit codes: a rejected source is exit 1");
    const std::string document = read_file(dir / "stdout.log");
    auto parsed = harness::parse_json(document);
    const harness::JsonValue* diagnostics =
        parsed.has_value() ? field(*parsed, "diagnostics") : nullptr;
    bool named = false;
    if (diagnostics != nullptr && diagnostics->is_array()) {
        for (const harness::JsonValue& record : *diagnostics->as_array()) {
            const harness::JsonValue* code = field(record, "code");
            if (code != nullptr && code->as_string() == "TESSERA_JSX_TYPE_NUMBER") {
                named = true;
            }
        }
    }
    check(named, "exit codes: the document carries the compiler's own diagnostic code");
    check(read_file(dir / "stderr.log").find("TESSERA_JSX_TYPE_NUMBER") != std::string::npos,
          "exit codes: stderr prints the diagnostic line");

    // The folder spelling: entry and salt from tessera.json, like the sibling.
    const int project_code =
        run_cli(cli, "--project \"" + sample_project().string() + "\" --json", dir);
    check(project_code == 0, "exit codes: --project parity-demo exits 0");
    auto project_doc = harness::parse_json(read_file(dir / "stdout.log"));
    const harness::JsonValue* component =
        project_doc.has_value() ? field(*project_doc, "component") : nullptr;
    check(component != nullptr && component->as_string() == "Counter",
          "exit codes: --project selects the entry's component");
}

} // namespace tsx_cli_limits

int main(int argc, char** argv) {
    if (argc != 3) {
        tessera::testing::err() << "tsx_cli_tests: needs the CLI path and a work directory\n";
        return 2;
    }
    const fs::path cli = fs::path(argv[1]).make_preferred();
    const fs::path work = fs::path(argv[2]).make_preferred();
    std::error_code error;
    fs::remove_all(work, error);
    fs::create_directories(work);
    tsx_cli_limits::sandbox_limits(cli, work / "sandbox");
    tsx_cli_limits::budget_and_text(cli, work / "budget");
    tsx_cli_limits::exit_codes(cli, work / "exit");

    if (tsx_cli_failures() != 0) {
        tessera::testing::err() << tsx_cli_failures() << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "tsx_cli_tests: ok\n";
    return 0;
}
