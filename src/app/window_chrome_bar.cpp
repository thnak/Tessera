// SPDX-License-Identifier: MIT
//
// The framework `WindowChrome` title bar (docs/specs/window-chrome-v1.md section 8.1): a bar of
// `kChromeHeight` logical pixels with a mark slot, the title and the three window controls. It is
// plain scene nodes with inline geometry and glyphs drawn from boxes, so it needs no stylesheet, no
// icon font and no system font; the title uses whatever UI font the host already has and stays
// blank until `set_title_ready(true)` when that font is not ready (section 8.1, "Text and fonts").
//
// The OS owns the mouse on the controls (they are non-client regions, so the pointer never reaches
// the scene there); this file only draws them, mirrors the hot state the HAL reports, and exposes
// each control as a named button node for the accessibility bridge.

#include "tessera/app/window_chrome.hpp"
#include "tessera/foundation/value/typed_value.hpp"
#include "tessera/ui/scene/event_type.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace tessera::app {
namespace {

using hal::CaptionRegionKind;
using ui::Node;
using ui::NodeId;
using ui::style::ComputedValue;
using ui::style::PropertyId;

std::string hex(hal::ChromeColor color) {
    char buffer[8];
    std::snprintf(buffer, sizeof(buffer), "#%02x%02x%02x", color.r, color.g, color.b);
    return buffer;
}

std::string rgba(hal::ChromeColor color, const char* alpha) {
    char buffer[40];
    std::snprintf(buffer, sizeof(buffer), "rgba(%u, %u, %u, %s)", static_cast<unsigned>(color.r),
                  static_cast<unsigned>(color.g), static_cast<unsigned>(color.b), alpha);
    return buffer;
}

constexpr std::size_t control_index(CaptionRegionKind kind) noexcept {
    return kind == CaptionRegionKind::Minimize ? 0U
                                               : (kind == CaptionRegionKind::Maximize ? 1U : 2U);
}

constexpr CaptionRegionKind kControls[3] = {CaptionRegionKind::Minimize,
                                            CaptionRegionKind::Maximize, CaptionRegionKind::Close};

// A box of the glyph and the properties that carry its colour, so a hot state can recolour it.
struct GlyphPart {
    Node* node = nullptr;
    PropertyId first = PropertyId::Count;
    PropertyId second = PropertyId::Count;
};

} // namespace

struct WindowChrome::Impl {
    struct Command {
        Impl* impl = nullptr;
        CaptionRegionKind kind = CaptionRegionKind::Close;
    };

    explicit Impl(ui::Node& root_node, WindowChromeOptions opts)
        : root(root_node),
          options(std::move(opts)),
          title(options.title),
          title_ready(options.title_ready),
          fg(hex(options.record.foreground)),
          bg(hex(options.record.background)),
          fg_dim(rgba(options.record.foreground, "0.6")),
          hover(rgba(options.record.foreground, "0.1")) {}

    Node& child(Node& parent, NodeId id) {
        Node& node = parent.add_child(std::make_unique<Node>(kChromeNodeIdBase + id));
        node.set_element_kind("View");
        return node;
    }

    static void centered_row(Node& node) {
        node.set_inline_style(PropertyId::Display, std::string_view("flex"));
        node.set_inline_style(PropertyId::FlexDirection, std::string_view("row"));
        node.set_inline_style(PropertyId::AlignItems, std::string_view("center"));
    }

    // Every value goes through a typed setter (ADR-085 slices 7a/7b): scalars carry their value
    // directly; keywords, colours and the transform keyword are parsed once here into the
    // process-wide inline tables, and no value text is authored, borrowed or stored.
    static void box(Node& node, float w, float h) {
        node.set_inline_style(PropertyId::Width, ComputedValue::px(w));
        node.set_inline_style(PropertyId::Height, ComputedValue::px(h));
        node.set_inline_style(PropertyId::FlexShrink, ComputedValue::number(0.0f));
    }

    // Absolute box inside a glyph slot.
    Node& part(Node& slot, NodeId id, float left, float top, float w, float h) {
        Node& node = child(slot, id);
        node.set_inline_style(PropertyId::Position, std::string_view("absolute"));
        node.set_inline_style(PropertyId::Left, ComputedValue::px(left));
        node.set_inline_style(PropertyId::Top, ComputedValue::px(top));
        node.set_inline_style(PropertyId::Width, ComputedValue::px(w));
        node.set_inline_style(PropertyId::Height, ComputedValue::px(h));
        return node;
    }

    void outline(Node& node, std::size_t control, bool all_sides) {
        node.set_inline_style(PropertyId::BoxSizing, std::string_view("border-box"));
        if (all_sides) {
            for (const PropertyId width :
                 {PropertyId::BorderTopWidth, PropertyId::BorderRightWidth,
                  PropertyId::BorderBottomWidth, PropertyId::BorderLeftWidth}) {
                node.set_inline_style(width, ComputedValue::px(1.0f));
            }
            for (const PropertyId style :
                 {PropertyId::BorderTopStyle, PropertyId::BorderRightStyle,
                  PropertyId::BorderBottomStyle, PropertyId::BorderLeftStyle}) {
                node.set_inline_style(style, std::string_view("solid"));
            }
            for (const PropertyId color :
                 {PropertyId::BorderTopColor, PropertyId::BorderRightColor,
                  PropertyId::BorderBottomColor, PropertyId::BorderLeftColor}) {
                node.set_inline_style(color, std::string_view(fg));
                parts[control].push_back({&node, color, PropertyId::Count});
            }
            return;
        }
        // The back sheet of the restore glyph: only the two edges the front sheet does not cover.
        node.set_inline_style(PropertyId::BorderTopWidth, ComputedValue::px(1.0f));
        node.set_inline_style(PropertyId::BorderTopStyle, std::string_view("solid"));
        node.set_inline_style(PropertyId::BorderTopColor, std::string_view(fg));
        node.set_inline_style(PropertyId::BorderRightWidth, ComputedValue::px(1.0f));
        node.set_inline_style(PropertyId::BorderRightStyle, std::string_view("solid"));
        node.set_inline_style(PropertyId::BorderRightColor, std::string_view(fg));
        parts[control].push_back({&node, PropertyId::BorderTopColor, PropertyId::BorderRightColor});
    }

    void line(Node& node, std::size_t control) {
        node.set_inline_style(PropertyId::BackgroundColor, std::string_view(fg));
        parts[control].push_back({&node, PropertyId::BackgroundColor, PropertyId::Count});
    }

    Node& glyph_slot(Node& button, NodeId id) {
        Node& slot = child(button, id);
        slot.set_inline_style(PropertyId::Position, std::string_view("relative"));
        slot.set_inline_style(PropertyId::Width, ComputedValue::px(10.0f));
        slot.set_inline_style(PropertyId::Height, ComputedValue::px(10.0f));
        slot.set_inline_style(PropertyId::FlexShrink, ComputedValue::number(0.0f));
        return slot;
    }

    Node& make_button(Node& controls, NodeId id, CaptionRegionKind kind, const char* label) {
        const std::size_t index = control_index(kind);
        Node& button = child(controls, id);
        centered_row(button);
        button.set_inline_style(PropertyId::JustifyContent, std::string_view("center"));
        box(button, 46.0f, 32.0f);
        button.set_inline_style(PropertyId::BackgroundColor, std::string_view("transparent"));
        button.set_role("button");
        button.set_aria("aria-label", label);
        button.set_focusable(true);
        // Not in the app's Tab order: window controls are reached through the platform (Alt+Space,
        // the accessibility tree), so an app's focus order never starts on a caption button.
        button.set_tab_index(-1);
        commands[index] = Command{this, kind};
        button.bind_event(
            ui::EventType::Click,
            [](void* context, const ui::Event&) {
                const auto* command = static_cast<const Command*>(context);
                if (command->impl->options.on_command != nullptr) {
                    command->impl->options.on_command(command->impl->options.command_context,
                                                      command->kind);
                }
            },
            &commands[index]);
        buttons[index] = &button;
        return button;
    }

    void build() {
        auto owned = std::make_unique<Node>(kChromeNodeIdBase + 1);
        owned->set_element_kind("View");
        bar = owned.get();
        // No role: a presentation role would drop the whole subtree from the accessibility tree.
        centered_row(*bar);
        bar->set_inline_style(PropertyId::FlexShrink, ComputedValue::number(0.0f));
        bar->set_inline_style(PropertyId::Height, ComputedValue::px(32.0f));
        bar->set_inline_style(PropertyId::BackgroundColor, std::string_view(bg));
        root.insert_child(0, std::move(owned));

        Node& mark = child(*bar, 2);
        box(mark, 32.0f, 32.0f);
        mark.set_role("presentation");

        title_node = &child(*bar, 3);
        title_node->set_element_kind("Text");
        title_node->set_inline_style(PropertyId::FlexGrow, ComputedValue::number(1.0f));
        title_node->set_inline_style(PropertyId::FlexShrink, ComputedValue::number(1.0f));
        title_node->set_inline_style(PropertyId::FontSize, ComputedValue::px(12.0f));
        title_node->set_inline_style(PropertyId::Color, std::string_view(fg));
        title_node->set_role("presentation");

        Node& controls = child(*bar, 4);
        centered_row(controls);
        controls.set_inline_style(PropertyId::FlexShrink, ComputedValue::number(0.0f));
        controls.set_role("group");
        controls.set_aria("aria-label", "Window controls");

        Node& minimize = make_button(controls, 5, CaptionRegionKind::Minimize, "Minimise");
        line(part(glyph_slot(minimize, 6), 7, 0.0f, 5.0f, 10.0f, 1.0f), 0);

        Node& maximize = make_button(controls, 8, CaptionRegionKind::Maximize, "Maximise");
        max_glyph = &glyph_slot(maximize, 9);
        outline(part(*max_glyph, 10, 0.0f, 0.0f, 10.0f, 10.0f), 1, true);
        restore_glyph = &glyph_slot(maximize, 11);
        restore_glyph->set_inline_style(PropertyId::Display, std::string_view("none"));
        outline(part(*restore_glyph, 12, 2.0f, 0.0f, 8.0f, 8.0f), 1, false);
        outline(part(*restore_glyph, 13, 0.0f, 2.0f, 8.0f, 8.0f), 1, true);

        Node& close = make_button(controls, 14, CaptionRegionKind::Close, "Close");
        Node& cross = glyph_slot(close, 15);
        for (const auto& [id, angle] : {std::pair<NodeId, const char*>{16, "rotate(45deg)"},
                                        std::pair<NodeId, const char*>{17, "rotate(-45deg)"}}) {
            Node& stroke = part(cross, id, -2.0f, 5.0f, 14.0f, 1.0f);
            stroke.set_inline_style(PropertyId::Transform, std::string_view(angle));
            line(stroke, 2);
        }
        refresh_title();
    }

    void refresh_title() {
        ui::PaintData data;
        data.kind = ui::PaintKind::Text;
        data.text = title_ready ? title : std::string();
        title_node->set_paint_data(std::move(data));
    }

    void recolor(std::size_t control, std::string_view color) {
        for (const GlyphPart& glyph : parts[control]) {
            glyph.node->set_inline_style(glyph.first, color);
            if (glyph.second != PropertyId::Count) {
                glyph.node->set_inline_style(glyph.second, color);
            }
        }
    }

    Node& root;
    WindowChromeOptions options;
    std::string title;
    bool title_ready = true;
    std::string fg;
    std::string bg;
    std::string fg_dim;
    std::string hover;
    std::string close_hot = "#e81123";
    std::string white = "#ffffff";
    Node* bar = nullptr;
    Node* title_node = nullptr;
    Node* max_glyph = nullptr;
    Node* restore_glyph = nullptr;
    std::array<Node*, 3> buttons{};
    std::array<Command, 3> commands{};
    std::array<std::vector<GlyphPart>, 3> parts;
    ChromeVisualState state{};
    bool applied = false;
};

WindowChrome::WindowChrome(std::unique_ptr<Impl> impl)
    : impl_(std::move(impl)) {}

WindowChrome::~WindowChrome() {
    if (impl_ && impl_->bar != nullptr) {
        // The root outlives the host (a capture reuses one scene), and the bar's bindings point at
        // this object, so the bar leaves with it.
        (void)impl_->root.remove_child(*impl_->bar);
    }
}

std::unique_ptr<WindowChrome> WindowChrome::mount(ui::Node& root, WindowChromeOptions options) {
    auto impl = std::make_unique<Impl>(root, std::move(options));
    impl->build();
    auto chrome = std::unique_ptr<WindowChrome>(new WindowChrome(std::move(impl)));
    chrome->apply(ChromeVisualState{});
    return chrome;
}

void WindowChrome::apply(const ChromeVisualState& next) {
    Impl& self = *impl_;
    if (self.applied && next == self.state) {
        return;
    }
    const ChromeVisualState before = self.state;
    const bool first = !self.applied;
    self.state = next;
    self.applied = true;
    if (first || next.focused != before.focused) {
        const std::string_view color =
            next.focused ? std::string_view(self.fg) : std::string_view(self.fg_dim);
        self.title_node->set_inline_style(PropertyId::Color, color);
    }
    if (first || next.maximized != before.maximized) {
        self.max_glyph->set_inline_style(PropertyId::Display,
                                         std::string_view(next.maximized ? "none" : "block"));
        self.restore_glyph->set_inline_style(PropertyId::Display,
                                             std::string_view(next.maximized ? "block" : "none"));
        self.buttons[1]->set_aria("aria-label", next.maximized ? "Restore" : "Maximise");
    }
    if (first || next.hot != before.hot) {
        for (std::size_t i = 0; i < 3; ++i) {
            const bool hot = next.hot == static_cast<std::uint8_t>(kControls[i]) + 1U;
            const bool close = kControls[i] == CaptionRegionKind::Close;
            const std::string_view background =
                !hot ? std::string_view("transparent")
                     : (close ? std::string_view(self.close_hot) : std::string_view(self.hover));
            self.buttons[i]->set_inline_style(PropertyId::BackgroundColor, background);
            self.recolor(i,
                         hot && close ? std::string_view(self.white) : std::string_view(self.fg));
        }
    }
}

void WindowChrome::set_title(std::string_view title) {
    impl_->title = std::string(title);
    impl_->refresh_title();
}

void WindowChrome::set_title_ready(bool ready) {
    if (impl_->title_ready == ready) {
        return;
    }
    impl_->title_ready = ready;
    impl_->refresh_title();
}

const ChromeVisualState& WindowChrome::state() const noexcept {
    return impl_->state;
}

std::string_view WindowChrome::title_shown() const noexcept {
    return impl_->title_ready ? std::string_view(impl_->title) : std::string_view();
}

ui::Node* WindowChrome::control(CaptionRegionKind kind) const noexcept {
    if (kind != CaptionRegionKind::Minimize && kind != CaptionRegionKind::Maximize &&
        kind != CaptionRegionKind::Close) {
        return nullptr;
    }
    return impl_->buttons[control_index(kind)];
}

ui::Node& WindowChrome::bar() const noexcept {
    return *impl_->bar;
}

} // namespace tessera::app
