// SPDX-License-Identifier: MIT

// FieldLabel and FieldStatus (issue #1386, ADR-133, docs/specs/components/FieldLabel.md and
// FieldStatus.md): the field parts are multi-root library components, and Field, TextField and
// TextAreaField compose them without changing their scene trees. The package sources lower,
// validate and generate C++, and the preview tree of each field is the tree the hand-written
// version built: the label line, the control (or the caller's widget) and the status lines, all
// direct children of the field container, with no wrapper node.
//
// The label line-box case (issue #1702): `textfield.css` and `number-input.css` reserve the label's
// line height (`min-height: var(--line-height-label)`), so the control starts below the label plus
// its margin even when the measurer reports no line-box height at all. The box is read off the
// laid-out preview tree, never a constant restated here: the token's 16px is the Instrument theme's
// own value, read back out of the asset the preview was themed with.

#include "scene_dynamic_test_support.hpp"
#include "scene_project.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/theme/theme_asset.hpp"
#include "tessera/ui/text/text_measure.hpp"

#include <array>
#include <cmath>
#include <fstream>
#include <iterator>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifndef TESSERA_LIBRARY_DIR
#error "TESSERA_LIBRARY_DIR must be defined by the build"
#endif

namespace {

namespace cli = tessera::compiler::codegen::cli;
namespace test = scene_dynamic_test;
namespace ui = tessera::ui;

int g_failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "library_field_parts: " << message << "\n";
        ++g_failures;
    }
}

std::string read(const std::string& name) {
    std::ifstream in(std::string(TESSERA_LIBRARY_DIR) + "/" + name, std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    expect(!text.empty(), name + " is readable");
    return text;
}

// The page: each field component once, with the status lines the hand-written trees showed.
constexpr std::string_view kPage = R"(
import { Field } from "./Field";
import { TextField } from "./TextField";
import { TextAreaField } from "./TextAreaField";
export function Page() {
  return (
    <View className="page">
      <TextField label="Name" helper="Your name" />
      <TextAreaField label="Bio" error="Too short" />
      <Field name="email" label="Email" value="a@b.c" error="">
        <TextInput className="widget" aria-label="Email" />
      </Field>
    </View>
  );
}
)";

// The class names of a node's children, `-` for a node without one (an instance host).
std::string classes(const ui::Node& node) {
    std::string out;
    for (const auto& child : node.children()) {
        const std::string_view name = child->class_name();
        out += (out.empty() ? "" : "|") + std::string(name.empty() ? "-" : name);
    }
    return out;
}

void test_field_trees() {
    const std::vector<std::pair<std::string, std::string>> files = {
        {"ui/FieldLabel.tsx", read("FieldLabel.tsx")},
        {"ui/FieldStatus.tsx", read("FieldStatus.tsx")},
        {"ui/Field.tsx", read("Field.tsx")},
        {"ui/TextField.tsx", read("TextField.tsx")},
        {"ui/TextAreaField.tsx", read("TextAreaField.tsx")},
        {"ui/Page.tsx", std::string(kPage)},
    };
    std::vector<cli::ProjectFile> sources;
    for (const auto& [path, text] : files) {
        sources.push_back(cli::ProjectFile{path, text});
    }
    cli::ProjectInput project;
    project.sources = sources;
    project.entry = "ui/Page.tsx";
    cli::PreparedScene scene =
        cli::prepare_scene(project, test::options_for("ui/Page.tsx"), "Page");
    expect(scene.error.empty(), "the field page prepares: " + scene.error);
    if (!scene.error.empty() || scene.root == nullptr || scene.root->children().empty()) {
        return;
    }
    // page > [TextField host, TextAreaField host, Field host]; each host holds the field container.
    const ui::Node& page = *scene.root->children()[0];
    expect(page.children().size() == 3, "three field instances: " + classes(page));
    if (page.children().size() != 3) {
        return;
    }
    const auto container = [&](std::size_t index) -> const ui::Node& {
        return *page.children()[index]->children()[0];
    };
    expect(classes(container(0)) == "ttf-label|ttf-input|ttf-help",
           "TextField: label, input and the help line, no wrapper: " + classes(container(0)));
    expect(classes(container(1)) == "ttf-label|ttf-area|ttf-error",
           "TextAreaField: label, area and the error line: " + classes(container(1)));
    expect(container(2).class_name() == "field tfield" && classes(container(2)) == "-|-|-|widget",
           "Field: label, value, error, then the widget: " + classes(container(2)));
    std::string error;
    const std::string texts = test::join(test::texts(test::snapshot_of(scene, error)));
    expect(texts.find("Name | Your name") != std::string::npos &&
               texts.find("Bio | Too short") != std::string::npos &&
               texts.find("Email | a@b.c") != std::string::npos,
           "the label and status texts are painted in order: " + texts);
}

// A measurer that reports no line-box height, as `FontTextMeasurer` does when no face supplies
// metrics: the width is still the stub's fixed advance, the height is the default zero.
class ZeroHeightMeasurer final : public ui::text::TextMeasurer {
public:
    [[nodiscard]] ui::text::TextMetrics measure(std::string_view text,
                                                const ui::text::TextStyle& style,
                                                const ui::text::TextConstraints&) const override {
        return ui::text::TextMetrics{static_cast<float>(text.size()) * style.font_size * 0.5f, 0.0f,
                                     0.0f, 1};
    }
};

const ui::Node* find_by_class(const ui::Node& node, std::string_view class_name) {
    if (node.class_name() == class_name) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (const ui::Node* found = find_by_class(*child, class_name)) {
            return found;
        }
    }
    return nullptr;
}

bool near(float left, float right) {
    return std::fabs(left - right) <= 0.01f;
}

// The px value of a theme length token, or NaN when the asset or the token is missing, so a
// missing token fails the assertion instead of quietly passing on a spelled-out constant.
float token_px(const std::string& theme_json, std::string_view token) {
    const auto asset = ui::style::parse_theme_asset(theme_json);
    if (!asset) {
        return std::numeric_limits<float>::quiet_NaN();
    }
    const ui::style::Theme* theme = asset->find("instrument-light");
    if (theme == nullptr) {
        return std::numeric_limits<float>::quiet_NaN();
    }
    const ui::style::ThemeToken* token_found = theme->find(token);
    if (token_found == nullptr) {
        return std::numeric_limits<float>::quiet_NaN();
    }
    const std::string& value = token_found->value;
    const std::size_t digits = value.find_first_not_of("0123456789.");
    if (digits == std::string::npos || value.substr(digits) != "px") {
        return std::numeric_limits<float>::quiet_NaN();
    }
    return std::stof(value);
}

void expect_label_reserves_its_line(const std::string& label_class,
                                    const std::string& control_class,
                                    const cli::PreparedScene& scene, float line_px, float gap_px,
                                    std::string_view what) {
    const ui::Node* label =
        scene.root != nullptr ? find_by_class(*scene.root, label_class) : nullptr;
    expect(label != nullptr, std::string(what) + ": the label node is in the tree");
    const ui::Node* control =
        scene.root != nullptr ? find_by_class(*scene.root, control_class) : nullptr;
    expect(control != nullptr, std::string(what) + ": the control node is in the tree");
    if (label == nullptr || control == nullptr) {
        return;
    }
    expect(near(label->bounds().height, line_px),
           std::string(what) + ": the label box reserves the token line height " +
               std::to_string(line_px) + "px, got " + std::to_string(label->bounds().height) +
               "px under a heightless measurer");
    expect(near(control->bounds().y, label->bounds().y + line_px + gap_px),
           std::string(what) + ": the control starts below the label box plus its margin, got y=" +
               std::to_string(control->bounds().y) + " under a heightless measurer");
}

void test_labels_reserve_their_line_box() {
    const std::string theme_json = read("themes/instrument.theme.json");
    const float line_px = token_px(theme_json, "--line-height-label");
    const float gap_px = token_px(theme_json, "--space-1");
    const float resolved = token_px(theme_json, "--control-height");
    expect(!std::isnan(line_px) && !std::isnan(gap_px),
           "the Instrument theme defines the label line height and the label gap as px lengths");
    expect(!std::isnan(resolved), "the Instrument theme defines the control height as a px length");
    if (std::isnan(line_px) || std::isnan(gap_px)) {
        return;
    }
    const auto measurer = std::make_shared<ZeroHeightMeasurer>();

    // NumberInput (number-input.css, `.tni-label`): two fields stacked, as the report stacks them.
    const std::string number_page = R"(
import "./Preview.css";
import { NumberInput } from "./NumberInput";
export function Page() {
  return (
    <View>
      <NumberInput label="Population" defaultValue={5} />
      <NumberInput label="Elites" defaultValue={2} />
    </View>
  );
}
)";
    const std::string number_css = read("number-input.css");
    const std::string number_tsx = read("NumberInput.tsx");
    const std::array<cli::ProjectFile, 3> number_sources{
        cli::ProjectFile{"ui/Page.tsx", number_page},
        cli::ProjectFile{"ui/NumberInput.tsx", number_tsx},
        cli::ProjectFile{"ui/Preview.css", number_css},
    };
    const std::array<cli::ProjectFile, 1> number_sheets{
        cli::ProjectFile{"ui/Preview.css", number_css},
    };
    cli::ProjectInput number_project;
    number_project.sources = number_sources;
    number_project.stylesheets = number_sheets;
    number_project.entry = "ui/Page.tsx";
    number_project.theme_asset = theme_json;
    number_project.theme_id = "instrument-light";
    cli::ScenePreviewOptions options = test::options_for("ui/Page.tsx");
    const cli::PreparedScene number_scene =
        cli::prepare_scene(number_project, options, "Page", measurer);
    expect(number_scene.error.empty(), "the NumberInput page prepares: " + number_scene.error);
    if (number_scene.error.empty()) {
        expect_label_reserves_its_line("tni-label", "tni-row", number_scene, line_px, gap_px,
                                       "number-input.css `.tni-label`");
    }

    // TextField (textfield.css, `.ttf-label`, through the multi-root FieldLabel): the same reserve.
    const std::string text_page = R"(
import "./Preview.css";
import { TextField } from "./TextField";
export function Page() {
  return (
    <View>
      <TextField label="Name" defaultValue="x" />
    </View>
  );
}
)";
    const std::string textfield_css = read("textfield.css");
    const std::string textfield_tsx = read("TextField.tsx");
    const std::string field_label_tsx = read("FieldLabel.tsx");
    const std::string field_status_tsx = read("FieldStatus.tsx");
    const std::array<cli::ProjectFile, 5> text_sources{
        cli::ProjectFile{"ui/Page.tsx", text_page},
        cli::ProjectFile{"ui/TextField.tsx", textfield_tsx},
        cli::ProjectFile{"ui/FieldLabel.tsx", field_label_tsx},
        cli::ProjectFile{"ui/FieldStatus.tsx", field_status_tsx},
        cli::ProjectFile{"ui/Preview.css", textfield_css},
    };
    const std::array<cli::ProjectFile, 1> text_sheets{
        cli::ProjectFile{"ui/Preview.css", textfield_css},
    };
    cli::ProjectInput text_project;
    text_project.sources = text_sources;
    text_project.stylesheets = text_sheets;
    text_project.entry = "ui/Page.tsx";
    text_project.theme_asset = theme_json;
    text_project.theme_id = "instrument-light";
    const cli::PreparedScene text_scene =
        cli::prepare_scene(text_project, options, "Page", measurer);
    expect(text_scene.error.empty(), "the TextField page prepares: " + text_scene.error);
    if (text_scene.error.empty()) {
        expect_label_reserves_its_line("ttf-label", "ttf-input", text_scene, line_px, gap_px,
                                       "textfield.css `.ttf-label`");
    }
}

} // namespace

int main() {
    test_field_trees();
    test_labels_reserve_their_line_box();
    if (g_failures != 0) {
        tessera::testing::err() << g_failures << " library field parts check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "library field parts tests passed\n";
    return 0;
}
