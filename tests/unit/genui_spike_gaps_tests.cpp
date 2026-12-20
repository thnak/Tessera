// SPDX-License-Identifier: MIT
//
// The evaluator gaps that block real generated UIs (ADR-122, issue #1566), each as a minimal TSX
// source in genui_gaps.hpp. The table pins today's outcome, so a fix to the evaluator, the lowering
// or the scene build shows up here as a test to update (and as a line to delete from the design
// note's gap list), never as silence. `genui_spike_bench gaps` prints the same table.

#include "genui_spike_support.hpp"
#include "scene_session.hpp"
#include "tessera/ui/automation/scene_snapshot.hpp"

#include <string>

namespace {

using namespace genui_test;
namespace cli = tessera::compiler::codegen::cli;

void test_every_gap_has_its_pinned_outcome() {
    for (const gs::Gap& gap : gs::kGaps) {
        const std::string got = gs::gap_outcome(gap);
        check(got == gap.expected, std::string(gap.id) + ": expected '" +
                                       std::string(gap.expected) + "', got '" + got + "'");
    }
}

// A dynamic inline style value reaches the box (#1799): `width: w` is evaluated from state by the
// scene build, so it starts at the state's value and moves when a click changes the state. The
// literal form keeps working, and the two forms are the same observation at the same point in the
// tree's life.
void test_a_dynamic_inline_style_value_moves_the_bounds() {
    constexpr std::string_view source = R"tsx(import { useState } from "tessera";
export function A() {
  const [w, setW] = useState<int>(40);
  return (
    <View>
      <View aria-label="static" style={{ width: 40, height: 20 }}><Text>s</Text></View>
      <View aria-label="Grow" onClick={() => setW(w + 20)} style={{ width: w, height: 20 }}><Text>d</Text></View>
    </View>
  );
}
)tsx";
    Sandbox box = make(source);
    check(box.ok(), "the dynamic style source evaluates");
    if (!box.ok()) {
        return;
    }
    const auto width_of = [&](std::string_view name) {
        for (const auto& node : box.instance->snapshot().nodes) {
            if (node.name == name) {
                return node.bounds.width;
            }
        }
        return -1.0f;
    };
    check(width_of("static") == 40.0f, "a literal inline width is applied");
    check(width_of("Grow") == 40.0f, "the state-driven inline width starts at the state's value");
    (void)box.instance->click("Grow");
    check(width_of("Grow") == 60.0f, "and moves when the state changes");
}

// A loop item inside a handler works (#1196/#1199): the handler runs with the item it was built
// for.
void test_a_loop_item_reaches_its_handler() {
    Sandbox box = make(gs::kGaps[7].source);
    check(box.ok(), "the loop source evaluates");
    if (!box.ok()) {
        return;
    }
    (void)box.instance->click("b");
    const auto* sel = cell(*box.instance, "state::sel");
    check(sel != nullptr && sel->as_string() != nullptr && *sel->as_string() == "b",
          "the second row selected itself");
}

// The production preview session types into a TextInput and runs the TextChangeEvent handler; the
// sandbox Instance of this spike has no text path, so wiring one is the gap, not the evaluator.
void test_the_preview_session_runs_a_text_change_payload_handler() {
    auto unit = gs::compile(gs::kGaps[1].source, gs::repository_package(), {});
    check(unit.has_value(), "the input source compiles");
    if (!unit) {
        return;
    }
    cli::PreviewSession session((*unit)->module, (*unit)->selected(), style()->sheet(),
                                cli::PreviewSession::Options{});
    check(session.built(), "the session builds the input scene: " + session.build_error());
    std::uint64_t field = 0;
    if (auto taken = tessera::ui::automation::snapshot_scene(session.root())) {
        for (const auto& node : taken->nodes) {
            field = node.kind == "TextInput" ? node.ui_id : field;
        }
    }
    check(field != 0, "the scene has a TextInput");
    (void)session.click(field); // focus it
    cli::PreviewInput typed;
    typed.kind = cli::PreviewInput::Kind::Text;
    typed.text = "hi";
    (void)session.dispatch(typed);
    const auto text = session.scope().find("state::text");
    check(text != session.scope().end() && text->second.as_string() != nullptr &&
              *text->second.as_string() == "hi",
          "typing reached the handler through the TextChangeEvent payload");
}

} // namespace

int main() {
    test_every_gap_has_its_pinned_outcome();
    test_a_dynamic_inline_style_value_moves_the_bounds();
    test_a_loop_item_reaches_its_handler();
    test_the_preview_session_runs_a_text_change_payload_handler();
    return finish("genui_spike_gaps_tests");
}
