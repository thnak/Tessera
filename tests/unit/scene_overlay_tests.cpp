// SPDX-License-Identifier: MIT

// The declarative <Overlay> in the preview (ADR-081, docs/design/overlay-lowering.md): the preview
// has no OverlayHost, so it mounts the element's content inline under a placeholder node and shows
// the open state whatever `open` evaluates to. One TSX component with an anchored overlay is
// compiled through the real front end (the #656 fixture's compile helper) and previewed; no
// browser, no clock.

#include "tessera/testing/err_stream.hpp"
#include "codegen_pending_tsx_fixture.hpp"
#include "scene_interaction.hpp"
#include "scene_project.hpp"
#include "scene_session.hpp"
#include "scene_stylesheet.hpp"
#include "tessera/ui/automation/scene_snapshot.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace {

namespace cli = tessera::compiler::codegen::cli;
namespace fixture = tessera::test::pending_tsx;
namespace automation = tessera::ui::automation;
namespace ui = tessera::ui;

int g_failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "scene_overlay: " << message << "\n";
        ++g_failures;
    }
}

constexpr const char* kSource =
    "export function Menu() {\n"
    "  const [open, setOpen] = useState<bool>(false);\n"
    "  const trigger = useRef<Button>(null);\n"
    "  return (\n"
    "    <View>\n"
    "      <Button ref={trigger} onClick={() => setOpen(true)}><Text>Open</Text></Button>\n"
    "      <Overlay open={open} anchor={trigger} side=\"bottom\" onDismiss={() => "
    "setOpen(false)}>\n"
    "        <View><Text>Panel</Text></View>\n"
    "      </Overlay>\n"
    "      <Text>after</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

bool has_text(const ui::Node& node, std::string_view text) {
    const std::optional<ui::PaintData>& paint = node.paint_data();
    if (paint && paint->text == text) {
        return true;
    }
    for (const auto& child : node.children()) {
        if (has_text(*child, text)) {
            return true;
        }
    }
    return false;
}

const ui::Node* find_kind(const ui::Node& node, std::string_view kind) {
    if (node.element_kind() == kind) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (const ui::Node* found = find_kind(*child, kind)) {
            return found;
        }
    }
    return nullptr;
}

std::uint64_t button_id(const cli::PreviewSession& session) {
    const auto snapshot = automation::snapshot_scene(session.root());
    if (snapshot) {
        for (const automation::UiSnapshotNode& node : snapshot->nodes) {
            if (node.kind == "Button") {
                return node.ui_id;
            }
        }
    }
    return 0;
}

void run() {
    std::string error;
    const auto module = fixture::compile(kSource, error);
    expect(module.has_value(), "the fixture compiles: " + error);
    if (!module) {
        return;
    }
    const cli::ir::Component& component = module->components.back();
    const auto sheet =
        cli::compile_preview_stylesheet({}, cli::preview_media_context(320.0f, 240.0f, 1.0f));
    cli::PreviewSession session(*module, component, sheet, cli::PreviewSession::Options{});
    expect(session.built(), "the session builds: " + session.build_error());
    if (!session.built()) {
        return;
    }

    // Closed (`open` is false), and the content is still in the preview: inline, under a
    // placeholder that is a child of the container the element was written in.
    expect(has_text(session.root(), "Panel"), "the content is mounted inline");
    expect(has_text(session.root(), "Open") && has_text(session.root(), "after"),
           "the rest of the component is unchanged");
    const ui::Node* placeholder = find_kind(session.root(), "Overlay");
    expect(placeholder != nullptr, "a placeholder node stands for the overlay");
    if (placeholder != nullptr) {
        expect(placeholder->parent() != nullptr && placeholder->parent()->element_kind() == "View",
               "the placeholder sits where the element was written");
        expect(placeholder->children().size() == 1 && has_text(*placeholder, "Panel"),
               "the placeholder holds the one content subtree");
    }

    // The state change rebuilds the same tree: the preview shows the open state either way.
    const std::uint64_t button = button_id(session);
    expect(button != 0, "the trigger is addressable");
    expect(session.click(button).found, "the click reaches the trigger");
    expect(session.built(), "the tree rebuilds after the click: " + session.build_error());
    expect(has_text(session.root(), "Panel") && find_kind(session.root(), "Overlay") != nullptr,
           "the content is still shown after `open` becomes true");
}

} // namespace

int main() {
    run();
    return g_failures == 0 ? 0 : 1;
}
