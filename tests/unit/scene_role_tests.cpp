// SPDX-License-Identifier: MIT
//
// An expression `role` is dynamic metadata applied per build (Item's `as`, FR6), split from
// scene_component_tests.cpp by size: a mounted View's role and its option-form
// `aria-selected` follow the state that rewrites them.

#include "scene_dynamic_test_support.hpp"
#include "scene_session.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace cli = tessera::compiler::codegen::cli;
namespace test = scene_dynamic_test;
namespace ir = tessera::compiler::ir;

int g_failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "scene_component: " << message << "\n";
        ++g_failures;
    }
}

std::vector<std::uint64_t> button_ids(const tessera::ui::Node& root) {
    std::vector<std::uint64_t> ids;
    const auto snapshot = tessera::ui::automation::snapshot_scene(root);
    if (snapshot) {
        for (const auto& node : snapshot->nodes) {
            if (node.kind == "Button") {
                ids.push_back(node.ui_id);
            }
        }
    }
    return ids;
}

// An expression role is dynamic metadata: the preview evaluates it per build, so a state change
// that rewrites the role is on the node afterwards — and the aria-selected that belongs only to
// the option form is absent before and present after (the empty dynamic value is no attribute).
void test_expression_role_follows_state() {
    constexpr std::string_view source = R"(export function Page(): Node {
  const [mode, setMode] = useState<string>("row");
  const role = mode === "option" ? "option" : "listitem";
  return (
    <View>
      <View role={role} aria-label="Row" aria-selected={mode === "option" ? "true" : ""}>
        <Text>Row</Text>
      </View>
      <Button onClick={() => setMode("option")}>Make option</Button>
    </View>
  );
}
)";
    cli::PreparedScene scene = cli::prepare_scene(source, test::options_for("ui/Page.tsx"), "Page");
    expect(scene.error.empty(), "the expression-role source prepares: " + scene.error);
    if (!scene.error.empty() || !scene.sheet.has_value()) {
        return;
    }
    const ir::Component* page = nullptr;
    for (const auto& component : scene.module.components) {
        page = component.name == "Page" ? &component : page;
    }
    cli::PreviewSession::Options options;
    cli::PreviewSession session(scene.module, *page, *scene.sheet, options);
    expect(session.built(), "the session builds: " + session.build_error());

    const auto find_row = [&session]() -> const tessera::ui::Node* {
        std::vector<const tessera::ui::Node*> pending{&session.root()};
        while (!pending.empty()) {
            const tessera::ui::Node* node = pending.back();
            pending.pop_back();
            if (node->role() == "listitem" || node->role() == "option") {
                return node;
            }
            for (const auto& child : node->children()) {
                pending.push_back(child.get());
            }
        }
        return nullptr;
    };
    const auto selected_of = [](const tessera::ui::Node& node) -> std::string {
        for (const tessera::ui::AriaAttribute& pair : node.aria_attributes()) {
            if (pair.name == "aria-selected") {
                return std::string(pair.value);
            }
        }
        return "<absent>";
    };

    const tessera::ui::Node* before = find_row();
    expect(before != nullptr && before->role() == "listitem", "the row starts as a listitem");
    if (before != nullptr) {
        expect(selected_of(*before) == "<absent>", "the listitem form carries no aria-selected");
    }
    const auto buttons = button_ids(session.root());
    expect(buttons.size() == 1, "the mode button is addressable");
    if (buttons.empty()) {
        return;
    }
    (void)session.click(buttons[0]);
    const tessera::ui::Node* after = find_row();
    expect(after != nullptr && after->role() == "option", "the role follows the state to option");
    if (after != nullptr) {
        expect(selected_of(*after) == "true", "the option form carries aria-selected=true");
    }
}

} // namespace

int main() {
    test_expression_role_follows_state();
    return g_failures == 0 ? 0 : 1;
}
