// SPDX-License-Identifier: MIT
//
// `packages/tessera-ui/Tour.tsx` (issue #1616, docs/specs/components/Tour.md): the record-list
// `steps` prop, the modal Overlay anchored by stable element id with the ring and scrim cutout
// (`anchorId`, `anchorFallback="center"`, `ring`, `cutout`), the clamped 1-based step index, the
// named controls and the stylesheet classes, lowered, validated and generated as a project.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <fstream>
#include <iterator>
#include <regex>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

#ifndef TESSERA_LIBRARY_DIR
#error "TESSERA_LIBRARY_DIR must be defined by the build"
#endif

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;
namespace ids = tessera::compiler::ids;

const std::string kDir = TESSERA_LIBRARY_DIR;

std::string read(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

void add_file(Project& project, const std::string& relative) {
    std::string text = read(kDir + "/" + relative);
    check(!text.empty(), relative + " is readable");
    project.add(parse_file("packages/tessera-ui/" + relative, std::move(text)));
}

constexpr const char* kDemo = R"(
import { Tour } from "./Tour";
import { Button } from "./Button";
import { useState } from "tessera";
export function TourDemo() {
  const [open, setOpen] = useState<bool>(false);
  const [step, setStep] = useState<int>(1);
  return (
    <View className="tourdemo">
      <View id="tour-target-a" className="box"><Text>Target A</Text></View>
      <View id="tour-target-b" className="box"><Text>Target B</Text></View>
      <Button label="Start" onPress={() => setOpen(true)}><Text>Start</Text></Button>
      <Tour label="Getting started" open={open} step={step}
        steps={[
          { target: "tour-target-a", title: "First", body: "Body one" },
          { target: "tour-target-b", title: "Second", body: "Body two" },
        ]}
        onStep={(s: int) => setStep(s)} onClose={() => setOpen(false)} />
    </View>
  );
}
)";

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

std::string literal_prop(const ir::Node& node, const char* name) {
    const auto found = node.props.find(name);
    if (found == node.props.end() || !found->second ||
        found->second->kind != ir::ExprKind::Literal) {
        return {};
    }
    const auto* text = std::get_if<std::string>(&found->second->literal);
    if (text != nullptr) {
        return *text;
    }
    if (const auto* flag = std::get_if<bool>(&found->second->literal)) {
        return *flag ? "true" : "false";
    }
    if (const auto* whole = std::get_if<std::int64_t>(&found->second->literal)) {
        return std::to_string(*whole);
    }
    return {};
}

void check_classes(const std::string& tsx_file, const std::string& css_file,
                   const std::string& prefix) {
    const std::string tsx = read(kDir + "/" + tsx_file);
    const std::string css = read(kDir + "/" + css_file);
    check(!css.empty(), css_file + " is readable");
    const std::regex word("\\b(" + prefix + "[a-z-]*)");
    std::set<std::string> seen;
    for (auto it = std::sregex_iterator(tsx.begin(), tsx.end(), word); it != std::sregex_iterator();
         ++it) {
        seen.insert((*it)[1].str());
    }
    for (const std::string& name : seen) {
        if (name.back() == '-') {
            continue;
        }
        check(css.find("." + name) != std::string::npos, css_file + " styles ." + name);
    }
    check(css.find("var(--") != std::string::npos, css_file + " uses theme tokens");
    check(css.find("color: #") == std::string::npos, css_file + " has no hard-coded colors");
}

void test_tour() {
    Project project;
    for (const char* file : {"Tour.tsx", "Button.tsx", "Spinner.tsx"}) {
        add_file(project, file);
    }
    project.add(parse_file("packages/tessera-ui/TourDemo.tsx", kDemo));
    auto result = project.lower("tour_demo");
    check(result.has_value(), "the Tour project lowers: " + first_message(result));
    if (!result) {
        return;
    }
    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    module.types = std::move(result->types);
    check(ids::assign_identity(module, "tour-demo").has_value(), "identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(),
          "the Tour module validates: " +
              (diagnostics.empty() ? std::string() : diagnostics.front().message));

    const ir::Component* tour = nullptr;
    for (const ir::Component& component : module.components) {
        if (component.name == "Tour") {
            tour = &component;
        }
    }
    check(tour != nullptr, "the Tour component exists");
    if (tour != nullptr) {
        const ir::Node* overlay = find_kind(tour->root, ir::NodeKind::Overlay);
        check(overlay != nullptr, "Tour is one Overlay");
        if (overlay != nullptr) {
            check(literal_prop(*overlay, "layer") == "modal", "Tour is on the modal layer");
            check(literal_prop(*overlay, "anchorFallback") == "center",
                  "anchorFallback is center (FR5)");
            check(literal_prop(*overlay, "ring") == "true", "the anchor ring is on");
            check(literal_prop(*overlay, "cutout") == "true", "the scrim cutout is on");
            check(literal_prop(*overlay, "spotlightPadding") == "4", "the spotlight padding");
            check(literal_prop(*overlay, "ringWidth") == "2", "the ring width");
            check(literal_prop(*overlay, "focus") == "content", "focus content");
            const auto anchor_id = overlay->props.find("anchorId");
            check(anchor_id != overlay->props.end() && anchor_id->second != nullptr &&
                      anchor_id->second->kind != ir::ExprKind::Literal,
                  "anchorId is read from steps[index].target (an expression)");
            check(overlay->events.count("onDismiss") == 1,
                  "Escape and Finish dismissal reaches onDismiss");
            check(overlay->children.size() == 1 &&
                      literal_prop(overlay->children.front(), "role") == "dialog",
                  "the callout is a dialog");
            check(overlay->children.size() == 1 &&
                      overlay->children.front().props.count("aria-label") == 1,
                  "the dialog is named by label");
        }
        bool announce = false;
        for (const auto& binding : tour->behaviors) {
            announce = announce || binding.hook == "useAnnounce";
        }
        check(announce, "Tour announces the step count through useAnnounce (AR2)");
    }
    check_classes("Tour.tsx", "tour.css", "ttour");

    const auto generated = codegen::generate(module, {}, std::nullopt);
    check(generated.has_value(), "the Tour project generates C++: " +
                                     (generated ? std::string() : generated.error().front()));
    if (generated) {
        std::string text;
        for (const auto& file : *generated) {
            text += file.text;
        }
        check(text.find("_binding_->set_anchor_id(std::string(") != std::string::npos,
              "the generated Tour hands anchorId to the binding");
        check(text.find("base.missing_anchor = tessera::ui::OverlayMissingAnchor::Center;") !=
                  std::string::npos,
              "the generated Tour sets the missing-anchor fallback");
        check(text.find("base.spotlight.ring = true;") != std::string::npos &&
                  text.find("base.spotlight.cutout = true;") != std::string::npos,
              "the generated Tour sets the ring and cutout");
    }
}

} // namespace

int main() {
    test_tour();
    return finish("library Tour lowering");
}
