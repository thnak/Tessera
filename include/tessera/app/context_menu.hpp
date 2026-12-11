// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/overlay/overlay.hpp"
#include "tessera/ui/text/context_menu_model.hpp"

#include <cstdint>
#include <memory>
#include <vector>

namespace tessera::hal {
class Clipboard;
}

namespace tessera::ui {
class Node;
}

namespace tessera::app {

// Owns the default text context menu of one AppHost (issue #1327): the single overlay entry a
// surviving `EventType::ContextMenu` request opens, its rows, and their activation. The rows
// reuse the library Menu's parts (`tmenu-popup`, `tmenu-item`, ... from menu.css), so the
// default menu is themed exactly like an app menu; the labels are the engine's fixed English
// (the library `ContextMenu` component is the app-menu path, and i18n of the default menu is a
// later slice).
//
// Lifetime: the target node and the clipboard are borrowed and must outlive the menu while it is
// open. `close()` (activation, Escape, outside press, blur — the overlay host's own dismissal
// paths) forgets both. One menu at a time: a new request replaces the open one.
class DefaultContextMenu {
public:
    DefaultContextMenu(ui::OverlayHost& overlays, hal::Clipboard* clipboard) noexcept
        : overlays_(overlays),
          clipboard_(clipboard) {}

    DefaultContextMenu(const DefaultContextMenu&) = delete;
    DefaultContextMenu& operator=(const DefaultContextMenu&) = delete;

    // Builds the model for `target` at window point (x, y); when no item is enabled (or the
    // target carries no text runtime / is a `user-select: none` subtree) nothing opens and this
    // returns false. Otherwise opens the overlay entry and returns true. `keyboard` records the
    // Shift+F10 / Menu-key path (the router already positioned the point at the node centre).
    bool open(ui::Node& target, float x, float y, bool keyboard);
    // Closes the open entry, if any. Safe to call when closed.
    void close();
    [[nodiscard]] bool is_open() const noexcept {
        return handle_.sequence != 0 && overlays_.is_open(handle_);
    }
    // The model of the open menu (meaningful only while is_open()).
    [[nodiscard]] const ui::text::ContextMenuModel& model() const noexcept {
        return model_;
    }
    // Test seam: runs `command` exactly as a row activation would (through the target node's
    // runtime) and closes. Returns what the activation returns.
    bool activate(ui::text::EditCommand command);
    // Re-points the menu at a new clipboard (AppHost::set_clipboard after the menu exists).
    void set_clipboard(hal::Clipboard* clipboard) noexcept {
        clipboard_ = clipboard;
    }
    // The owning host this menu was opened on (tests assert the entry lands there).
    [[nodiscard]] ui::OverlayHost& overlays() noexcept {
        return overlays_;
    }

private:
    // Row activation: the binding context is a `RowOwner` (menu + row + command) allocated by
    // `open` and owned by the menu for exactly the entry's life; the trampoline forwards here.
    struct RowOwner {
        DefaultContextMenu* menu = nullptr;
        ui::Node* row = nullptr;
        ui::text::EditCommand command = ui::text::EditCommand::None;
    };
    void on_row_click(RowOwner& owner);
    static void row_click_trampoline(void* context, const ui::Event& event);
    void clear() noexcept;

    ui::OverlayHost& overlays_;
    hal::Clipboard* clipboard_ = nullptr;
    ui::OverlayHandle handle_{};
    ui::text::ContextMenuModel model_{};
    ui::Node* target_ = nullptr;
    std::uint64_t next_row_serial_ = 1;
    // One owner per row of the open entry, freed by `close()` before the nodes die.
    std::vector<std::unique_ptr<RowOwner>> row_owners_;
};

} // namespace tessera::app
