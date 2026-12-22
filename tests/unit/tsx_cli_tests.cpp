#include "tsx_cli_support.hpp"

namespace {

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

// Issue #1533 slice C through the tessera_tsx runner: a click handler with `break`/`continue`
// and an early `return;` runs in the preview session and the scripted document reports the
// final cells. Two clicks: each skips 2 and breaks at 4 (seen +2,total +4), and the guard
// `total === 0` returns early only on the first click's read, so the label ends "done".
void handler_control_clicks(const fs::path& cli, const fs::path& dir) {
    const fs::path source = dir / "Control.tsx";
    write_file(source, "export function Control(): Node {\n"
                       "  const [items, setItems] = useState<int[]>([1, 2, 3, 4, 5]);\n"
                       "  const [total, setTotal] = useState<int>(0);\n"
                       "  const [seen, setSeen] = useState<int>(0);\n"
                       "  const [label, setLabel] = useState<string>(\"idle\");\n"
                       "  return (\n"
                       "    <View>\n"
                       "      <Text>{label}</Text>\n"
                       "      <Button onClick={() => {\n"
                       "        setLabel(\"running\");\n"
                       "        for (const x of items) {\n"
                       "          if (x === 2) { continue; }\n"
                       "          if (x === 4) { break; }\n"
                       "          setSeen((s) => s + 1);\n"
                       "          setTotal((t) => t + x);\n"
                       "        }\n"
                       "        if (total === 0) { return; }\n"
                       "        setLabel(\"done\");\n"
                       "      }}>Run</Button>\n"
                       "    </View>\n"
                       "  );\n"
                       "}\n");
    const std::optional<harness::JsonValue> scene =
        run_json(cli, "\"" + source.string() + "\"", 0, dir, "control build");
    check(scene.has_value(), "control build: a document came back");
    if (!scene) {
        return;
    }
    const std::uint64_t run = node_id(*scene, "Run");
    check(run != 0, "control build: the Run button carries an automation id");
    if (run == 0) {
        return;
    }
    write_file(dir / "control.txt",
               "click " + std::to_string(run) + "\nclick " + std::to_string(run) + "\n");
    const std::optional<harness::JsonValue> doc = run_json(
        cli, "\"" + source.string() + "\" --script \"" + (dir / "control.txt").string() + "\"", 0,
        dir, "control clicks");
    check(doc.has_value(), "control clicks: a document came back");
    if (!doc) {
        return;
    }
    const harness::JsonValue* second = step_at(*doc, 1);
    check(second != nullptr, "control clicks: two steps ran");
    if (second == nullptr) {
        return;
    }
    const harness::JsonValue* state = field(*second, "state");
    check(state != nullptr && cell_int(*state, "state::total", 8) &&
              cell_int(*state, "state::seen", 4) && cell_string(*state, "state::label", "done"),
          "control clicks: break/continue/early-return left total 8, seen 4, label done");
    const harness::JsonValue* final_state = field(*doc, "state");
    check(final_state != nullptr && cell_int(*final_state, "state::total", 8),
          "control clicks: the final state is the last step's");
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

// `advance` moves the session clock: a sleeping `useAsyncEffect` run resumes only once
// its delay elapsed (ADR-104), and the step reports the state after it.
void advance_resumes_sleeping_effect(const fs::path& cli, const fs::path& dir) {
    const fs::path source = dir / "Slow.tsx";
    write_file(source, "import { useState, useAsyncEffect } from \"tessera\";\n"
                       "export function Slow(): Node {\n"
                       "  const [who, setWho] = useState<string>(\"nobody\");\n"
                       "  const [status, setStatus] = useState<string>(\"idle\");\n"
                       "  useAsyncEffect(async () => {\n"
                       "    setStatus(`saving ${who}`);\n"
                       "    await sleep(100);\n"
                       "    setStatus(\"done\");\n"
                       "  }, [who]);\n"
                       "  return (<View><Text>{status}</Text></View>);\n"
                       "}\n");
    const fs::path script = dir / "steps.txt";
    write_file(script, "state\nadvance 60\nstate\nadvance 40\nstate\n");
    const std::optional<harness::JsonValue> doc = run_json(
        cli, "\"" + source.string() + "\" --script \"" + script.string() + "\"", 0, dir, "advance");
    check(doc.has_value(), "advance: a document came back");
    if (!doc) {
        return;
    }
    const harness::JsonValue* initial =
        step_at(*doc, 0) != nullptr ? field(*step_at(*doc, 0), "state") : nullptr;
    check(initial != nullptr && cell_string(*initial, "state::status", "saving nobody"),
          "advance: the mount run waits at its sleep");
    const harness::JsonValue* midway =
        step_at(*doc, 2) != nullptr ? field(*step_at(*doc, 2), "state") : nullptr;
    check(midway != nullptr && cell_string(*midway, "state::status", "saving nobody"),
          "advance: 60 ms in, the delay has not elapsed");
    const harness::JsonValue* woken =
        step_at(*doc, 4) != nullptr ? field(*step_at(*doc, 4), "state") : nullptr;
    check(woken != nullptr && cell_string(*woken, "state::status", "done"),
          "advance: at the wake the run finishes");
}

// `advance` also fires effect timers (ADR-104): a `setTimeout` in a sync effect arms on
// the session clock, stays silent before its deadline, and its callback's write is the
// state the next step reports — the same script a native app would answer after 100 ms.
void advance_fires_effect_timer(const fs::path& cli, const fs::path& dir) {
    const fs::path source = dir / "Soon.tsx";
    write_file(source, "import { useState, useEffect } from \"tessera\";\n"
                       "export function Soon(): Node {\n"
                       "  const [status, setStatus] = useState<string>(\"waiting\");\n"
                       "  useEffect(() => {\n"
                       "    const t = setTimeout(() => setStatus(\"fired\"), 100);\n"
                       "    return () => clearTimeout(t);\n"
                       "  }, []);\n"
                       "  return (<View><Text>{status}</Text></View>);\n"
                       "}\n");
    const fs::path script = dir / "steps.txt";
    write_file(script, "state\nadvance 99\nstate\nadvance 1\nstate\n");
    const std::optional<harness::JsonValue> doc =
        run_json(cli, "\"" + source.string() + "\" --script \"" + script.string() + "\"", 0, dir,
                 "advance-timer");
    check(doc.has_value(), "advance-timer: a document came back");
    if (!doc) {
        return;
    }
    const harness::JsonValue* initial =
        step_at(*doc, 0) != nullptr ? field(*step_at(*doc, 0), "state") : nullptr;
    check(initial != nullptr && cell_string(*initial, "state::status", "waiting"),
          "advance-timer: the mount run armed the timer and has not fired");
    const harness::JsonValue* midway =
        step_at(*doc, 2) != nullptr ? field(*step_at(*doc, 2), "state") : nullptr;
    check(midway != nullptr && cell_string(*midway, "state::status", "waiting"),
          "advance-timer: 99 ms in, the deadline has not elapsed");
    const harness::JsonValue* fired =
        step_at(*doc, 4) != nullptr ? field(*step_at(*doc, 4), "state") : nullptr;
    check(fired != nullptr && cell_string(*fired, "state::status", "fired"),
          "advance-timer: at the deadline the callback's write is reported");
}

} // namespace

namespace tsx_cli_limits {
void sandbox_limits(const fs::path& cli, const fs::path& dir);
void budget_and_text(const fs::path& cli, const fs::path& dir);
void exit_codes(const fs::path& cli, const fs::path& dir);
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
    clicks_change_state(cli, work / "clicks");
    unrun_is_not_a_failure(cli, work / "unrun");
    handler_control_clicks(cli, work / "handler-control");
    type_and_enter(cli, work / "type");
    profile_smoke(cli, work / "profile");
    advance_resumes_sleeping_effect(cli, work / "advance");
    advance_fires_effect_timer(cli, work / "advance-timer");

    if (tsx_cli_failures() != 0) {
        tessera::testing::err() << tsx_cli_failures() << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "tsx_cli_tests: ok\n";
    return 0;
}
