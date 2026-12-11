// SPDX-License-Identifier: MIT
//
// The working half of the default text context menu (issue #1327): `AppHost` owns the
// `DefaultContextMenu`, lends it the window clipboard, and answers surviving
// `EventType::ContextMenu` requests through `handle_context_menu_request`. Split out of
// host_overlay.cpp, which is at its size budget.

#include "host_impl.hpp"
#include "tessera/app/context_menu.hpp"
#include "tessera/app/host.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <cmath>
#include <memory>
#include <string>
#include <utility>

namespace tessera::app {
namespace {

using ui::text::ContextMenuItem;
using ui::text::EditCommand;

// The default menu's rows, in the library Menu's own classes (`tmenu-popup`, `tmenu-item`,
// from menu.css) so a theme styles one popup implementation. The labels are the engine's fixed
// English for V1 (see context_menu.hpp).
struct RowSpec {
    EditCommand command;
    const char* label;
    const char* shortcut;
};

constexpr std::array<RowSpec, ui::text::kContextMenuItemCount> kRows{{
    {EditCommand::Copy, "Copy", "Ctrl+C"},
    {EditCommand::Cut, "Cut", "Ctrl+X"},
    {EditCommand::Paste, "Paste", "Ctrl+V"},
    {EditCommand::SelectAll, "Select All", "Ctrl+A"},
    {EditCommand::Undo, "Undo", "Ctrl+Z"},
    {EditCommand::Redo, "Redo", "Ctrl+Y"},
}};

bool enabled_of(const ui::text::ContextMenuModel& model, EditCommand command) {
    const ContextMenuItem* item = model.find(command);
    return item != nullptr && item->enabled;
}

} // namespace

// The row binding's thunk: `context` is the row's `RowOwner`, which carries both the menu and
// the row node (the binding table stores one opaque pointer, so `open` allocates the pair).
void DefaultContextMenu::row_click_trampoline(void* context, const ui::Event& event) {
    (void)event;
    auto& owner = *static_cast<RowOwner*>(context);
    owner.menu->on_row_click(owner);
}

// One row activation: a disabled row never runs and never closes (the library Menu's rule); an
// enabled row runs its command through the target's runtime and closes.
void DefaultContextMenu::on_row_click(RowOwner& owner) {
    if (!enabled_of(model_, owner.command) || target_ == nullptr) {
        return;
    }
    (void)activate(owner.command);
}

void DefaultContextMenu::clear() noexcept {
    handle_ = {};
    target_ = nullptr;
    row_owners_.clear();
}

bool DefaultContextMenu::activate(ui::text::EditCommand command) {
    ui::Node* target = target_;
    hal::Clipboard* clipboard = clipboard_;
    close();
    if (target == nullptr) {
        return false;
    }
    return ui::text::activate_context_menu_command(*target, command, clipboard);
}

bool DefaultContextMenu::open(ui::Node& target, float x, float y, bool keyboard) {
    close();
    ui::text::ContextMenuModel model;
    if (!ui::text::build_context_menu(target, clipboard_, x, y, keyboard, model)) {
        return false;
    }
    model_ = model;
    target_ = &target;

    ui::OverlaySpec spec;
    spec.id = "context-menu";
    spec.layer = ui::OverlayLayer::Overlay;
    spec.focus = ui::OverlayFocus::Content;
    spec.dismiss_on_escape = true;
    spec.dismiss_on_outside = true;
    ui::OverlayPlacement placement;
    // The point anchor (issue #1327): the menu sits at the press point (or the node centre for a
    // keyboard request), flipped and shifted inside the viewport by the placement solver.
    placement.anchor = ui::OverlayAnchor::at(rendering::rhi::Rect{x, y, 0.0f, 0.0f});
    placement.side = ui::OverlaySide::Bottom;
    placement.align = ui::OverlayAlign::Start;
    placement.gap = 4.0f;
    spec.placement = placement;
    // The mount runs at the next flush, after `open` returns; it captures the model by value so
    // a re-entrant close cannot dangle, and the trampoline context is this menu (which outlives
    // its entry by construction: close() runs before the host dies).
    const ui::text::ContextMenuModel rows_model = model_;
    DefaultContextMenu* self = this;
    // One owner per row, allocated now (before the mount): the binding context must outlive the
    // entry, and `close()` frees them before the host unmounts the content nodes.
    row_owners_.clear();
    for (const RowSpec& row : kRows) {
        auto owner = std::make_unique<RowOwner>();
        owner->menu = self;
        owner->command = row.command;
        row_owners_.push_back(std::move(owner));
    }
    spec.mount = [self, rows_model](ui::Node& content) {
        auto popup_owned = std::make_unique<ui::Node>(ui::OverlayHost::kFirstNodeId + 0xC0000ULL +
                                                      self->next_row_serial_++);
        ui::Node& popup = *popup_owned;
        popup.set_element_kind("View");
        popup.set_role("menu");
        popup.set_class_name("tmenu-popup");
        popup.set_aria("aria-label", "Text");
        popup.set_focus_group(ui::Node::FocusGroup::Vertical);
        popup.set_typeahead(true);
        std::size_t row_index = 0;
        for (const RowSpec& row : kRows) {
            const ContextMenuItem* item = rows_model.find(row.command);
            const bool enabled = item != nullptr && item->enabled;
            auto row_owned = std::make_unique<ui::Node>(ui::OverlayHost::kFirstNodeId + 0xC1000ULL +
                                                        self->next_row_serial_++);
            ui::Node& item_node = *row_owned;
            item_node.set_element_kind("View");
            item_node.set_role("menuitem");
            item_node.set_class_name(enabled ? "tmenu-item tmenu-item-enabled"
                                             : "tmenu-item tmenu-item-disabled");
            item_node.set_aria("aria-label", row.label);
            item_node.set_aria("aria-disabled", enabled ? "false" : "true");
            item_node.set_focusable(enabled);
            item_node.set_tab_index(enabled ? 0 : -1);
            item_node.set_automation_id(static_cast<std::uint64_t>(row.command));
            if (row_index < self->row_owners_.size()) {
                RowOwner& owner = *self->row_owners_[row_index];
                owner.row = &item_node;
                item_node.bind_event(ui::EventType::Click,
                                     &DefaultContextMenu::row_click_trampoline, &owner);
            }
            ++row_index;
            ui::PaintData label;
            label.kind = ui::PaintKind::Text;
            label.text = row.label;
            item_node.set_paint_data(std::move(label));
            if (enabled && row.shortcut[0] != '\0') {
                auto shortcut_owned = std::make_unique<ui::Node>(
                    ui::OverlayHost::kFirstNodeId + 0xC2000ULL + self->next_row_serial_++);
                ui::Node& shortcut_node = *shortcut_owned;
                shortcut_node.set_element_kind("Text");
                shortcut_node.set_class_name("tmenu-item-shortcut");
                shortcut_node.set_aria("aria-hidden", "true");
                ui::PaintData shortcut;
                shortcut.kind = ui::PaintKind::Text;
                shortcut.text = row.shortcut;
                shortcut_node.set_paint_data(std::move(shortcut));
                item_node.add_child(std::move(shortcut_owned));
            }
            popup.add_child(std::move(row_owned));
        }
        content.add_child(std::move(popup_owned));
    };
    spec.on_dismiss = [this](ui::OverlayHandle handle, ui::OverlayDismissReason) {
        if (handle_.sequence == handle.sequence) {
            clear();
        }
    };
    handle_ = overlays_.open(std::move(spec));
    return static_cast<bool>(handle_);
}

void DefaultContextMenu::close() {
    if (handle_.sequence != 0) {
        (void)overlays_.close(handle_);
        clear();
    }
}

void AppHost::set_clipboard(hal::Clipboard* clipboard) {
    impl_->clipboard = clipboard;
    if (impl_->context_menu) {
        impl_->context_menu->set_clipboard(clipboard);
    }
}

hal::Clipboard* AppHost::clipboard() noexcept {
    return impl_->clipboard;
}

bool AppHost::handle_context_menu_request(const ui::InputDispatchResult& result) {
    Impl& state = *impl_;
    ui::Node* target = result.context_menu_target;
    if (!result.context_menu_requested || target == nullptr) {
        return false;
    }
    if (!state.context_menu) {
        state.context_menu = std::make_unique<DefaultContextMenu>(overlays(), state.clipboard);
    }
    // The result carries the request point in scene coordinates: the press point for a pointer
    // or long-press request, the target centre for a keyboard one (already in world bounds).
    // Anchoring there (not at a re-derived bound corner) is what puts the menu under the cursor
    // for a field nested in a scroller or under a transform.
    const bool opened = state.context_menu->open(
        *target, result.context_menu_x, result.context_menu_y, result.context_menu_keyboard);
    if (opened) {
        state.loop.mark_render_dirty();
    }
    return opened;
}

bool AppHost::context_menu_open() {
    return impl_->context_menu && impl_->context_menu->is_open();
}

void AppHost::close_context_menu() {
    if (impl_->context_menu) {
        impl_->context_menu->close();
    }
}

} // namespace tessera::app
