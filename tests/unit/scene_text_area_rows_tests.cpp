// SPDX-License-Identifier: MIT
//
// `<textarea rows>` in the design-time preview (issue #606): the field is as tall as Chrome's, one
// 1.2em line per row plus the control's padding and border, as generated code sizes it.

#include "scene_dynamic_test_support.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"

#include <string_view>

namespace {

namespace cli = tessera::compiler::codegen::cli;
namespace test = scene_dynamic_test;

// The import makes the preview drop its own fallback sheet, so only the user-agent sheet applies.
constexpr std::string_view kSource = R"(import "./Preview.css";
export function Area(): Node {
  return (
    <View>
      <textarea rows={5} />
      <textarea />
    </View>
  );
}
)";

} // namespace

int main() {
    cli::ScenePreviewOptions options = test::options_for(test::kFile);
    options.stylesheet_file = "ui/Preview.css";
    options.stylesheet = ":root { }";
    const cli::PreparedScene scene = cli::prepare_scene(kSource, options, "");
    if (!scene.error.empty() || scene.root == nullptr || scene.root->children().empty()) {
        tessera::testing::err() << "scene_text_area_rows: " << scene.error << "\n";
        return 1;
    }
    const auto& view = *scene.root->children().front();
    if (view.children().size() != 2) {
        tessera::testing::err() << "scene_text_area_rows: expected two fields\n";
        return 1;
    }
    // 5 rows: 5 * 16px of content + 6px of padding and border; the default two rows are 38px.
    const float five = view.children()[0]->bounds().height;
    const float two = view.children()[1]->bounds().height;
    if (five < 85.5f || five > 86.5f || two < 37.5f || two > 38.5f) {
        tessera::testing::err() << "scene_text_area_rows: heights " << five << " and " << two
                                << "\n";
        return 1;
    }
    return 0;
}
