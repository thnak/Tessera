// SPDX-License-Identifier: MIT

// `packages/tessera-ui/Button.tsx` (issue #239) lowers, gets identity under a salt, validates and
// generates C++, and its IR carries the accessibility contract: a focusable `button` named by the
// `label` prop that reports `aria-disabled` and `aria-busy`, and a click that is guarded by
// `disabled || loading` before it calls `onPress`. The Button composes the library `Spinner` while
// `loading` (Button.md FR6) and owns the `usePressFeedback` and `useAnnounce` behaviors.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifndef TESSERA_CODEGEN_GOLDEN_DIR
#error "TESSERA_CODEGEN_GOLDEN_DIR must be defined by the build"
#endif
#ifndef TESSERA_BUTTON_TSX
#error "TESSERA_BUTTON_TSX must be defined by the build"
#endif
#ifndef TESSERA_SPINNER_TSX
#error "TESSERA_SPINNER_TSX must be defined by the build"
#endif

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;
namespace ids = tessera::compiler::ids;

std::string prop_kind(const ir::Node& node, const char* name) {
    const auto found = node.props.find(name);
    if (found == node.props.end() || !found->second) {
        return "<absent>";
    }
    if (found->second->kind == ir::ExprKind::Literal) {
        if (const auto* text = std::get_if<std::string>(&found->second->literal)) {
            return *text;
        }
        return "<literal>";
    }
    return "<expr>";
}

bool write_goldens = false;

// The canonical ADR-040 path (issue #218): every component is one header-only generated base.
codegen::CodegenResult generate(const ir::IrModule& module) {
    return codegen::generate(module, {}, std::nullopt);
}

// A demo that imports the library Button as `<Button>` (issue #291) and uses it in the states the
// runtime test drives: enabled, disabled, the deprecated `danger` alias (which normalizes to
// `destructive`), and a loading destructive large Button.
constexpr const char* kDemo =
    "import { useState } from \"tessera\";\n"
    "import { Button } from \"./Button\";\n"
    "export function ButtonDemo() {\n"
    "  const [count, setCount] = useState<int>(0);\n"
    "  return (\n"
    "    <View>\n"
    "      <Button label=\"Save\" onPress={() => setCount(count + 1)}><Text>Save</Text></Button>\n"
    "      <Button label=\"Off\" disabled={true} onPress={() => setCount(count + 100)}>\n"
    "        <Text>Off</Text>\n"
    "      </Button>\n"
    "      <Button label=\"Delete\" variant=\"danger\" size=\"sm\" onPress={() => setCount(count + "
    "10)}>\n"
    "        <Text>Delete</Text>\n"
    "      </Button>\n"
    "      <Button label=\"Saving\" loading={true} variant=\"destructive\" size=\"lg\" "
    "onPress={() => setCount(count + 1000)}>\n"
    "        <Text>Saving</Text>\n"
    "      </Button>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

// The generated files are committed goldens (`--write` regenerates them); the runtime test compiles
// them. They come from the TSX above and packages/tessera-ui/Button.tsx, never by hand.
void check_goldens(const std::vector<codegen::GeneratedFile>& files) {
    for (const codegen::GeneratedFile& file : files) {
        const std::filesystem::path path =
            std::filesystem::path(TESSERA_CODEGEN_GOLDEN_DIR) / file.path;
        if (write_goldens) {
            std::ofstream out(path, std::ios::binary);
            out << file.text;
            continue;
        }
        std::ifstream golden(path, std::ios::binary);
        std::ostringstream text;
        text << golden.rdbuf();
        check(text.str() == file.text, "the golden " + file.path + " is current");
    }
}

void test_demo_project(const std::string& button_source, const std::string& spinner_source) {
    Project project;
    project.add(parse_file("ui/Button.tsx", button_source));
    project.add(parse_file("ui/Spinner.tsx", spinner_source));
    project.add(parse_file("ui/ButtonDemo.tsx", kDemo));
    auto result = project.lower("button_demo");
    check(result.has_value(), "the demo project lowers: " + first_message(result));
    if (!result) {
        return;
    }
    const ir::Component* demo = find_component(*result, "ButtonDemo");
    check(demo != nullptr && demo->root.children.size() == 4, "the demo has four Buttons");
    if (demo != nullptr && demo->root.children.size() == 4) {
        for (const ir::Node& child : demo->root.children) {
            check(child.kind == ir::NodeKind::Component && child.component == "comp::Button",
                  "each `<Button>` is the library component, not the intrinsic");
        }
    }
    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "button-demo").has_value(), "identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(), "the demo module validates: " +
                                   (diagnostics.empty() ? std::string() : diagnostics[0].message));
    const auto generated = generate(module);
    check(generated.has_value(), "the demo generates C++");
    if (generated) {
        check_goldens(*generated);
    }
}

} // namespace

int main(int argc, char** argv) {
    write_goldens = argc > 1 && std::string_view(argv[1]) == "--write";
    std::ifstream in(TESSERA_BUTTON_TSX, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    check(!text.empty(), "Button.tsx is readable");
    std::ifstream spinner_in(TESSERA_SPINNER_TSX, std::ios::binary);
    const std::string spinner_text((std::istreambuf_iterator<char>(spinner_in)),
                                   std::istreambuf_iterator<char>());
    check(!spinner_text.empty(), "Spinner.tsx is readable");
    // The Button composes the library Spinner, so it lowers as a two-file project.
    Project button_project;
    button_project.add(parse_file("ui/Button.tsx", text));
    button_project.add(parse_file("ui/Spinner.tsx", spinner_text));
    auto result = button_project.lower("button");
    check(result.has_value(), "Button lowers: " + first_message(result));
    if (!result) {
        return jsx_test::finish("library button lowering");
    }
    const ir::Component* button = find_component(*result, "Button");
    check(button != nullptr, "the Button component exists");
    if (button == nullptr) {
        return jsx_test::finish("library button lowering");
    }

    // Props: label and onPress are required, variant/size/disabled/loading have defaults, children
    // is the slot.
    std::string props;
    for (const ir::Prop& prop : button->props) {
        props += prop.name + ":" + prop.type + (prop.default_value ? "=" : "") + " ";
    }
    check(props == "label:string onPress:callback variant:string= size:string= disabled:bool= "
                   "loading:bool= children:children ",
          "the declared props: " + props);

    const ir::Node& root = button->root;
    check(prop_kind(root, "role") == "button", "the Button is a button");
    check(prop_kind(root, "aria-label") == "<expr>", "the name is the label prop");
    check(prop_kind(root, "aria-disabled") == "<expr>", "aria-disabled follows the disabled prop");
    check(prop_kind(root, "aria-busy") == "<expr>", "aria-busy follows the loading prop");
    check(root.props.count("tabIndex") == 1, "the Button is focusable");
    // The content row wraps the Children slot (it goes transparent while loading, FR6) and the
    // Spinner sits in the conditional pending overlay, the second child.
    check(root.children.size() == 2, "the Button has a content row and a pending overlay");
    if (root.children.size() == 2) {
        check(root.children[0].children.size() == 1 &&
                  root.children[0].children[0].kind == ir::NodeKind::Slot,
              "the content row holds the Children slot");
        const ir::Node& overlay_branch = root.children[1];
        check(overlay_branch.condition != nullptr, "the pending overlay is the conditional branch");
        const ir::Node* spinner = nullptr;
        for (const ir::Node& nested : overlay_branch.children) {
            if (nested.kind == ir::NodeKind::Component && nested.component == "comp::Spinner") {
                spinner = &nested;
            }
            for (const ir::Node& inner : nested.children) {
                if (inner.kind == ir::NodeKind::Component && inner.component == "comp::Spinner") {
                    spinner = &inner;
                }
            }
        }
        check(spinner != nullptr, "the pending overlay composes the library Spinner");
    }

    // The press look is the engine's `usePressFeedback` behavior (issue #1189), so the only event
    // handler left is the click; the other handler is the `useEffect` that syncs the
    // previous-loading cell. The pointer and key handlers that tracked a `pressed` state are gone.
    check(button->handlers.size() == 2, "two handlers: the loading-sync effect and the click");
    const ir::Handler* click_handler = nullptr;
    for (const ir::Handler& handler : button->handlers) {
        for (const ir::Action& action : handler.actions) {
            if (action.kind == ir::ActionKind::CallProp && action.target == "prop::onPress") {
                click_handler = &handler;
            }
        }
    }
    check(click_handler != nullptr, "one handler calls onPress");
    if (click_handler != nullptr) {
        const auto& actions = click_handler->actions;
        check(actions.size() == 2 && actions[0].kind == ir::ActionKind::StopPropagation &&
                  actions[0].guard != nullptr && actions[1].guard != nullptr,
              "a busy click stops there; otherwise it calls onPress behind the `!busy` guard");
    }
    check(button->behaviors.size() == 2, "the Button owns two behaviors");
    const ir::Behavior* press_behavior = nullptr;
    const ir::Behavior* announce_behavior = nullptr;
    for (const ir::Behavior& behavior : button->behaviors) {
        if (behavior.hook == "usePressFeedback") {
            press_behavior = &behavior;
        }
        if (behavior.hook == "useAnnounce") {
            announce_behavior = &behavior;
        }
    }
    check(press_behavior != nullptr && press_behavior->behavior == "press_feedback" &&
              press_behavior->args.size() == 1 && press_behavior->args[0].name == "disabled",
          "the press feedback is fed by `disabled` (the busy value, so loading blocks presses)");
    check(announce_behavior != nullptr && announce_behavior->behavior == "announce" &&
              announce_behavior->args.size() == 2 && announce_behavior->args[0].name == "message" &&
              announce_behavior->args[1].name == "channel",
          "the announce behavior carries the edge message on the polite channel");
    // The only state is the previous-`loading` cell the announce edge reads; the Button still
    // holds no press state of its own.
    check(button->state.size() == 1 && button->state[0].name == "wasLoading",
          "the Button holds only the previous-loading cell for the announce edge");

    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "tessera-ui-test").has_value(), "identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(), "the module validates: " +
                                   (diagnostics.empty() ? std::string() : diagnostics[0].message));
    const auto generated = generate(module);
    check(generated.has_value(),
          "the Button generates C++: " +
              (generated || generated.error().empty() ? std::string() : generated.error().front()));
    test_demo_project(text, spinner_text);
    return jsx_test::finish("library button lowering");
}
