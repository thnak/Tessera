// SPDX-License-Identifier: MIT
//
// `accent-color` (CSS UI 4) reaches a widget part: the cascade publishes the engine-owned
// `--tessera-accent-color` signal from the computed value (`auto` leaves it absent), and the
// library's form-control stylesheets read it with the theme `--accent` as the fallback. The
// engine has no native checkbox/radio/range/progress intrinsic (the schema lowers those to the
// library components), so this seam is the engine consumer; the paint test at the end shows the
// resulting fill colour through a real paint sink.

#include "tessera/foundation/value/color_value.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/color/color.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <fstream>
#include <initializer_list>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace paint = tessera::ui::paint;
namespace style = tessera::ui::style;
namespace rhi = tessera::rendering::rhi;
using tessera::ui::Node;
using tessera::ui::NodeId;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "accent_color: " << message << "\n";
        ++failures;
    }
}

std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    tessera::testing::TextBuilder text;
    text << in.rdbuf();
    return text.str();
}

std::string value_of(const style::ComputedStyle& computed, const char* property) {
    const style::StyleValue value = computed.find(property);
    return value == nullptr ? std::string{} : std::string(*value);
}

rhi::Color rgba8(int r, int g, int b, int a = 255) {
    return {static_cast<float>(r) / 255.0f, static_cast<float>(g) / 255.0f,
            static_cast<float>(b) / 255.0f, static_cast<float>(a) / 255.0f};
}

bool same_color(const rhi::Color& actual, const rhi::Color& expected) {
    return actual.r == expected.r && actual.g == expected.g && actual.b == expected.b &&
           actual.a == expected.a;
}

// The parse of a computed colour, when it is one (a var()-resolved `rgb()` and a literal both
// pass).
std::optional<rhi::Color> painted_color(const style::ComputedStyle& computed,
                                        const char* property) {
    const style::ColorParseResult parsed = style::parse_color(value_of(computed, property));
    if (!parsed.ok) {
        return std::nullopt;
    }
    return rhi::Color{parsed.color.r, parsed.color.g, parsed.color.b, parsed.color.a};
}

style::StyleNode view(std::initializer_list<std::string_view> classes = {},
                      style::StyleNode* parent = nullptr) {
    style::StyleNode node;
    node.set_tag("View");
    if (classes.size() != 0) {
        node.set_classes(classes);
    }
    node.parent = parent;
    return node;
}

// --- The engine signal -----------------------------------------------------------------

void test_engine_signal() {
    {
        const style::CompiledStyleSheet sheet =
            style::compile_stylesheet("View { color: #00ff00; }");
        style::StyleNode node = view();
        const style::ComputedStyle computed = sheet.compute(node, nullptr);
        check(computed.find("--tessera-accent-color") == nullptr,
              "auto (the initial) publishes no accent signal");
    }
    {
        const style::CompiledStyleSheet sheet =
            style::compile_stylesheet("View { accent-color: #ff0000; color: #00ff00; }");
        style::StyleNode node = view();
        const style::ComputedStyle computed = sheet.compute(node, nullptr);
        check(value_of(computed, "--tessera-accent-color") == "rgb(255, 0, 0)",
              "a declared accent-colour is published");
    }
    {
        const style::CompiledStyleSheet sheet =
            style::compile_stylesheet("View { accent-color: currentColor; color: #00ff00; }");
        style::StyleNode node = view();
        const style::ComputedStyle computed = sheet.compute(node, nullptr);
        check(value_of(computed, "--tessera-accent-color") == "rgb(0, 255, 0)",
              "currentColor resolves to the element's colour");
    }
    {
        // `currentColor` is a computed keyword, so an inheriting child resolves it against its own
        // `color`, exactly as CSS does for an inherited `currentColor`.
        const style::CompiledStyleSheet sheet = style::compile_stylesheet(
            "#root { accent-color: currentColor; color: #00ff00; } .part { color: #0000ff; }");
        style::StyleNode root = view();
        root.set_id("root");
        const style::ComputedStyle root_style = sheet.compute(root, nullptr);
        check(value_of(root_style, "--tessera-accent-color") == "rgb(0, 255, 0)",
              "the root resolves currentColor to its own colour");
        style::StyleNode part = view({"part"}, &root);
        const style::ComputedStyle part_style = sheet.compute(part, &root_style);
        check(value_of(part_style, "--tessera-accent-color") == "rgb(0, 0, 255)",
              "a child with its own color resolves currentColor against that colour");
    }
    {
        // A var()-valued accent-colour is finished by the normal computed-value pass before the
        // signal's consumers read it.
        const style::CompiledStyleSheet sheet =
            style::compile_stylesheet("#root { --brand: #123456; accent-color: var(--brand); }");
        style::StyleNode root = view();
        root.set_id("root");
        const style::ComputedStyle computed = sheet.compute(root, nullptr);
        check(value_of(computed, "--tessera-accent-color") == "#123456",
              "a var() accent-colour resolves in the signal");
    }
}

void test_engine_signal_inheritance() {
    const style::CompiledStyleSheet sheet = style::compile_stylesheet(
        "#root { accent-color: #ff0000; } .reset { accent-color: auto; }");
    style::StyleNode root = view();
    root.set_id("root");
    const style::ComputedStyle root_style = sheet.compute(root, nullptr);
    check(value_of(root_style, "--tessera-accent-color") == "rgb(255, 0, 0)",
          "the root publishes the declared accent");

    style::StyleNode child = view({}, &root);
    const style::ComputedStyle child_style = sheet.compute(child, &root_style);
    check(value_of(child_style, "--tessera-accent-color") == "rgb(255, 0, 0)",
          "a descendant inherits the accent signal");

    style::StyleNode reset = view({"reset"}, &root);
    const style::ComputedStyle reset_style = sheet.compute(reset, &root_style);
    check(reset_style.find("--tessera-accent-color") == nullptr,
          "an explicit auto drops an inherited accent signal");
}

// --- The library parts ----------------------------------------------------------------

constexpr const char* kTokens =
    "View { --accent: #2563eb; --on-accent: #ffffff; --surface-raised: #ffffff; "
    "--border-strong: #888888; --border-width: 1px; --radius-sm: 4px; --control-height: 36px; "
    "--control-height-compact: 24px; --font-sans: sans-serif; --font-size-body: 14px; "
    "--line-height-body: 20px; --on-surface: #111111; --focus-ring: #0000ff; --space-2: 8px; "
    "--space-3: 12px; } .host-accent { accent-color: rgb(255, 0, 0); } ";

struct Sheet {
    const char* file;
    std::string root_classes;
    const char* part_classes;
    const char* property;
};

// One rule per control paints an accent-driven part; with no accent-color the part keeps the theme
// `--accent` token, and a host accent-color replaces it.
void test_library_parts() {
    const Sheet sheets[] = {
        {"checkbox.css", "tchk tchk-on", "tchk-box", "background-color"},
        {"radio.css", "trad trad-on", "trad-mark", "background-color"},
        {"switch.css", "tsw tsw-on", "tsw-track", "background-color"},
        {"range.css", "trng", "trng-fill", "background-color"},
        {"progress.css", "tprg", "tprg-fill", "background-color"},
    };
    for (const Sheet& entry : sheets) {
        const std::string css =
            std::string(kTokens) + read_file(std::string(TESSERA_LIBRARY_DIR) + "/" + entry.file);
        const style::CompiledStyleSheet sheet = style::compile_stylesheet(css);

        // Default: no accent-color anywhere, so the part paints the theme accent.
        {
            style::StyleNode root = view();
            root.set_class_text(entry.root_classes);
            const style::ComputedStyle root_style = sheet.compute(root, nullptr);
            style::StyleNode part = view({entry.part_classes}, &root);
            const style::ComputedStyle part_style = sheet.compute(part, &root_style);
            const std::optional<rhi::Color> color = painted_color(part_style, entry.property);
            check(color.has_value() && same_color(*color, rgba8(0x25, 0x63, 0xeb)),
                  std::string(entry.file) + ": default part paints --accent");
        }
        // A host accent-color reaches the part through the inherited signal.
        {
            style::StyleNode root = view();
            root.set_class_text(entry.root_classes + " host-accent");
            const style::ComputedStyle root_style = sheet.compute(root, nullptr);
            style::StyleNode part = view({entry.part_classes}, &root);
            const style::ComputedStyle part_style = sheet.compute(part, &root_style);
            const std::optional<rhi::Color> color = painted_color(part_style, entry.property);
            check(color.has_value() && same_color(*color, rgba8(255, 0, 0)),
                  std::string(entry.file) + ": host accent-color repaints the part");
        }
    }
}

// --- The paint path -------------------------------------------------------------------

class StubStyles final : public paint::StyleProvider {
public:
    void set(NodeId id, style::ComputedStyle style) {
        styles_[id] = std::move(style);
    }
    style::ComputedStyle compute(const Node& node) override {
        return styles_[node.id()];
    }

private:
    std::map<NodeId, style::ComputedStyle> styles_;
};

struct RecordedOp {
    rhi::Rect rect;
    rhi::Color color;
};

class RecordingSink final : public paint::PaintSink {
public:
    void fill_rect(const rhi::Rect& rect, const rhi::Color& color) override {
        ops.push_back({rect, color});
    }
    void fill_rounded_rect(const rhi::Rect& rect, const rhi::Color& color, float) override {
        ops.push_back({rect, color});
    }
    std::vector<RecordedOp> ops;
};

std::optional<rhi::Color> painted_box(const std::string& css, const char* root_classes) {
    const style::CompiledStyleSheet sheet = style::compile_stylesheet(css);
    style::StyleNode root_node = view();
    root_node.set_class_text(root_classes);
    const style::ComputedStyle root_style = sheet.compute(root_node, nullptr);
    style::StyleNode box_node = view({"tchk-box"}, &root_node);
    const style::ComputedStyle box_style = sheet.compute(box_node, &root_style);

    Node root(1);
    root.set_bounds({0, 0, 100, 100});
    auto box_owner = std::make_unique<Node>(2);
    box_owner->set_bounds({0, 0, 22, 22});
    root.add_child(std::move(box_owner));

    StubStyles styles;
    styles.set(1, style::ComputedStyle{});
    styles.set(2, box_style);
    RecordingSink sink;
    paint::paint_scene(root, styles, sink);
    for (const RecordedOp& op : sink.ops) {
        if (same_color(op.color, rgba8(255, 0, 0)) ||
            same_color(op.color, rgba8(0x25, 0x63, 0xeb))) {
            return op.color;
        }
    }
    return std::nullopt;
}

void test_paint_capture() {
    const std::string css =
        std::string(kTokens) + read_file(std::string(TESSERA_LIBRARY_DIR) + "/checkbox.css");
    const std::optional<rhi::Color> fallback = painted_box(css, "tchk tchk-on");
    check(fallback.has_value() && same_color(*fallback, rgba8(0x25, 0x63, 0xeb)),
          "a checked box paints the theme accent by default");
    const std::optional<rhi::Color> accents = painted_box(css, "tchk tchk-on host-accent");
    check(accents.has_value() && same_color(*accents, rgba8(255, 0, 0)),
          "a host accent-color changes the painted box fill");
}

} // namespace

int main() {
    test_engine_signal();
    test_engine_signal_inheritance();
    test_library_parts();
    test_paint_capture();
    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "accent_color: ok\n";
    return 0;
}
