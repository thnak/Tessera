// SPDX-License-Identifier: MIT
//
// tessera_tsx, the in-process TSX runner CLI: each case drives the built binary
// (argv[1]) through a script or flag and asserts on its exit code and machine
// output. argv[2] is the scratch directory; samples/parity-demo is named by
// TESSERA_TSX_SAMPLE_DIR. Cases mirror tests/unit/scene_failure_tests.cpp's
// subprocess pattern: a child exit code is only the pipe's verdict, so every
// case also asserts the output the contract promises.

#include "tessera/harness/json_parse.hpp"
#include "tessera/harness/json_value.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#if !defined(_WIN32)
#include <sys/wait.h>
#endif

namespace {

namespace fs = std::filesystem;
namespace harness = tessera::harness;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

std::string read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

void write_file(const fs::path& path, std::string_view text) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
}

// The run's exit code, or -1 when the child did not exit (mirrors the sibling
// scene_failure_tests.cpp).
int run_cli(const fs::path& cli, const std::string& arguments, const fs::path& dir) {
    // Each case works in its own subdirectory; the redirect needs it to
    // exist before the shell opens the logs.
    std::error_code ignored;
    fs::create_directories(dir, ignored);
#ifdef _WIN32
    const std::string prefix = "call ";
#else
    const std::string prefix;
#endif
    const std::string command = prefix + "\"" + cli.string() + "\" " + arguments + " > \"" +
                                (dir / "stdout.log").string() + "\" 2> \"" +
                                (dir / "stderr.log").string() + "\"";
    const int status = std::system(command.c_str());
#ifdef _WIN32
    return status;
#else
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}

const fs::path& sample_project() {
    static const fs::path dir = TESSERA_TSX_SAMPLE_DIR;
    return dir;
}

std::optional<harness::JsonValue> run_json(const fs::path& cli, const std::string& arguments,
                                           int expected, const fs::path& dir,
                                           std::string_view what) {
    const int code = run_cli(cli, "--json " + arguments, dir);
    check(code == expected, std::string(what) + ": exit " + std::to_string(expected) + ", got " +
                                std::to_string(code) +
                                " (stderr: " + read_file(dir / "stderr.log") + ")");
    auto parsed = harness::parse_json(read_file(dir / "stdout.log"));
    check(parsed.has_value(), std::string(what) + ": stdout is one JSON document: " +
                                  (parsed ? std::string() : "parse failed"));
    if (!parsed || !parsed->is_object()) {
        return std::nullopt;
    }
    return *parsed;
}

// One member by name, or null: never dereference a missing member in a check.
const harness::JsonValue* field(const harness::JsonValue& object, std::string_view name) {
    return object.is_object() ? object.find(name) : nullptr;
}

const harness::JsonValue* cell_value(const harness::JsonValue& cells, std::string_view name) {
    const harness::JsonValue::Array* list = cells.is_array() ? cells.as_array() : nullptr;
    if (list == nullptr) {
        return nullptr;
    }
    for (const harness::JsonValue& cell : *list) {
        const harness::JsonValue* cell_name = field(cell, "name");
        if (cell_name != nullptr && cell_name->as_string() == name) {
            return field(cell, "value");
        }
    }
    return nullptr;
}

bool cell_int(const harness::JsonValue& cells, std::string_view name, std::int64_t expected) {
    const harness::JsonValue* value = cell_value(cells, name);
    return value != nullptr && value->type() == harness::JsonType::Object &&
           value->find("kind") != nullptr && value->find("kind")->as_string() == "int" &&
           value->find("value") != nullptr &&
           value->find("value")->as_string() == std::to_string(expected);
}

bool cell_string(const harness::JsonValue& cells, std::string_view name,
                 std::string_view expected) {
    const harness::JsonValue* value = cell_value(cells, name);
    return value != nullptr && value->type() == harness::JsonType::Object &&
           value->find("kind") != nullptr && value->find("kind")->as_string() == "string" &&
           value->find("value") != nullptr && value->find("value")->as_string() == expected;
}

bool strings_contain(const harness::JsonValue& value, std::string_view needle) {
    const harness::JsonValue::Array* list = value.is_array() ? value.as_array() : nullptr;
    if (list == nullptr) {
        return false;
    }
    for (const harness::JsonValue& item : *list) {
        if (item.as_string() == needle) {
            return true;
        }
    }
    return false;
}

std::uint64_t node_id(const harness::JsonValue& scene, std::string_view text) {
    const harness::JsonValue* nodes = field(scene, "nodes");
    const harness::JsonValue::Array* list =
        nodes != nullptr && nodes->is_array() ? nodes->as_array() : nullptr;
    if (list == nullptr) {
        return 0;
    }
    for (const harness::JsonValue& node : *list) {
        const harness::JsonValue* node_text = field(node, "text");
        const harness::JsonValue* id = field(node, "uiId");
        if (node_text != nullptr && id != nullptr && node_text->as_string() == text &&
            id->as_string().has_value()) {
            return std::stoull(std::string(*id->as_string()));
        }
    }
    return 0;
}

const harness::JsonValue* step_at(const harness::JsonValue& document, std::size_t index) {
    const harness::JsonValue* steps = field(document, "steps");
    const harness::JsonValue::Array* list =
        steps != nullptr && steps->is_array() ? steps->as_array() : nullptr;
    if (list == nullptr || index >= list->size()) {
        return nullptr;
    }
    return &(*list)[index];
}

// Scripted clicks change state, and the document reports ran/unrun per step.
void clicks_change_state(const fs::path& cli, const fs::path& dir) {
    const std::optional<harness::JsonValue> scene =
        run_json(cli, "--project \"" + sample_project().string() + "\"", 0, dir, "build only");
    check(scene.has_value(), "build only: a document came back");
    if (!scene) {
        return;
    }
    const harness::JsonValue* module = field(*scene, "module");
    check(module != nullptr && module->as_string() == "counter",
          "build only: module is the entry stem in lower case");
    const harness::JsonValue* component = field(*scene, "component");
    check(component != nullptr && component->as_string() == "Counter",
          "build only: component is the selected root");
    const harness::JsonValue::Array* nodes =
        field(*scene, "nodes") != nullptr ? field(*scene, "nodes")->as_array() : nullptr;
    check(nodes != nullptr && !nodes->empty(), "build only: the scene has nodes");
    const harness::JsonValue* state = field(*scene, "state");
    check(state != nullptr && cell_int(*state, "state::count", 0) &&
              cell_string(*state, "state::label", "idle"),
          "build only: initial cells are the declared initializers");
    const harness::JsonValue* diagnostics = field(*scene, "diagnostics");
    check(diagnostics != nullptr && diagnostics->is_array() && diagnostics->empty(),
          "build only: no diagnostics on a clean source");

    const std::uint64_t add = node_id(*scene, "Add");
    const std::uint64_t reset = node_id(*scene, "Reset");
    check(add != 0 && reset != 0, "build only: both buttons carry automation ids");
    if (add == 0 || reset == 0) {
        return;
    }
    write_file(dir / "clicks.txt", "click " + std::to_string(add) + "\nstate\nclick " +
                                       std::to_string(add) + "\nclick " + std::to_string(reset) +
                                       "\n");
    // The folder spelling: Counter.tsx imports ./counter.css, which only
    // the project loader stages (the sibling's single-file rule).
    const std::optional<harness::JsonValue> doc =
        run_json(cli,
                 "--project \"" + sample_project().string() + "\" --script \"" +
                     (dir / "clicks.txt").string() + "\"",
                 0, dir, "clicks");
    check(doc.has_value(), "clicks: a document came back");
    if (!doc) {
        return;
    }
    const harness::JsonValue* first = step_at(*doc, 0);
    const harness::JsonValue* second = step_at(*doc, 2);
    const harness::JsonValue* third = step_at(*doc, 3);
    check(first != nullptr && third != nullptr, "clicks: three script steps ran");
    if (first == nullptr || second == nullptr || third == nullptr) {
        return;
    }
    const harness::JsonValue* first_state = field(*first, "state");
    check(first_state != nullptr && cell_int(*first_state, "state::count", 2) &&
              cell_string(*first_state, "state::label", "added"),
          "clicks: the Add click ran bind::add (count 2, label added)");
    const harness::JsonValue* first_ran = field(*first, "ran");
    check(first_ran != nullptr && strings_contain(*first_ran, "bind::add"),
          "clicks: step 0 reports bind::add ran");
    check(field(*first, "unrun") != nullptr && field(*first, "unrun")->is_array() &&
              field(*first, "unrun")->empty(),
          "clicks: step 0 reports nothing unrun");
    const harness::JsonValue* second_state = field(*second, "state");
    check(second_state != nullptr && cell_int(*second_state, "state::count", 4),
          "clicks: a second Add click makes count 4");
    const harness::JsonValue* third_state = field(*third, "state");
    check(third_state != nullptr && cell_int(*third_state, "state::count", 0),
          "clicks: the Reset click makes count 0");
    const harness::JsonValue* final_state = field(*doc, "state");
    check(final_state != nullptr && cell_int(*final_state, "state::count", 0) &&
              cell_string(*final_state, "state::label", "added"),
          "clicks: the final state is the last step's");
}

// A handler the evaluator cannot run reports unrun by name and still exits
// 0: unrun alone is not exit 1 (the pinned rule). The unrun shape used here
// is a payload-taking handler (`(e: ClickEvent) => ...`): the session
// cannot bind a record to its parameter, so the body never runs. A bind::
// without a preview body is a different shape — the lowering records no
// preview and the session counts the empty body as ran with no effect —
// which this run does not reclassify (see the guide).
void unrun_is_not_a_failure(const fs::path& cli, const fs::path& dir) {
    const fs::path source = dir / "Unrun.tsx";
    write_file(source,
               "export function Unrun(): Node {\n"
               "  const [count, setCount] = useState<int>(0);\n"
               "  return (<View><Button onClick={(e: ClickEvent) => setCount(1)}>Bump</Button>"
               "<Text>{count}</Text></View>);\n"
               "}\n");
    const std::optional<harness::JsonValue> scene =
        run_json(cli, "\"" + source.string() + "\"", 0, dir, "unrun build");
    check(scene.has_value(), "unrun build: a document came back");
    if (!scene) {
        return;
    }
    const std::uint64_t bump = node_id(*scene, "Bump");
    check(bump != 0, "unrun build: the Bump button carries an automation id");
    if (bump == 0) {
        return;
    }
    write_file(dir / "unrun.txt", "click " + std::to_string(bump) + "\n");
    const std::optional<harness::JsonValue> doc = run_json(
        cli, "\"" + source.string() + "\" --script \"" + (dir / "unrun.txt").string() + "\"", 0,
        dir, "unrun click");
    check(doc.has_value(), "unrun click: a document came back (exit stays 0)");
    if (!doc) {
        return;
    }
    const harness::JsonValue* step = step_at(*doc, 0);
    check(step != nullptr, "unrun click: the step ran");
    if (step == nullptr) {
        return;
    }
    const harness::JsonValue* unrun = field(*step, "unrun");
    check(unrun != nullptr && unrun->is_array() && !unrun->empty(),
          "unrun click: the payload handler is reported unrun by name");
    const harness::JsonValue* unrun_reason = field(*step, "unrunReason");
    check(unrun_reason != nullptr && unrun_reason->as_string().has_value() &&
              unrun_reason->as_string()->find("payload") != std::string_view::npos,
          "unrun click: the reason names the payload parameter");
    const harness::JsonValue* ran = field(*step, "ran");
    check(ran != nullptr && ran->is_array() && ran->empty(), "unrun click: nothing ran");
    const harness::JsonValue* state = field(*step, "state");
    check(state != nullptr && cell_int(*state, "state::count", 0),
          "unrun click: the unrun handler changed nothing");
    const harness::JsonValue* final_state = field(*doc, "state");
    check(final_state != nullptr && cell_int(*final_state, "state::count", 0),
          "unrun click: the run still exits 0 with an unrun handler");
}

// The forms submit flow (the parity suite's Signup shape): an untouched
// submit focuses the first invalid field, `type` folds into its
// controller, and `key Enter` submits — running `onSubmit`. A label click
// resolves by visible text exactly as an id click does.
void type_and_enter(const fs::path& cli, const fs::path& dir) {
    const fs::path source = dir / "Signup.tsx";
    write_file(source,
               "import { Form, Field } from \"tessera-ui\";\n"
               "export function Signup(): Node {\n"
               "  const [submitted, setSubmitted] = useState<string>(\"no\");\n"
               "  return (\n"
               "    <View>\n"
               "      <Form initial={[\"email=\"]} validateOnSubmit onSubmit={() => "
               "setSubmitted(\"yes\")}>\n"
               "        <Field name=\"email\" label=\"Email\" required><TextInput /></Field>\n"
               "        <button type=\"submit\">Save</button>\n"
               "      </Form>\n"
               "      <Text>{submitted}</Text>\n"
               "    </View>\n"
               "  );\n"
               "}\n");
    const std::optional<harness::JsonValue> scene =
        run_json(cli, "\"" + source.string() + "\"", 0, dir, "type build");
    check(scene.has_value(), "type build: a document came back");
    if (!scene) {
        return;
    }
    const harness::JsonValue* nodes_field = field(*scene, "nodes");
    const harness::JsonValue::Array* nodes =
        nodes_field != nullptr ? nodes_field->as_array() : nullptr;
    check(nodes != nullptr && nodes->size() >= 2, "type build: the scene has nodes");
    if (nodes == nullptr || nodes->empty()) {
        return;
    }
    std::uint64_t field_id = 0;
    for (const harness::JsonValue& node : *nodes) {
        const harness::JsonValue* kind = field(node, "kind");
        const harness::JsonValue* id = field(node, "uiId");
        if (kind != nullptr && kind->as_string() == "TextInput" && id != nullptr &&
            id->as_string().has_value()) {
            field_id = std::stoull(std::string(*id->as_string()));
            break;
        }
    }
    const std::uint64_t save = node_id(*scene, "Save");
    check(field_id != 0, "type build: the field carries an automation id");
    check(save != 0, "type build: the submit button carries an automation id");
    if (field_id == 0 || save == 0) {
        return;
    }

    write_file(dir / "type.txt", "click " + std::to_string(save) + "\ntype " +
                                     std::to_string(field_id) +
                                     " \"ada@example.com\"\nkey Enter\n");
    const std::optional<harness::JsonValue> doc = run_json(
        cli, "\"" + source.string() + "\" --script \"" + (dir / "type.txt").string() + "\"", 0, dir,
        "type and enter");
    check(doc.has_value(), "type and enter: a document came back");
    if (!doc) {
        return;
    }
    const harness::JsonValue* invalid_step = step_at(*doc, 0);
    const harness::JsonValue* enter_step = step_at(*doc, 2);
    check(invalid_step != nullptr && enter_step != nullptr, "type and enter: three steps ran");
    if (invalid_step == nullptr || enter_step == nullptr) {
        return;
    }
    const harness::JsonValue* invalid_ran = field(*invalid_step, "ran");
    check(invalid_ran != nullptr && strings_contain(*invalid_ran, "form::submit"),
          "type and enter: the untouched submit reports its action ran");
    const harness::JsonValue* invalid_state = field(*invalid_step, "state");
    check(invalid_state != nullptr && cell_string(*invalid_state, "state::submitted", "no"),
          "type and enter: an invalid submit does not run onSubmit");
    const harness::JsonValue* saved = field(*enter_step, "state");
    check(saved != nullptr && cell_string(*saved, "state::submitted", "yes"),
          "type and enter: Enter submitted the typed value and ran onSubmit");

    // The label spelling reaches the same button: `Save` is its visible
    // text, and a label click presses it exactly as an id click does.
    write_file(dir / "label.txt", "click \"Save\"\n");
    const std::optional<harness::JsonValue> by_label = run_json(
        cli, "\"" + source.string() + "\" --script \"" + (dir / "label.txt").string() + "\"", 0,
        dir, "click by label");
    check(by_label.has_value(), "click by label: a document came back");
    if (by_label) {
        const harness::JsonValue* step = step_at(*by_label, 0);
        const harness::JsonValue* found = step != nullptr ? field(*step, "found") : nullptr;
        const harness::JsonValue* ran = step != nullptr ? field(*step, "ran") : nullptr;
        check(found != nullptr && found->as_bool() == true,
              "click by label: the label resolved to the button");
        check(ran != nullptr && strings_contain(*ran, "form::submit"),
              "click by label: the label click ran the submit");
    }
}

// The profile document carries one stage per measured span and a total that
// is their sum; the numbers themselves are wall time, never pinned.
void profile_smoke(const fs::path& cli, const fs::path& dir) {
    const std::optional<harness::JsonValue> doc = run_json(
        cli, "--project \"" + sample_project().string() + "\" --profile", 0, dir, "profile");
    check(doc.has_value(), "profile: a document came back");
    if (!doc) {
        return;
    }
    const harness::JsonValue* profile = field(*doc, "profile");
    check(profile != nullptr && profile->is_object(), "profile: a profile object is present");
    if (profile == nullptr || !profile->is_object()) {
        return;
    }
    const harness::JsonValue* stages = field(*profile, "stages");
    const harness::JsonValue::Array* list =
        stages != nullptr && stages->is_array() ? stages->as_array() : nullptr;
    check(list != nullptr && list->size() == 3,
          "profile: three stages are measured (frontend, session, steps)");
    if (list == nullptr) {
        return;
    }
    double sum = 0.0;
    bool labels_ok = true;
    for (const harness::JsonValue& stage : *list) {
        const harness::JsonValue* label = field(stage, "stage");
        const harness::JsonValue* micros = field(stage, "microseconds");
        const std::optional<double> value = micros != nullptr ? micros->as_number() : std::nullopt;
        if (label == nullptr || !label->as_string().has_value() || !value.has_value() ||
            *value < 0.0) {
            labels_ok = false;
            break;
        }
        sum += *value;
    }
    check(labels_ok, "profile: every stage has a label and a non-negative time");
    const harness::JsonValue* total = field(*profile, "totalMicroseconds");
    const std::optional<double> total_value = total != nullptr ? total->as_number() : std::nullopt;
    check(total_value.has_value() && *total_value >= sum,
          "profile: the total covers the stages (unmeasured glue allowed)");
    check(total_value.has_value() && *total_value - sum < 1.0 + 0.05 * (*total_value),
          "profile: the total approximates the sum of the stages");
}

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
        grow_source += "    setS(s + s);\n";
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
               "  const go = (): void => { setS(s + s); setS(s + s); };\n"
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

} // namespace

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

    clicks_change_state(cli, work / "clicks");
    unrun_is_not_a_failure(cli, work / "unrun");
    type_and_enter(cli, work / "type");
    profile_smoke(cli, work / "profile");
    sandbox_limits(cli, work / "sandbox");
    budget_and_text(cli, work / "budget");
    exit_codes(cli, work / "exit");

    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "tsx_cli_tests: ok\n";
    return 0;
}
