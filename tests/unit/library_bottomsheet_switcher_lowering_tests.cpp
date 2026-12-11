// SPDX-License-Identifier: MIT
//
// `packages/tessera-ui/BottomSheetSwitcher.tsx` (FR3) lowers, gets identity under a salt, validates
// and generates C++: one `<Overlay layer="modal" focus="first" focusScope={panelRef}>`, the
// `[active, open, wasActive]` edge effect over `focusFirst()`, and a demo page that imports it so
// the runtime test can drive a panel swap through the app host.
// `library_bottomsheet_switcher_lowering_tests --write` owns BottomSheetSwitcher.g.hpp and
// BottomSheetSwitcherPage.g.hpp under tests/golden/codegen.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#ifndef TESSERA_CODEGEN_GOLDEN_DIR
#error "TESSERA_CODEGEN_GOLDEN_DIR must be defined by the build"
#endif
#ifndef TESSERA_BOTTOMSHEET_SWITCHER_TSX
#error "TESSERA_BOTTOMSHEET_SWITCHER_TSX must be defined by the build"
#endif

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;
namespace ids = tessera::compiler::ids;

bool write_goldens = false;

// The canonical ADR-040 path (issue #218): every component is one header-only generated base.
codegen::CodegenResult generate(const ir::IrModule& module) {
    return codegen::generate(module, {}, std::nullopt);
}

// The runtime fixture page: an opener, a next-step setter and the switcher over two panels, each
// with one focusable button, so a swap can be watched as a focus move. `panelLabel` names the
// active step, as a caller changing steps writes it, so the swap renames the polite live region
// (AR2).
constexpr const char* kDemo = R"(
import { BottomSheetSwitcher } from "./BottomSheetSwitcher";
import { useState } from "tessera";
export function BottomSheetSwitcherPage() {
  const [open, setOpen] = useState<boolean>(false);
  const [step, setStep] = useState<int>(1);
  return (
    <View>
      <View role="button" tabIndex={0} aria-label="Open sheet" onClick={() => setOpen(true)}>
        <Text>Open</Text>
      </View>
      <View role="button" tabIndex={0} aria-label="Next panel" onClick={() => setStep(2)}>
        <Text>Next</Text>
      </View>
      <BottomSheetSwitcher
        open={open}
        label="Checkout"
        active={step}
        panelLabel={step === 2 ? "Confirm the plan" : "Pick a plan"}
        onClose={() => setOpen(false)}
        panels={[
          <View>
            <View role="button" tabIndex={0} aria-label="Pick one">
              <Text>Pick</Text>
            </View>
          </View>,
          <View>
            <View role="button" tabIndex={0} aria-label="Confirm one">
              <Text>Confirm</Text>
            </View>
          </View>,
        ]}
      />
    </View>
  );
}
)";

void check_goldens(const std::vector<codegen::GeneratedFile>& files) {
    for (const codegen::GeneratedFile& file : files) {
        const std::filesystem::path path =
            std::filesystem::path(TESSERA_CODEGEN_GOLDEN_DIR) / file.path;
        if (write_goldens) {
            std::ofstream out(path, std::ios::binary);
            check(static_cast<bool>(out), "the golden " + file.path + " is writable");
            out << file.text;
            continue;
        }
        std::ifstream golden(path, std::ios::binary);
        std::ostringstream text;
        text << golden.rdbuf();
        check(text.str() == file.text, "the golden " + file.path + " is current");
    }
}

void test_demo_project(const std::string& source) {
    Project project;
    project.add(parse_file("ui/BottomSheetSwitcher.tsx", source));
    project.add(parse_file("ui/BottomSheetSwitcherPage.tsx", kDemo));
    auto result = project.lower("bottomsheet_switcher_demo");
    check(result.has_value(), "the demo project lowers: " + first_message(result));
    if (!result) {
        return;
    }
    const ir::Component* page = find_component(*result, "BottomSheetSwitcherPage");
    check(page != nullptr, "the demo page exists");
    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "bottomsheet-switcher-demo").has_value(),
          "identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(), "the demo module validates: " +
                                   (diagnostics.empty() ? std::string() : diagnostics[0].message));
    const auto generated = generate(module);
    check(generated.has_value(), "the demo generates C++");
    if (generated) {
        check_goldens(*generated);
    }
}

const ir::Node* find_kind(const ir::Node& node, ir::NodeKind kind) {
    if (node.kind == kind) {
        return &node;
    }
    for (const ir::Node& child : node.children) {
        if (const ir::Node* found = find_kind(child, kind)) {
            return found;
        }
    }
    return nullptr;
}

} // namespace

int main(int argc, char** argv) {
    write_goldens = argc > 1 && std::string_view(argv[1]) == "--write";
    std::ifstream in(TESSERA_BOTTOMSHEET_SWITCHER_TSX, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    check(!text.empty(), "BottomSheetSwitcher.tsx is readable");
    auto fixture = parse_file("ui/BottomSheetSwitcher.tsx", text);
    auto result = lowering::lower_module(fixture->module_source(), "bottomsheet_switcher");
    check(result.has_value(), "BottomSheetSwitcher lowers: " + first_message(result));
    if (!result) {
        return jsx_test::finish("library bottomsheet switcher lowering");
    }
    const ir::Component* sheet = find_component(*result, "BottomSheetSwitcher");
    check(sheet != nullptr, "the BottomSheetSwitcher component exists");
    if (sheet == nullptr) {
        return jsx_test::finish("library bottomsheet switcher lowering");
    }

    // One modal Overlay with the First focus policy scoped to the panel host (FR1, FR3): the
    // sheet opens through the modal trap and `focusFirst()` descends into the swapped panel —
    // past the handle, which a whole-child scope would land on — never through a second overlay.
    const ir::Node* overlay = find_kind(sheet->root, ir::NodeKind::Overlay);
    check(overlay != nullptr, "the switcher is one Overlay (FR1)");
    const auto literal_prop = [](const ir::Node* node, const char* name) {
        if (node == nullptr) {
            return std::string("<absent>");
        }
        const auto found = node->props.find(name);
        if (found == node->props.end() || !found->second ||
            found->second->kind != ir::ExprKind::Literal) {
            return std::string("<absent>");
        }
        if (const auto* value = std::get_if<std::string>(&found->second->literal)) {
            return *value;
        }
        return std::string("<absent>");
    };
    check(literal_prop(overlay, "layer") == "modal",
          "the switcher Overlay is on the modal layer (FR1)");
    check(literal_prop(overlay, "focus") == "first",
          "the switcher Overlay uses the First focus policy (FR3)");
    check(literal_prop(overlay, "focusScope") == "ref::panelRef",
          "the descent is scoped to the panel host, past the handle (FR3)");

    // The swap effect: one inline effect over `active`/`open`/`wasActive` whose handler descends
    // through the generated `focusFirst()` action before it records the new panel.
    check(sheet->effects.size() == 1, "the switcher carries the swap effect");
    if (sheet->effects.size() == 1) {
        const ir::Effect& effect = sheet->effects.front();
        check(effect.deps.size() == 3 && effect.deps[0] == "prop::active" &&
                  effect.deps[1] == "prop::open" && effect.deps[2] == "state::wasActive",
              "the effect deps are active, open and wasActive");
        check(effect.handler.rfind("handler::", 0) == 0,
              "the effect is an inline handler, no native region");
    }
    const std::function<bool(const std::vector<ir::Action>&)> descends_in =
        [&descends_in](const std::vector<ir::Action>& actions) {
            for (const ir::Action& action : actions) {
                if (action.kind == ir::ActionKind::OverlayFocusFirst ||
                    descends_in(action.then_actions) || descends_in(action.else_actions)) {
                    return true;
                }
            }
            return false;
        };
    bool descends = false;
    for (const ir::Handler& handler : sheet->handlers) {
        descends = descends || descends_in(handler.actions);
    }
    check(descends, "a handler descends through the generated focusFirst() action (FR3)");

    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "tessera-ui-test").has_value(), "identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(), "the module validates: " +
                                   (diagnostics.empty() ? std::string() : diagnostics[0].message));
    const auto generated = generate(module);
    check(generated.has_value(), "BottomSheetSwitcher generates C++");
    if (generated) {
        // The First wiring lands in the generated base: the policy, the scope write before the
        // open edge (the panel ref's id, falling back to the child), and the descent helper the
        // effect handler calls (as in Typeahead).
        bool policy = false;
        bool scoped = false;
        bool helper = false;
        bool descent = false;
        for (const codegen::GeneratedFile& file : *generated) {
            policy = policy || file.text.find("OverlayFocus::First") != std::string::npos;
            scoped = scoped || file.text.find("set_first_focusable_id(this->ref_panelRef_") !=
                                   std::string::npos;
            helper = helper || file.text.find("overlay_focus_first_") != std::string::npos;
            descent =
                descent || file.text.find("->focus_first(focus_manager_)") != std::string::npos;
        }
        check(policy && scoped && helper && descent,
              "the switcher generates the panel-scoped swap focus wiring");
    }
    test_demo_project(text);
    return jsx_test::finish("library bottomsheet switcher lowering");
}
