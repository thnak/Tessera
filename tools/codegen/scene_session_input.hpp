// SPDX-License-Identifier: MIT

#pragma once

// The preview session's normalized input types (split out of `scene_session.hpp` at the size
// limit): one scripted input event as the browser page produces it, its conversion to the
// engine's normalized event, and what a scripted click did.

#include "tessera/ui/scene/input_dispatch.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace tessera::compiler::codegen::cli {

// One normalized input event, as the browser page produces it: the subset of `ui::InputEvent` a
// pointer or key gesture needs, flat because it crosses a C ABI (`wasm_scene_entry.cpp`).
struct PreviewInput {
    enum class Kind : std::uint8_t {
        PointerMove,
        PointerDown,
        PointerUp,
        PointerCancel,
        KeyDown,
        KeyUp,
        // Text for the focused field (issue #601): a commit, and the IME preedit lifecycle.
        Text,
        CompositionStart,
        CompositionUpdate,
        CompositionEnd,
    };
    Kind kind = Kind::PointerDown;
    float x = 0.0f;
    float y = 0.0f;
    // Bitmask of `ui::Modifier` (Shift 1, Control 2, Alt 4, Meta 8, CapsLock 16, NumLock 32).
    std::uint32_t modifiers = 0;
    std::uint32_t key = 0; // a `ui::KeyCode`; 0 when not a key event
    bool repeat = false;   // auto-repeat of a held key (Enter does not activate on a repeat)
    std::uint32_t pointer_id = 0;
    std::string text; // UTF-8 payload of a Text/Composition kind, at most `ui::kMaxEditTextBytes`
};

// The engine's normalized event for `input`. `timestamp_s` comes from the session's fixed step
// counter (never a wall clock), so two runs of one script produce identical events.
[[nodiscard]] ui::InputEvent to_input_event(const PreviewInput& input, double timestamp_s);

// What a scripted click did. A miss (no node with that automation id) and a handler this session
// cannot run are separate results, because they are different failures for a page author.
struct PreviewClickResult {
    bool found = false;      // a visible node carries that automation id
    bool dispatched = false; // the press reached a scene target
    std::uint64_t target_id = 0;
    std::vector<std::string> ran;   // handler ids whose IR body executed, in dispatch order
    std::vector<std::string> unrun; // handler ids the dispatch reached but could not execute
};

} // namespace tessera::compiler::codegen::cli
