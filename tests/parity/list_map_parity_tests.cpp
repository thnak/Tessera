// SPDX-License-Identifier: MIT
//
// Preview parity for the value `.map`/`.reduce` forms (issue #1533, docs/design/designer.md
// section 2). The sample's native handler `bind::sum` has a TSX preview body computing the ids
// with `.map` and the total with `.reduce`; the developer's C++ in
// samples/parity-listmap/Board.cpp does the same over `tessera::ui::map_list`/`reduce_list`.
// This test lowers the TSX to IR, plays the same calls on the IR evaluator and on the generated
// component, and requires the same state after every step — the evaluator/codegen parity the
// slice exists to prove.

#include "Board.hpp"
#include "parity_runner.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/module.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/compiler/rules/analyze.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cstdint>
#include <fstream>
#include <iterator>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#ifndef TESSERA_PARITY_LISTMAP_SAMPLE_DIR
#error "TESSERA_PARITY_LISTMAP_SAMPLE_DIR must name samples/parity-listmap"
#endif

namespace {

namespace ir = tessera::compiler::ir;
namespace jsx = tessera::compiler::jsx;
namespace lowering = tessera::compiler::lowering;
namespace rules = tessera::compiler::rules;
namespace parity = tessera::parity;
namespace ui = tessera::ui;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "list_map_parity: " << message << "\n";
    }
    return condition;
}

std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

// The sample's IR, lowered the way the codegen CLI does it.
std::expected<ir::IrModule, std::string> lower_sample() {
    const std::string text = read_file(std::string(TESSERA_PARITY_LISTMAP_SAMPLE_DIR) + "/Board.tsx");
    if (text.empty()) {
        return std::unexpected("cannot read samples/parity-listmap/Board.tsx");
    }
    const jsx::ModuleParseResult parsed = jsx::parse_module(text);
    const jsx::SourceMap map(text);
    if (parsed.root == nullptr || parsed.has_errors()) {
        return std::unexpected("the sample does not parse");
    }
    const rules::AnalyzedModule analyzed = rules::analyze_module(*parsed.root, map);
    if (analyzed.has_errors()) {
        return std::unexpected("the sample does not analyse");
    }
    const lowering::ModuleSource source{"Board.tsx", parsed.root.get(), &analyzed, &map};
    const std::string sheet_text =
        read_file(std::string(TESSERA_PARITY_LISTMAP_SAMPLE_DIR) + "/board.css");
    if (sheet_text.empty()) {
        return std::unexpected("cannot read samples/parity-listmap/board.css");
    }
    const lowering::StylesheetFile sheet{"board.css", sheet_text};
    auto lowered =
        lowering::lower_project(std::span<const lowering::ModuleSource>(&source, 1),
                                "parity_listmap", std::span<const lowering::PackageRoot>(),
                                std::span<const lowering::StylesheetFile>(&sheet, 1));
    if (!lowered) {
        return std::unexpected("the sample does not lower");
    }
    ir::IrModule module;
    module.name = lowered->name;
    module.components = std::move(lowered->components);
    module.bindings = std::move(lowered->bindings);
    return module;
}

ui::Node* find_by_automation_id(ui::Node& node, std::uint64_t id) {
    if (node.automation_id() == id) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (ui::Node* found = find_by_automation_id(*child, id)) {
            return found;
        }
    }
    return nullptr;
}

// The IR node whose `onClick` is `handler`; its uiId is what the script clicks.
const ir::Node* node_with_click(const ir::Node& node, const std::string& handler) {
    const auto it = node.events.find("onClick");
    if (it != node.events.end() && it->second == handler) {
        return &node;
    }
    for (const ir::Node& child : node.children) {
        if (const ir::Node* found = node_with_click(child, handler)) {
            return found;
        }
    }
    return nullptr;
}

// The generated component with its tree mounted. A click step finds the scene node that carries
// the numeric id the compiler assigned and sends it a Click, the event a tap produces after hit
// testing.
class NativeBoard {
public:
    NativeBoard()
        : root_(std::make_unique<ui::Node>(1)) {
        board_.build(*root_);
        board_.mount();
    }

    std::expected<ui::StateSnapshot, std::string> operator()(const parity::Step* step) {
        if (step != nullptr) {
            if (!step->click) {
                return std::unexpected("this native side takes click steps only");
            }
            ui::Node* target = find_by_automation_id(*root_, std::stoull(step->target));
            if (target == nullptr) {
                return std::unexpected("no scene node has automation id " + step->target);
            }
            ui::Event click;
            click.type = ui::EventType::Click;
            if (!ui::dispatch_event_to(*target, click)) {
                return std::unexpected("the click on " + step->target + " reached no handler");
            }
        }
        return board_.snapshot_state();
    }

private:
    std::unique_ptr<ui::Node> root_;
    parity_listmap::Board board_;
};

} // namespace

int main() {
    auto module = lower_sample();
    if (!expect(module.has_value(), module ? "" : module.error())) {
        return 1;
    }
    // The `app.namespace` of samples/parity-listmap/tessera.json, which the codegen CLI reads,
    // and the same project-relative path, so the ids here are the ones in the generated component.
    const auto assigned = tessera::compiler::ids::assign_identity(*module, "parity_listmap");
    if (!expect(assigned.has_value(), assigned ? "" : assigned.error().message)) {
        return 1;
    }
    const ir::Component* component = nullptr;
    for (const ir::Component& candidate : module->components) {
        if (candidate.name == "Board") {
            component = &candidate;
        }
    }
    if (!expect(component != nullptr, "the IR has a Board component")) {
        return 1;
    }
    bool ok = true;

    // The native handler carries a preview body over the new value forms; without it the
    // comparison would prove nothing.
    bool has_preview = false;
    for (const ir::Binding& binding : module->bindings) {
        has_preview = has_preview || (binding.id == "bind::sum" && binding.preview.has_value() &&
                                      binding.preview->actions.size() == 2);
    }
    ok = expect(has_preview, "bind::sum has a two-action preview body") && ok;

    // Two clicks on the Sum button (`bind::sum`): ids [3,1,2] and total 6 after both, because
    // the handler recomputes from `rows`, which never changes.
    const ir::Node* sum_button = node_with_click(component->root, "bind::sum");
    if (!expect(sum_button != nullptr && !sum_button->ui_id.empty(),
                "the Sum button has a uiId")) {
        return 1;
    }
    const std::string text = "click " + sum_button->ui_id + "\n" + "click " + sum_button->ui_id + "\n";
    const auto script = parity::parse_script(text);
    if (!expect(script.has_value(), "the script parses")) {
        return 1;
    }
    NativeBoard native;
    const parity::Report report = parity::run_parity(
        *module, *component, *script, [&](const parity::Step* step) { return native(step); });
    ok =
        expect(report.ok() && report.steps_run == 2,
               "the preview body and the developer C++ agree:\n" + parity::format_report(report)) &&
        ok;

    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "list_map_parity: ok\n";
    return 0;
}
