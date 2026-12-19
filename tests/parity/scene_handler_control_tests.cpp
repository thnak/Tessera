// SPDX-License-Identifier: MIT
//
// Issue #1533 slice C in the design-time preview session: a click handler with `break`/
// `continue` and an early `return;` runs through the real session (hit test -> router -> click
// synthesis -> IR actions -> state cells) and leaves exactly the cells the TSX describes. The
// evaluator/codegen parity for the same shapes is `handler_control_parity`.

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
        tessera::testing::err() << "scene_handler_control: " << message << "\n";
        ++failures;
    }
    return condition;
}

ui::style::CompiledStyleSheet preview_sheet() {
    return ui::style::compile_stylesheet("View { display: flex; flex-direction: column; }\n"
                                         "Text { display: block; height: 24px; font-size: 16px; }\n"
                                         "Button { width: 120px; height: 32px; }\n");
}

constexpr const char* kControl = R"(
export function Control(): Node {
  const [items, setItems] = useState<int[]>([1, 2, 3, 4, 5]);
  const [total, setTotal] = useState<int>(0);
  const [seen, setSeen] = useState<int>(0);
  const [label, setLabel] = useState<string>("idle");

  return (
    <View>
      <Text>{label}</Text>
      <Button onClick={() => {
        setLabel("running");
        for (const x of items) {
          if (x === 2) { continue; }
          if (x === 4) { break; }
          setSeen(seen + 1);
          setTotal(total + x);
        }
        if (total === 0) { return; }
        setLabel("done");
      }}>Run</Button>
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
    auto evaluated = cli::evaluate_source(text, options().file, options().salt, "Control");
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

void test_click_handler_control_matches_parity_runner() {
    const std::uint64_t button = button_id(kControl);
    if (!expect(button != 0, "the control button has an automation id")) {
        return;
    }
    auto evaluated = cli::evaluate_source(kControl, options().file, options().salt, "Control");
    if (!expect(evaluated.has_value(), "the control source evaluates")) {
        return;
    }
    const std::string script_text =
        "click " + std::to_string(button) + "\nclick " + std::to_string(button) + "\n";
    auto script = tessera::parity::parse_script(script_text);
    if (!expect(script.has_value(), "the script parses")) {
        return;
    }
    const ui::style::CompiledStyleSheet sheet = preview_sheet();
    cli::PreviewSession::Options session_options;
    cli::PreviewSession session(evaluated->module, evaluated->selected(), sheet, session_options);
    if (!expect(session.built(), "the control scene builds")) {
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
    // Click 1: skip 2, break at 4 -> seen 2 (1,3), total 4 (1+3), label done (total was 0 at
    // the guard only before the loop wrote it... the guard reads the pre-click total, so the
    // first click still returns early after the loop and the label stays "running").
    // Click 2: total is 4 at the guard... the loop runs first: seen 4, total 8, then the guard
    // reads 8 and the label becomes "done".
    expect(int_cell(session.state(), "state::total") == "8",
           "two clicks left total at 8, got " + int_cell(session.state(), "state::total"));
    expect(int_cell(session.state(), "state::seen") == "4",
           "two clicks left seen at 4, got " + int_cell(session.state(), "state::seen"));
    expect(text_cell(session.state(), "state::label") == "done",
           "the second click reached the done write, got " +
               text_cell(session.state(), "state::label"));
}

} // namespace

int main() {
    test_click_handler_control_matches_parity_runner();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "scene_handler_control: ok\n";
    return 0;
}
