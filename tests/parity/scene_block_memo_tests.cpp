// SPDX-License-Identifier: MIT
//
// Issue #1533 slice D in the design-time preview session: a branching block-body `useMemo`
// (guards over a shared local) folds to one conditional expression, and a click handler that
// copies the memo's value into state cell `label` runs through the real session (hit test ->
// router -> click synthesis -> IR actions -> state cells). The labels step through every
// branch of the memo as the score climbs, and the session state matches the parity runner.

#include "parity_runner.hpp"
#include "scene_evaluate.hpp"
#include "scene_interaction.hpp"
#include "scene_session.hpp"
#include "tessera/compiler/ir/module.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/state_snapshot.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <variant>

namespace {

namespace cli = tessera::compiler::codegen::cli;
namespace ui = tessera::ui;

int failures = 0;

bool expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "scene_block_memo: " << message << "\n";
        ++failures;
    }
    return condition;
}

ui::style::CompiledStyleSheet preview_sheet() {
    return ui::style::compile_stylesheet("View { display: flex; flex-direction: column; }\n"
                                         "Text { display: block; height: 24px; font-size: 16px; }\n"
                                         "Button { width: 120px; height: 32px; }\n");
}

constexpr const char* kScore = R"(
export function Score(): Node {
  const [score, setScore] = useState<int>(0);
  const [label, setLabel] = useState<string>("idle");

  const verdict = useMemo(() => {
    const doubled = score * 2;
    if (doubled >= 20) {
      return "high";
    }
    if (doubled >= 10) {
      return "mid";
    }
    return "low";
  }, [score]);

  return (
    <View>
      <Text>{label} {score}</Text>
      <Button onClick={() => {
        setScore(score + 4);
        setLabel(verdict);
      }}>Bump</Button>
    </View>
  );
}
)";

const cli::ScenePreviewOptions& options() {
    static const cli::ScenePreviewOptions value = [] {
        cli::ScenePreviewOptions made;
        made.file = "ui/Preview.tsx";
        made.salt = "preview";
        return made;
    }();
    return value;
}

std::uint64_t button_id(const std::string& text) {
    auto evaluated = cli::evaluate_source(text, options().file, options().salt, "Score");
    if (!evaluated) {
        return 0;
    }
    struct Walk {
        static std::uint64_t find(const tessera::compiler::ir::Node& node) {
            if (node.kind == tessera::compiler::ir::NodeKind::Button &&
                !node.automation_id.empty()) {
                return std::stoull(node.automation_id);
            }
            for (const auto& child : node.children) {
                if (const std::uint64_t found = find(child); found != 0) {
                    return found;
                }
            }
            return 0;
        }
    };
    return Walk::find(evaluated->selected().root);
}

std::string int_cell(const ui::StateSnapshot& state, std::string_view name) {
    for (const ui::StateCell& cell : state) {
        if (cell.name != name) {
            continue;
        }
        if (const int* value = std::get_if<int>(&cell.value)) {
            return std::to_string(*value);
        }
        return "(not an int)";
    }
    return "(missing)";
}

std::string text_cell(const ui::StateSnapshot& state, std::string_view name) {
    for (const ui::StateCell& cell : state) {
        if (cell.name != name) {
            continue;
        }
        if (const std::string* value = std::get_if<std::string>(&cell.value)) {
            return *value;
        }
        return "(not a string)";
    }
    return "(missing)";
}

void test_click_block_memo_matches_parity_runner() {
    const std::uint64_t button = button_id(kScore);
    if (!expect(button != 0, "the score button has an automation id")) {
        return;
    }
    auto evaluated = cli::evaluate_source(kScore, options().file, options().salt, "Score");
    if (!expect(evaluated.has_value(), "the score source evaluates")) {
        return;
    }
    std::string script_text;
    for (int i = 0; i < 4; ++i) {
        script_text += "click " + std::to_string(button) + "\n";
    }
    auto script = tessera::parity::parse_script(script_text);
    if (!expect(script.has_value(), "the script parses")) {
        return;
    }
    const ui::style::CompiledStyleSheet sheet = preview_sheet();
    cli::PreviewSession::Options session_options;
    cli::PreviewSession session(evaluated->module, evaluated->selected(), sheet, session_options);
    if (!expect(session.built(), "the score scene builds")) {
        return;
    }
    const tessera::parity::NativeSide native =
        [&session](
            const tessera::parity::Step* step) -> std::expected<ui::StateSnapshot, std::string> {
        if (step == nullptr) {
            return session.state();
        }
        const cli::PreviewClickResult click = session.click(std::stoull(step->target));
        if (!click.found) {
            return std::unexpected("no visible node carries automation id " + step->target);
        }
        if (!click.dispatched) {
            return std::unexpected("the click on " + step->target + " dispatched no event");
        }
        return session.state();
    };
    const tessera::parity::Report report =
        tessera::parity::run_parity(evaluated->module, evaluated->selected(), *script, native);
    expect(report.ok(),
           "scripted clicks match the parity runner:\n" + tessera::parity::format_report(report));
    // A `set` assigns immediately, so the memo reads the just-set score: click 1 copies "low"
    // (4 -> doubled 8), click 2 "mid" (8 -> 16), click 3 "high" (12 -> 24), click 4 "high"
    // (16 -> 32); the score ends at 16.
    expect(int_cell(session.state(), "state::score") == "16",
           "four clicks left score at 16, got " + int_cell(session.state(), "state::score"));
    expect(text_cell(session.state(), "state::label") == "high",
           "the folded memo's top branch won the last click, got " +
               text_cell(session.state(), "state::label"));
}

} // namespace

int main() {
    test_click_block_memo_matches_parity_runner();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "scene_block_memo: ok\n";
    return 0;
}
