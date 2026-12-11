// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/hal/clipboard.hpp"
#include "tessera/ui/scene/node_fwd.hpp"
#include "tessera/ui/text/edit_controller.hpp"
#include "tessera/ui/text/edit_keymap.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace tessera::ui::text {

// The default text context menu's model (issue #1327, interaction-defaults-v1 section 5):
// a pure decision over the target field's state plus the window point it anchors at. It owns no
// nodes and touches no clipboard; the host that opens the menu reads the enabled flags here and
// runs the chosen command through `activate`, which is the same `EditController::run` the key
// chords use, so read-only gating, the secure-copy rule and the one-undo-step clipboard rule
// cannot diverge between the menu and Ctrl+C.
//
// Enabled state follows the selection, the clipboard and the field:
//   Copy      - a non-empty selection (never in a secure field)
//   Cut       - Copy's rule, plus editable (not read-only)
//   Paste     - editable, and the clipboard reads non-empty text (a probe read; see below)
//   SelectAll - the buffer is non-empty and not already fully selected
//   Undo/Redo - editable, and the history is non-empty in that direction
// A read-only field therefore offers Copy and Select All only. The probe read for Paste is the
// one clipboard touch here: `hal::Clipboard::read_text` is a value-returning seam (never a
// wait), and the menu is shown once per request, not per frame.
struct ContextMenuItem {
    EditCommand command = EditCommand::None;
    // Stable TSX/CSS token ("copy", "cut", "paste", "selectAll", "undo", "redo"): the library
    // renders its rows from these, so the engine never owns the English labels.
    std::string_view id;
    bool enabled = false;
};

inline constexpr std::size_t kContextMenuItemCount = 6;

struct ContextMenuModel {
    // Window logical px the menu anchors at (the press point, or the node's centre for a
    // keyboard request). Sanitized to finite values by the factory.
    float x = 0.0f;
    float y = 0.0f;
    bool keyboard = false;
    std::array<ContextMenuItem, kContextMenuItemCount> items{};

    [[nodiscard]] const ContextMenuItem* find(EditCommand command) const {
        for (const ContextMenuItem& item : items) {
            if (item.command == command) {
                return &item;
            }
        }
        return nullptr;
    }
    [[nodiscard]] bool any_enabled() const {
        for (const ContextMenuItem& item : items) {
            if (item.enabled) {
                return true;
            }
        }
        return false;
    }
};

// Builds the model for `node` (a TextInput/TextArea with a TextInputRuntime attached, or any
// node whose runtime the host resolved): the field state decides the flags, `clipboard` may be
// null (Paste then stays disabled). Returns false when no menu should show at all: the target is
// null, carries no text runtime, is a `user-select: none` subtree, or every item is disabled.
[[nodiscard]] bool build_context_menu(const Node& node, hal::Clipboard* clipboard, float x, float y,
                                      bool keyboard, ContextMenuModel& out);

// Runs one menu command against `node`'s controller through `EditController::run` (issue #1327).
// Returns what `run` returns: true when the command changed something. The TextChange emission
// and decoration republish ride the controller's committed-edit count, exactly as a key chord's
// paste does, because the caller goes through the node's runtime rather than the bare controller:
// this free function forwards to `TextInputRuntime::run_command` when the node has one.
bool activate_context_menu_command(Node& node, EditCommand command, hal::Clipboard* clipboard);

} // namespace tessera::ui::text
