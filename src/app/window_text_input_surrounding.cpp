// SPDX-License-Identifier: MIT

#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/selector/pseudo_state.hpp"
#include "tessera/ui/text/text_input_runtime.hpp"
#include "window_text_input_surrounding.hpp"

#include <algorithm>
#include <cstdint>

namespace tessera::app::detail {
namespace {

ui::text::TextInputRuntime* focused_runtime(const ui::Node* focused) {
    if (focused == nullptr || focused->text_runtime() == nullptr ||
        !ui::style::has_state(focused->pseudo_state(), ui::style::PseudoState::Focus)) {
        return nullptr;
    }
    return static_cast<ui::text::TextInputRuntime*>(focused->text_runtime());
}

std::uint32_t to_u32(std::size_t value) {
    return static_cast<std::uint32_t>(std::min<std::size_t>(value, 0xFFFFFFFFU));
}

} // namespace

bool sync_text_input_surrounding(hal::Window& window, const ui::Node* focused,
                                 TextInputSurroundingState& state) {
    const ui::text::TextInputRuntime* runtime = focused_runtime(focused);
    if (runtime == nullptr) {
        const bool was_active = state.node != nullptr;
        state = {};
        if (was_active) {
            window.set_text_input_active(false);
        }
        return false;
    }
    const ui::text::EditBuffer& buffer = runtime->controller().buffer();
    const hal::TextInputPurpose purpose = runtime->purpose();
    bool sent = false;
    if (state.node != focused) {
        state = {};
        state.node = focused;
        window.set_text_input_active(true);
        sent = true;
    }
    if (!state.sent_purpose || *state.sent_purpose != purpose) {
        window.set_text_input_purpose(purpose);
        state.sent_purpose = purpose;
        sent = true;
    }
    const bool secret = purpose == hal::TextInputPurpose::Password;
    const std::string_view text = secret ? std::string_view{} : buffer.text();
    const std::uint32_t cursor = secret ? 0 : to_u32(buffer.caret());
    const std::uint32_t anchor = secret ? 0 : to_u32(buffer.anchor());
    if (state.sent && state.sent->cursor == cursor && state.sent->anchor == anchor &&
        state.sent->text == text) {
        return sent;
    }
    if (!state.sent) {
        state.sent.emplace();
    }
    state.sent->text.assign(text);
    state.sent->cursor = cursor;
    state.sent->anchor = anchor;
    window.set_text_input_surrounding(*state.sent);
    return true;
}

bool apply_delete_surrounding(ui::Node* focused, const ui::InputEvent& event) {
    ui::text::TextInputRuntime* runtime = focused_runtime(focused);
    return runtime != nullptr &&
           runtime->delete_surrounding(event.selection_start, event.selection_end);
}

} // namespace tessera::app::detail
