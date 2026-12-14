// SPDX-License-Identifier: MIT
//
// Preview parity for the block-body `useMemo` fold (issue #1533 slice D,
// docs/design/designer.md section 2). The sample's `verdict` local is a branching block memo
// folded to one conditional expression; its reading handler `bind::bump` copies that value into
// `label`. The developer's C++ in samples/parity-block-memo/Score.cpp computes the same
// branching inline. This test lowers the TSX to IR, plays the same clicks on the IR evaluator
// and on the generated component, and requires the same state after every step — the
// evaluator/codegen parity the slice exists to prove.

#include "Score.hpp"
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

#ifndef TESSERA_PARITY_BLOCK_MEMO_SAMPLE_DIR
#error "TESSERA_PARITY_BLOCK_MEMO_SAMPLE_DIR must name samples/parity-block-memo"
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
        tessera::testing::err() << "block_memo_parity: " << message << "\n";
    }
    return condition;
}

std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

// The sample's IR, lowered the way the codegen CLI does it.
std::expected<ir::IrModule, std::string> lower_sample() {
    const std::string text =
        read_file(std::string(TESSERA_PARITY_BLOCK_MEMO_SAMPLE_DIR) + "/Score.tsx");
    if (text.empty()) {
        return std::unexpected("cannot read samples/parity-block-memo/Score.tsx");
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
    const lowering::ModuleSource source{"Score.tsx", parsed.root.get(), &analyzed, &map};
    const std::string sheet_text =
        read_file(std::string(TESSERA_PARITY_BLOCK_MEMO_SAMPLE_DIR) + "/score.css");
    if (sheet_text.empty()) {
        return std::unexpected("cannot read samples/parity-block-memo/score.css");
    }
    const lowering::StylesheetFile sheet{"score.css", sheet_text};
    auto lowered =
        lowering::lower_project(std::span<const lowering::ModuleSource>(&source, 1),
                                "parity_block_memo", std::span<const lowering::PackageRoot>(),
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
class NativeScore {
public:
    NativeScore()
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
    parity_block_memo::Score board_;
};

} // namespace

int main() {
    auto module = lower_sample();
    if (!expect(module.has_value(), module ? "" : module.error())) {
        return 1;
    }
    // The `app.namespace` of samples/parity-block-memo/tessera.json, which the codegen CLI reads,
    // and the same project-relative path, so the ids here are the ones in the generated component.
    const auto assigned = tessera::compiler::ids::assign_identity(*module, "parity_block_memo");
    if (!expect(assigned.has_value(), assigned ? "" : assigned.error().message)) {
        return 1;
    }
    const ir::Component* component = nullptr;
    for (const ir::Component& candidate : module->components) {
        if (candidate.name == "Score") {
            component = &candidate;
        }
    }
    if (!expect(component != nullptr, "the IR has a Score component")) {
        return 1;
    }
    bool ok = true;

    // The native handler carries a preview body whose second action reads the folded memo; its
    // value must be the nested conditional the fold produced, or the comparison proves nothing.
    bool has_folded_preview = false;
    for (const ir::Binding& binding : module->bindings) {
        if (binding.id != "bind::bump" || !binding.preview.has_value() ||
            binding.preview->actions.size() != 2) {
            continue;
        }
        const ir::Expr* value = binding.preview->actions[1].value.get();
        has_folded_preview = value != nullptr && value->kind == ir::ExprKind::Conditional;
    }
    ok = expect(has_folded_preview,
                "bind::bump's preview reads the folded memo as one conditional") &&
         ok;

    // Clicks on the Bump button (`bind::bump`): a `set` assigns immediately, so the memo is
    // read for the just-set score each click — labels "low" (4: doubled 8), "mid" (8: 16),
    // "high" (12: 24), "high" (16: 32) — while the score climbs by four each click.
    const ir::Node* bump_button = node_with_click(component->root, "bind::bump");
    if (!expect(bump_button != nullptr && !bump_button->ui_id.empty(),
                "the Bump button has a uiId")) {
        return 1;
    }
    std::string text;
    for (int i = 0; i < 4; ++i) {
        text += "click " + bump_button->ui_id + "\n";
    }
    const auto script = parity::parse_script(text);
    if (!expect(script.has_value(), "the script parses")) {
        return 1;
    }
    NativeScore native;
    const parity::Report report = parity::run_parity(
        *module, *component, *script, [&](const parity::Step* step) { return native(step); });
    ok =
        expect(report.ok() && report.steps_run == 4,
               "the preview body and the developer C++ agree:\n" + parity::format_report(report)) &&
        ok;

    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "block_memo_parity: ok\n";
    return 0;
}
