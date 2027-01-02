// SPDX-License-Identifier: MIT
//
// Keyboard focus in the interpreted tree (the preview and `tessera_dev`): what generated code makes
// a Tab stop - a link, a `tabIndex` node, a control - is one here too, and an app's own
// `:focus-visible` rule applies to it.

#include "scene_canvas_test_support.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/key_code.hpp"

namespace {

using namespace canvas_test;

constexpr std::string_view kPage = R"(import "./Preview.css";
export function Page(): Node {
  return (
    <View className="theme">
      <a href="/trips" className="link">Trips</a>
      <Text tabIndex={0} role="button" aria-label="Card">Card</Text>
      <Text tabIndex={-1} role="button" aria-label="Skipped">Skipped</Text>
      <Button>Go</Button>
    </View>
  );
}
)";

constexpr std::string_view kRing = R"(
.theme { --w: 2px; --ring: #ff0000; }
:focus-visible { outline: var(--w) solid var(--ring); outline-offset: 2px; }
)";

std::string computed(const cli::CanvasSceneSession& session, const ui::Node& node,
                     std::string_view property) {
    ui::style::SceneStyleTree tree(*session.root());
    const ui::style::ComputedStyle style = tree.compute(session.sheet(), node);
    const auto value = style.find(property);
    return value != nullptr ? std::string(*value) : std::string();
}

void test_tab_reaches_links_and_rings_them() {
    cli::CanvasSceneSession session;
    cli::CanvasSessionSource source = source_for(kPage, "ui/Page.tsx");
    source.stylesheet = kRing;
    const std::string error = session.start(source);
    expect(error.empty(), "the page starts: " + error);
    CanvasHarness canvas;
    if (!error.empty() || !canvas.ready()) {
        return;
    }
    (void)canvas.draw(session);

    std::vector<std::string> stops;
    for (int index = 0; index < 3; ++index) {
        const cli::CanvasPointerResult tab =
            session.key(cli::PreviewInput::Kind::KeyDown, ui::key::kTab, 0, false);
        const ui::Node* focused = session.router()->focus_manager().focused();
        if (!tab.handled || focused == nullptr) {
            break;
        }
        stops.emplace_back(focused->element_kind());
        expect(tab.focus_visible, "the keyboard ring shows");
        expect(computed(session, *focused, "outline-style") == "solid",
               "the app's :focus-visible rule applies, got `" +
                   computed(session, *focused, "outline-style") + "`");
        (void)canvas.draw(session);
    }
    expect(stops.size() == 3, "Tab visits the link, the tabIndex node and the button, got " +
                                  std::to_string(stops.size()));
    const cli::CanvasPointerResult leave =
        session.key(cli::PreviewInput::Kind::KeyDown, ui::key::kTab, 0, false);
    expect(leave.left, "a tabIndex={-1} node is not the end of the Tab order");
}

} // namespace

int main() {
    test_tab_reaches_links_and_rings_them();
    return canvas_test::failures() == 0 ? 0 : 1;
}
