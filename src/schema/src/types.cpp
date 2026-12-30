// SPDX-License-Identifier: MIT

// Event payload records (docs/specs/jsx-intrinsics-v1/common-and-events.md section 2) and DOM
// element names (html-aliases.md section 4).

#include "tables.hpp"

#include <array>
#include <cstddef>
#include <span>
#include <string_view>

namespace tessera::schema::internal {
namespace {

constexpr TypeField kPointerFields[] = {
    {"x", "float"},      {"y", "float"},       {"width", "float"},
    {"height", "float"}, {"pointerId", "int"}, {"pointerType", "\"mouse\" | \"touch\" | \"pen\""},
    {"button", "int"},   {"shift", "bool"},    {"ctrl", "bool"},
    {"alt", "bool"},     {"meta", "bool"},     {"rtl", "bool"},
};

constexpr TypeField kClickFields[] = {
    {"x", "float"},
    {"y", "float"},
    {"width", "float"},
    {"height", "float"},
    {"pointerId", "int"},
    {"pointerType", "\"mouse\" | \"touch\" | \"pen\" | \"keyboard\" | \"assistive\""},
    {"button", "int"},
    {"shift", "bool"},
    {"ctrl", "bool"},
    {"alt", "bool"},
    {"meta", "bool"},
};

constexpr TypeField kKeyFields[] = {
    {"key", "string"}, {"code", "string"},        {"repeat", "bool"},
    {"shift", "bool"}, {"ctrl", "bool"},          {"alt", "bool"},
    {"meta", "bool"},  {"target", "EventTarget"}, {"currentTarget", "EventTarget"},
    {"rtl", "bool"},
};

constexpr TypeField kTextChangeFields[] = {
    {"value", "string"},
    {"target", "TextTarget"},
};

constexpr TypeField kTextSelectionFields[] = {
    {"anchor", "int"},
    {"focus", "int"},
};

constexpr TypeField kCompositionFields[] = {
    {"text", "string"},
    {"start", "int"},
    {"end", "int"},
};

constexpr TypeField kScrollFields[] = {
    {"offsetX", "float"},        {"offsetY", "float"},      {"viewportWidth", "float"},
    {"viewportHeight", "float"}, {"contentWidth", "float"}, {"contentHeight", "float"},
};

constexpr TypeField kWheelFields[] = {
    {"deltaX", "float"}, {"deltaY", "float"}, {"shift", "bool"},
    {"ctrl", "bool"},    {"alt", "bool"},     {"meta", "bool"},
};

// The long-press record (issue #1328): the press position in the bound node's box space, the
// held duration in seconds when the press fired, and the held modifier keys. Fires once.
constexpr TypeField kLongPressFields[] = {
    {"x", "float"},      {"y", "float"},        {"width", "float"},
    {"height", "float"}, {"pointerId", "int"},  {"pointerType", "\"mouse\" | \"touch\" | \"pen\""},
    {"button", "int"},   {"duration", "float"}, {"isPrimary", "bool"},
    {"shift", "bool"},   {"ctrl", "bool"},      {"alt", "bool"},
    {"meta", "bool"},
};

// The gesture payload (issue #1861, scroll-and-gestures-v1 section 5.3): position in the bound
// node's box space, velocity in logical px/s, pinch scale and rotation, and the device kind.
constexpr TypeField kGestureFields[] = {
    {"phase", "\"began\" | \"changed\" | \"ended\" | \"canceled\""},
    {"x", "float"},
    {"y", "float"},
    {"velocityX", "float"},
    {"velocityY", "float"},
    {"scale", "float"},
    {"rotation", "float"},
    {"pointerKind", "\"mouse\" | \"touch\" | \"pen\""},
};

// The context-menu request (issue #1327): the position in node-local px (the node centre for a
// keyboard request) and whether the keyboard asked. `sceneX`/`sceneY` are the same point in
// scene (window logical px) coordinates, the space `<Overlay anchorPoint>` is placed in; they
// ride along because a generated handler only ever sees the node-local copy of `x`/`y`.
constexpr TypeField kContextMenuFields[] = {
    {"x", "float"},      {"y", "float"},      {"width", "float"},   {"height", "float"},
    {"sceneX", "float"}, {"sceneY", "float"}, {"keyboard", "bool"},
};

constexpr TypeField kSizeChangeFields[] = {
    {"width", "float"},
    {"height", "float"},
    {"contentWidth", "float"},
    {"contentHeight", "float"},
};

// The winning candidate of an image draw (#1358, ADR-098), an index into the draw's candidate
// list (0 for a single-source image).
constexpr TypeField kImageLoadFields[] = {
    {"index", "int"},
};

constexpr TypeField kAnimationFields[] = {
    {"animationName", "string"},
    {"elapsedTime", "float"},
};

constexpr TypeField kTransitionFields[] = {
    {"propertyName", "string"},
    {"elapsedTime", "float"},
};

constexpr TypeField kErrorFields[] = {
    {"code", "string"},
    {"message", "string"},
};

// One record for every `Video`/`AudioPlayer` event (media-components-v1.md section 4): the event's
// table row names the fields it fills, the others keep their defaults.
constexpr TypeField kMediaFields[] = {
    {"position", "double"},      {"duration", "double"},    {"buffered", "double"},
    {"seekableStart", "double"}, {"seekableEnd", "double"}, {"liveLatency", "double"},
    {"rate", "double"},          {"volume", "double"},      {"width", "int"},
    {"height", "int"},           {"isLive", "bool"},        {"playing", "bool"},
    {"buffering", "bool"},       {"stalled", "bool"},       {"muted", "bool"},
    {"quality", "string"},       {"variant", "string"},     {"audioTrack", "string"},
    {"code", "string"},          {"message", "string"},
};

constexpr TypeField kTextTargetFields[] = {
    {"value", "string"},
};

template<std::size_t N> constexpr std::span<const TypeField> fields(const TypeField (&list)[N]) {
    return std::span<const TypeField>(list, N);
}

constexpr std::array<TypeRecord, 21> kTypeRecords{{
    {"PointerEvent", fields(kPointerFields), "",
     "Node-local logical pixels; width/height are the bound node's border box (issue #1729), "
     "so e.x / e.width is a 0..1 fraction; button 0 left, 1 middle, 2 right; rtl is true when the "
     "bound node's computed direction is right-to-left."},
    {"ClickEvent", fields(kClickFields), "",
     "Fields of PointerEvent; keyboard/assistive clicks use the node center and button 0."},
    {"KeyEvent", fields(kKeyFields), "",
     "W3C key value in `key`, physical code in `code`. `target === currentTarget` is true when the "
     "handler's node itself holds focus. `rtl` is true when that node's computed direction is "
     "right-to-left."},
    {"EventTarget",
     {},
     "",
     "An event's node; opaque, only `e.target` and `e.currentTarget` can be compared."},
    {"FocusEvent", {}, "", "No fields."},
    {"TextChangeEvent", fields(kTextChangeFields), "value",
     "`value` and `target.value` are equal; `value` is the Tessera form."},
    {"TextSubmitEvent", fields(kTextChangeFields), "value",
     "TextInput Enter; TextArea trigger [Q5]."},
    {"TextTarget", fields(kTextTargetFields), "",
     "The React-style `target.value` of a text event."},
    {"TextSelection", fields(kTextSelectionFields), "",
     "Grapheme offsets; caret affinity is not exposed."},
    {"CompositionEvent", fields(kCompositionFields), "", "IME composition updates."},
    {"ScrollEvent", fields(kScrollFields), "", "All sizes in dp."},
    {"ContextMenuEvent", fields(kContextMenuFields), "",
     "Node-local px; `keyboard` is true for Shift+F10 / Menu key (issue #1327)."},
    {"WheelEvent", fields(kWheelFields), "",
     "Platform wheel units (one notch is one unit on every platform), web sign; the mods are the "
     "held modifier keys."},
    {"LongPressEvent", fields(kLongPressFields), "",
     "Fires once when a press has been held for the long-press threshold; `duration` is the held "
     "time in seconds. A long-press-only action needs a keyboard or menu alternative."},
    {"GestureEvent", fields(kGestureFields), "",
     "Gesture props onTap/onDoubleTap/onDrag/onSwipe/onPinch/onRotate (issue #1861): node-local "
     "position, velocity px/s, pinch scale, rotation in radians, device kind and phase."},
    {"SizeChangeEvent", fields(kSizeChangeFields), "",
     "Border-box and content-box size in logical px; delivered by layout observation."},
    {"ImageLoadEvent", fields(kImageLoadFields), "",
     "Index into the draw's candidate list of the source that loaded; delivered by the paint sink "
     "(#1358)."},
    {"AnimationEvent", fields(kAnimationFields), "",
     "Seconds in elapsedTime; delivered from the animation runtime at a tick boundary."},
    {"TransitionEvent", fields(kTransitionFields), "",
     "Seconds in elapsedTime; delivered from the animation runtime at a tick boundary."},
    {"ErrorInfo", fields(kErrorFields), "", "The safe subset of the runtime Error record."},
    {"MediaEvent", fields(kMediaFields), "",
     "Every Video/AudioPlayer event; times in seconds, duration is infinite for a live source "
     "(media-components-v1.md section 4)."},
}};

constexpr std::array<DomType, 14> kDomTypes{{
    {"HTMLDivElement", "View"},
    {"HTMLElement", "View"},
    {"HTMLUListElement", "View"},
    {"HTMLOListElement", "View"},
    {"HTMLLIElement", "View"},
    {"HTMLButtonElement", "Button"},
    {"HTMLSpanElement", "Text"},
    {"HTMLParagraphElement", "Text"},
    {"HTMLHeadingElement", "Text"},
    {"HTMLLabelElement", "Text"},
    {"HTMLAnchorElement", "Text"},
    {"HTMLInputElement", "TextInput"},
    {"HTMLImageElement", "Image"},
    {"HTMLTextAreaElement", "TextArea"},
}};

template<typename Row> constexpr bool names_are_unique(const std::array<Row, 0>&) {
    return true;
}

template<typename Row, std::size_t N>
constexpr bool names_are_unique(const std::array<Row, N>& rows) {
    for (std::size_t i = 0; i < rows.size(); ++i) {
        if (rows[i].name.empty()) {
            return false;
        }
        for (std::size_t j = i + 1; j < rows.size(); ++j) {
            if (rows[i].name == rows[j].name) {
                return false;
            }
        }
    }
    return true;
}

static_assert(names_are_unique(kTypeRecords), "payload record names are unique");
static_assert(names_are_unique(kDomTypes), "DOM type names are unique");

} // namespace

std::span<const TypeRecord> type_record_table() {
    return kTypeRecords;
}

std::span<const DomType> dom_type_table() {
    return kDomTypes;
}

} // namespace tessera::schema::internal
