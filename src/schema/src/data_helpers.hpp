// SPDX-License-Identifier: MIT

// Shared helpers of the intrinsic element data headers.

#pragma once

#include "tessera/schema/intrinsics.hpp"

#include <array>
#include <cstddef>
#include <iterator>
#include <span>
#include <string_view>

namespace tessera::schema::internal::data {

template<typename Row, std::size_t N> constexpr std::span<const Row> rows(const Row (&list)[N]) {
    return std::span<const Row>(list, N);
}

template<std::size_t N>
constexpr std::span<const std::string_view> tags(const std::string_view (&list)[N]) {
    return std::span<const std::string_view>(list, N);
}

// The eight animation and transition events every element with a scene node accepts
// (common-and-events.md section 5). They bubble, unlike `onSizeChange`.
inline constexpr EventRow kAnimationEventRows[] = {
    {"onAnimationStart", "AnimationEvent",
     "bubbles; from the animation runtime at a tick boundary"},
    {"onAnimationIteration", "AnimationEvent", "bubbles; not fired for the last iteration"},
    {"onAnimationEnd", "AnimationEvent", "bubbles; also fired for a reduced-motion clamp"},
    {"onAnimationCancel", "AnimationEvent", "bubbles; style removal or supersession"},
    {"onTransitionRun", "TransitionEvent", "bubbles; when the transition is created"},
    {"onTransitionStart", "TransitionEvent", "bubbles; when its delay has elapsed"},
    {"onTransitionEnd", "TransitionEvent", "bubbles; also fired for a reduced-motion clamp"},
    {"onTransitionCancel", "TransitionEvent", "bubbles; supersession or reversal"},
};

// Two PropRow tables concatenated in order, as one static table (a tag-specific row appended to a
// shared carrier's table, e.g. `Text` = `View` rows + `baselineOffset`).
template<std::size_t N, std::size_t M>
constexpr auto concat_props(const PropRow (&first)[N], const PropRow (&second)[M]) {
    std::array<PropRow, N + M> out{};
    for (std::size_t i = 0; i < N; ++i) {
        out[i] = first[i];
    }
    for (std::size_t i = 0; i < M; ++i) {
        out[N + i] = second[i];
    }
    return out;
}

// Gesture props and their capture forms (issue #1861, scroll-and-gestures-v1 section 5.3 and
// common-and-events.md section 2/4): every element with the pointer event set accepts them. The
// `on...Capture` forms register the same payload in the dispatch capture phase.
inline constexpr EventRow kGestureEventRows[] = {
    {"onTap", "GestureEvent", "a completed tap; phase is ended"},
    {"onDoubleTap", "GestureEvent", "the second tap in the double-tap window; phase is ended"},
    {"onDrag", "GestureEvent",
     "began/changed/ended/canceled; velocity is logical px/s, scale 1, rotation 0"},
    {"onSwipe", "GestureEvent", "a fast drag; began/ended/canceled with the swipe velocity"},
    {"onPinch", "GestureEvent", "two-pointer pinch; scale is distance / start distance"},
    {"onRotate", "GestureEvent", "two-pointer rotate; rotation is radians"},
    {"onTapCapture", "GestureEvent", "capture-phase onTap: an ancestor claims it first"},
    {"onDoubleTapCapture", "GestureEvent", "capture-phase onDoubleTap"},
    {"onDragCapture", "GestureEvent",
     "capture-phase onDrag: the ancestor sees it before the target"},
    {"onSwipeCapture", "GestureEvent", "capture-phase onSwipe"},
    {"onPinchCapture", "GestureEvent", "capture-phase onPinch"},
    {"onRotateCapture", "GestureEvent", "capture-phase onRotate"},
    {"onLongPressCapture", "LongPressEvent", "capture-phase onLongPress (Began only)"},
};

// `own` followed by the animation event rows, as one static table.
template<std::size_t N> constexpr auto with_animation_events(const EventRow (&own)[N]) {
    constexpr std::size_t kExtra = std::size(kAnimationEventRows);
    std::array<EventRow, N + kExtra> out{};
    for (std::size_t i = 0; i < N; ++i) {
        out[i] = own[i];
    }
    for (std::size_t i = 0; i < kExtra; ++i) {
        out[N + i] = kAnimationEventRows[i];
    }
    return out;
}

// `own`, then the gesture event rows, then the eight animation/transition rows: the event set of
// View, Text, Button and Scroll (issue #1861).
template<std::size_t N> constexpr auto with_gesture_and_animation_events(const EventRow (&own)[N]) {
    constexpr std::size_t kGesture = std::size(kGestureEventRows);
    constexpr std::size_t kAnimation = std::size(kAnimationEventRows);
    std::array<EventRow, N + kGesture + kAnimation> out{};
    for (std::size_t i = 0; i < N; ++i) {
        out[i] = own[i];
    }
    for (std::size_t i = 0; i < kGesture; ++i) {
        out[N + i] = kGestureEventRows[i];
    }
    for (std::size_t i = 0; i < kAnimation; ++i) {
        out[N + kGesture + i] = kAnimationEventRows[i];
    }
    return out;
}

} // namespace tessera::schema::internal::data