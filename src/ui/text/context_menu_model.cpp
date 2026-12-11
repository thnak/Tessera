// SPDX-License-Identifier: MIT

#include "tessera/ui/text/context_menu_model.hpp"

#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/text/text_input_runtime.hpp"

#include <cmath>

namespace tessera::ui::text {
namespace {

float finite_or_zero(float value) {
    return std::isfinite(value) ? value : 0.0f;
}

} // namespace

bool build_context_menu(const Node& node, hal::Clipboard* clipboard, float x, float y,
                        bool keyboard, ContextMenuModel& out) {
    out = ContextMenuModel{};
    out.x = finite_or_zero(x);
    out.y = finite_or_zero(y);
    out.keyboard = keyboard;
    // A `user-select: none` subtree gets no default menu (issue #1327 tests): the request still
    // dispatched, but there is no selection to act on, so nothing shows.
    if (!node.text_selection_allowed()) {
        return false;
    }
    void* runtime_ptr = node.text_runtime();
    if (runtime_ptr == nullptr) {
        return false;
    }
    const auto& runtime = *static_cast<const TextInputRuntime*>(runtime_ptr);
    const EditController& controller = runtime.controller();
    const EditBuffer& buffer = controller.buffer();
    const bool secure = controller.secure();
    const bool read_only = controller.read_only();
    const bool has_selection = buffer.has_selection() && !buffer.selected_text().empty();
    // Paste probes the clipboard once (a value read on the seam, never a wait): an empty or
    // unreadable clipboard leaves Paste disabled instead of offering a no-op.
    bool paste_ready = false;
    if (!read_only && clipboard != nullptr) {
        const auto text = clipboard->read_text();
        paste_ready = text.has_value() && !text->empty();
    }
    const bool fully_selected =
        !buffer.empty() && buffer.selection_start() == 0 && buffer.selection_end() == buffer.size();
    out.items = {{
        {EditCommand::Copy, "copy", has_selection && !secure},
        {EditCommand::Cut, "cut", has_selection && !secure && !read_only},
        {EditCommand::Paste, "paste", paste_ready},
        {EditCommand::SelectAll, "selectAll", !buffer.empty() && !fully_selected},
        {EditCommand::Undo, "undo", !read_only && controller.can_undo()},
        {EditCommand::Redo, "redo", !read_only && controller.can_redo()},
    }};
    return out.any_enabled();
}

bool activate_context_menu_command(Node& node, EditCommand command, hal::Clipboard* clipboard) {
    void* runtime_ptr = node.text_runtime();
    if (runtime_ptr == nullptr) {
        return false;
    }
    return static_cast<TextInputRuntime*>(runtime_ptr)->run_command(command, clipboard);
}

} // namespace tessera::ui::text
