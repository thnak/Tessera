// SPDX-License-Identifier: MIT
//
// Behavior hook lowering (ADR-064 item 7, spike #658; docs/specs/behavior-hooks-v1.md section 6).
//
// The analyzer checks the call against the built-in hook manifest; this proves the IR the lowering
// produces: the id, the targets, the outputs, and that a component without a behavior call writes
// no `behaviors` field at all (which is what keeps every committed IR golden unchanged).

#include "lowering_hooks_test_util.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string>

namespace {

using lowering_hooks_test::check;
using lowering_hooks_test::component;
using lowering_hooks_test::failures;
using lowering_hooks_test::lower;
using lowering_hooks_test::parse;
using lowering_hooks_test::parse_raw;
namespace ir = tessera::compiler::ir;

// A component that calls `usePressFeedback` on a ref lowers to one `behaviors` entry with the
// registry name, the target ref and the three outputs.
void test_press_feedback_lowers() {
    {
        const auto& manifest = tessera::compiler::rules::builtin_hook_manifest();
        check(manifest.find("usePressFeedback") != nullptr,
              "the built-in manifest declares usePressFeedback (hooks: " +
                  std::to_string(manifest.hooks.size()) + ")");
    }
    const auto probe = lowering_hooks_test::parse_raw(component(
        "  const button = useRef<View>(null);\n  const press = usePressFeedback(button, {});\n"));
    if (!probe->parsed.ok()) {
        check(false, "parse: " + std::string(probe->parsed.diagnostics.front().message));
        return;
    }
    const auto fixture = parse(component(
        "  const button = useRef<View>(null);\n  const press = usePressFeedback(button, {});\n"));
    const auto lowered = lower(*fixture);
    if (!lowered) {
        check(false, "the fixture lowers: " + lowering_hooks_test::first_code(lowered));
        return;
    }
    check(lowered->behaviors.size() == 1, "one behavior is lowered");
    if (lowered->behaviors.empty()) {
        return;
    }
    const ir::Behavior& behavior = lowered->behaviors.front();
    check(behavior.id == "beh::press", "the id is `beh::<name>`");
    check(behavior.hook == "usePressFeedback", "the hook name is carried");
    check(behavior.behavior == "press_feedback", "the registry name is carried");
    check(behavior.targets.size() == 1 && behavior.targets.front() == "ref::button",
          "the target is the `ref::` id");
    check(behavior.outputs.size() == 3, "the three outputs are carried");
}

// A component that calls `useFocusTrap` lowers to one exclusive `behaviors` entry with the two
// options written out (including the defaulted one), so a consumer needs no manifest to evaluate
// it.
void test_focus_trap_lowers() {
    const auto fixture = parse(component(
        "  const box = useRef<View>(null);\n  const [open, setOpen] = useState<boolean>(false);\n"
        "  const trap = useFocusTrap(box, { active: open });\n"));
    const auto lowered = lower(*fixture);
    if (!lowered) {
        check(false, "the focus-trap fixture lowers: " + lowering_hooks_test::first_code(lowered));
        return;
    }
    check(lowered->behaviors.size() == 1, "one behavior is lowered");
    if (lowered->behaviors.empty()) {
        return;
    }
    const ir::Behavior& behavior = lowered->behaviors.front();
    check(behavior.id == "beh::trap", "the id is `beh::<name>`");
    check(behavior.behavior == "focus_trap", "the registry name is carried");
    check(behavior.exclusive, "the manifest's exclusivity is copied into the IR");
    check(behavior.targets.size() == 1 && behavior.targets.front() == "ref::box",
          "the target is the `ref::` id");
    check(behavior.outputs.size() == 1 && behavior.outputs.front().name == "active",
          "the `active` output is carried");
    check(behavior.args.size() == 2, "both options are written out, the defaulted one included");
    if (behavior.args.size() == 2) {
        check(behavior.args[0].name == "active" && behavior.args[0].expr.kind == ir::ExprKind::Ref,
              "the reactive option keeps its expression");
        check(behavior.args[1].name == "restoreFocus" &&
                  behavior.args[1].expr.kind == ir::ExprKind::Literal,
              "the defaulted option is written as a literal");
    }
}

// A component without a behavior call writes no `behaviors` field, so every committed IR golden of
// such a component is byte-identical.
void test_no_behavior_writes_no_field() {
    const auto fixture = parse(component("  const [count, setCount] = useState<int>(0);\n"));
    const auto lowered = lower(*fixture);
    if (!lowered) {
        check(false, "the fixture lowers: " + lowering_hooks_test::first_code(lowered));
        return;
    }
    check(lowered->behaviors.empty(), "a component without a behavior lowers none");
}

// A bare statement (no `const` binding) is numbered from 1, which is the rule the spec states for
// `beh::<hook>_<n>`.
void test_bare_statement_is_numbered() {
    const auto fixture =
        parse(component("  const button = useRef<View>(null);\n  usePressFeedback(button, {});\n"));
    const auto lowered = lower(*fixture);
    if (!lowered || lowered->behaviors.empty()) {
        check(false, "the fixture lowers one behavior");
        return;
    }
    check(lowered->behaviors.front().id == "beh::usePressFeedback_1",
          "a bare statement is numbered from 1");
}

// A hook the manifest does not declare is still an unknown hook, so the manifest is the authority
// rather than a second list in the analyzer.
void test_unknown_hook_is_rejected() {
    const auto fixture = parse_raw(component(
        "  const button = useRef<View>(null);\n  const trap = useNothing(button, {});\n"));
    check(fixture->analyzed.has_errors(), "an undeclared hook is rejected by the analysis");
}

// The options object is required to be an object literal, so a spread or a computed key cannot
// reach the lowering.
void test_options_must_be_an_object() {
    const auto fixture = parse_raw(component("  const button = useRef<View>(null);\n  const press "
                                             "= usePressFeedback(button, disabled);\n"));
    check(fixture->analyzed.has_errors(), "a non-object options argument is rejected");
}

// A callback option (issue #1161): an inline setter arrow becomes a `handler::N` that follows every
// declared handler, and the name of a declared handler resolves to its own id. An omitted callback
// writes no arg at all.
void test_callback_options_lower() {
    const auto inline_arrow = parse(component(
        "  const [n, setN] = useState<int>(0);\n"
        "  const keys = useHotkeys({ chords: \"ctrl+s\", onTrigger: () => setN(n + 1) });\n"));
    const auto lowered = lower(*inline_arrow);
    if (!lowered || lowered->behaviors.size() != 1) {
        check(false,
              "the inline callback fixture lowers: " + lowering_hooks_test::first_code(lowered));
        return;
    }
    const auto& args = lowered->behaviors.front().args;
    check(args.size() == 4 && args.back().name == "onTrigger" &&
              args.back().handler == "handler::1",
          "an inline arrow becomes handler::1");
    check(lowered->handlers.size() == 1, "the arrow is one inline handler record");

    const auto named =
        parse(component("  const [n, setN] = useState<int>(0);\n"
                        "  const save = () => setN(n + 1);\n"
                        "  const keys = useHotkeys({ chords: \"ctrl+s\", onTrigger: save });\n"));
    const auto named_lowered = lower(*named);
    if (!named_lowered || named_lowered->behaviors.empty()) {
        check(false, "the named callback fixture lowers: " +
                         lowering_hooks_test::first_code(named_lowered));
        return;
    }
    const auto& named_args = named_lowered->behaviors.front().args;
    check(named_args.size() == 4 && named_args.back().handler == "handler::1",
          "a declared handler name resolves to its own id");
    check(named_lowered->handlers.size() == 1, "naming a handler adds no second record");

    // The arrow's parameter takes its type from the manifest payload (#1178).
    const auto typed = parse(component("  const [last, setLast] = useState<string>(\"none\");\n"
                                       "  const keys = useHotkeys({ chords: \"ctrl+s\", onTrigger: "
                                       "(chord) => setLast(chord) });\n"));
    const auto typed_lowered = lower(*typed);
    if (!typed_lowered || typed_lowered->handlers.size() != 1) {
        check(false, "the payload arrow lowers: " + lowering_hooks_test::first_code(typed_lowered));
    } else {
        const auto& params = typed_lowered->handlers.front().params;
        check(params.size() == 1 && params.front().name == "chord" &&
                  params.front().type == "string",
              "the arrow parameter is typed string from the manifest payload");
    }

    const auto omitted = parse(component("  const keys = useHotkeys({ chords: \"ctrl+s\" });\n"));
    const auto omitted_lowered = lower(*omitted);
    check(omitted_lowered && omitted_lowered->behaviors.size() == 1 &&
              omitted_lowered->behaviors.front().args.size() == 3,
          "an omitted callback writes no arg");
}

// The analysis checks a callback option against the manifest: a non-callable, an arrow where a
// value is declared and an arrow with more parameters than the payload are all
// `TESSERA_REACT_HOOK_ARG`.
void test_callback_options_are_checked() {
    const auto number =
        parse_raw(component("  const keys = useHotkeys({ chords: \"x\", onTrigger: 3 });\n"));
    check(number->analyzed.has_errors(), "a callback option must be an arrow or a handler name");
    const auto value_arrow =
        parse_raw(component("  const keys = useHotkeys({ chords: () => {} });\n"));
    check(value_arrow->analyzed.has_errors(), "an arrow is not a value option");
    const auto too_many = parse_raw(component("  const [n, setN] = useState<int>(0);\n"
                                              "  const keys = useHotkeys({ chords: \"x\", "
                                              "onTrigger: (chord, e, extra) => setN(n + 1) });\n"));
    check(too_many->analyzed.has_errors(),
          "an arrow may not take more parameters than the payload");
    const auto unknown =
        parse(component("  const keys = useHotkeys({ chords: \"x\", onTrigger: missing });\n"));
    const auto lowered = lower(*unknown);
    check(!lowered && lowering_hooks_test::first_code(lowered) == "TESSERA_IR_UNRESOLVED",
          "an undeclared handler name is TESSERA_IR_UNRESOLVED");
}

// A behavior output used as an effect dependency lowers to the `beh::<name>.<field>` reference
// (behavior-hooks-v1.md section 5), so the generated deps hash reads the output accessor.
void test_behavior_output_effect_dependency() {
    const auto fixture =
        parse(component("  const row = useRef<View>(null);\n"
                        "  const panel = useRef<View>(null);\n"
                        "  const [open, setOpen] = useState<boolean>(false);\n"
                        "  const [leaving, setLeaving] = useState<boolean>(false);\n"
                        "  const aim = useMenuAim(row, panel, { active: open, idleMs: 150 });\n"
                        "  useEffect(() => { setLeaving(aim.leaving); }, [aim.leaving]);\n"));
    const auto lowered = lower(*fixture);
    if (!lowered) {
        check(false, "the menu-aim fixture lowers: " + lowering_hooks_test::first_code(lowered));
        return;
    }
    check(lowered->behaviors.size() == 1 && lowered->behaviors.front().id == "beh::aim" &&
              lowered->behaviors.front().behavior == "menu_aim" &&
              lowered->behaviors.front().targets.size() == 2,
          "useMenuAim lowers to one two-target menu_aim behavior");
    check(lowered->behaviors.size() == 1 && lowered->behaviors.front().outputs.size() == 5,
          "all five outputs are carried in manifest order");
    check(lowered->effects.size() == 1 && lowered->effects.front().deps.size() == 1 &&
              lowered->effects.front().deps.front() == "beh::aim.leaving",
          "an output dependency lowers to the beh:: reference");
}

// `useDraggable` / `useDropTarget` (ADR-091): one behavior each, and an omitted `onDragStart`
// keeps its place so `onDragEnd` stays the fifth option.
void test_drag_hooks_lower() {
    const auto fixture = parse(component(
        "  const card = useRef<View>(null);\n"
        "  const [last, setLast] = useState<string>(\"\");\n"
        "  const drag = useDraggable(card, { id: \"a\", onDragEnd: (id) => setLast(id) });\n"
        "  const drop = useDropTarget(card, { onDrop: (id, x, y) => setLast(id) });\n"));
    const auto lowered = lower(*fixture);
    if (!lowered || lowered->behaviors.size() != 2) {
        check(false, "the drag fixture lowers: " + lowering_hooks_test::first_code(lowered));
        return;
    }
    const ir::Behavior& drag = lowered->behaviors[0];
    check(drag.behavior == "draggable" && drag.outputs.size() == 1, "useDraggable is draggable");
    check(drag.args.size() == 5 && drag.args[3].name == "onDragStart" &&
              drag.args[3].handler.empty() && drag.args[4].name == "onDragEnd" &&
              !drag.args[4].handler.empty(),
          "the omitted callback is a placeholder before the written one");
    const ir::Behavior& drop = lowered->behaviors[1];
    check(drop.behavior == "drop_target" && drop.args.size() == 4 && !drop.args[3].handler.empty(),
          "useDropTarget is drop_target with its callback");
}

} // namespace

int main() {
    test_drag_hooks_lower();
    test_callback_options_lower();
    test_callback_options_are_checked();
    test_press_feedback_lowers();
    test_focus_trap_lowers();
    test_behavior_output_effect_dependency();
    test_no_behavior_writes_no_field();
    test_bare_statement_is_numbered();
    test_unknown_hook_is_rejected();
    test_options_must_be_an_object();
    if (failures != 0) {
        tessera::testing::err() << "lowering_behaviors: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "lowering_behaviors: ok\n";
    return 0;
}
