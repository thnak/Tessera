// SPDX-License-Identifier: MIT

// The single element row table (docs/specs/jsx-intrinsics-v1/README.md section 3). The rows
// reference the per-spec data arrays in elements_basic_data.hpp, elements_other_data.hpp,
// elements_media_data.hpp, elements_markdown_data.hpp and elements_virtual_data.hpp, which keeps
// every file under the 500-line hard limit.

#pragma once

#include "elements_basic_data.hpp"
#include "elements_lottie_data.hpp"
#include "elements_markdown_data.hpp"
#include "elements_media_data.hpp"
#include "elements_other_data.hpp"
#include "elements_virtual_data.hpp"

#include <array>
#include <cstddef>
#include <span>

namespace tessera::schema::internal {
// Every element with a scene node also accepts the eight animation and transition events
// (common-and-events.md section 5). `Spacer` and `ErrorBoundary` have no node of their own.
inline constexpr auto kViewEventsAll = data::with_gesture_and_animation_events(data::kViewEvents);
inline constexpr auto kButtonEventsAll =
    data::with_gesture_and_animation_events(data::kButtonEvents);
inline constexpr auto kTextInputEventsAll = data::with_animation_events(data::kTextInputEvents);
inline constexpr auto kImageEventsAll = data::with_animation_events(data::kImageEvents);
inline constexpr auto kPathEventsAll = data::with_animation_events(data::kPathEvents);
inline constexpr auto kScrollEventsAll =
    data::with_gesture_and_animation_events(data::kScrollEvents);
inline constexpr auto kVirtualEventsAll = data::with_animation_events(data::kVirtualEvents);
inline constexpr auto kCustomElementEventsAll =
    data::with_animation_events(data::kCustomElementEvents);
inline constexpr auto kMediaEventsAll = data::with_animation_events(data::kMediaEvents);
inline constexpr auto kLottieEventsAll = data::with_animation_events(data::kLottieEvents);

inline constexpr ElementRow kElements[] = {
    {"View", "View", ChildrenKind::TextAndNodes, "View", "generic", true, true, data::kViewProps,
     kViewEventsAll, data::kViewConstraints,
     "container; children are laid out by the style engine"},
    {"Text",
     "Text",
     ChildrenKind::InlineText,
     "Text",
     "text",
     true,
     true,
     data::kTextProps,
     kViewEventsAll,
     {},
     "text runs, or inline spans (elements-basic.md section 2.1)"},
    {"Button", "Button", ChildrenKind::TextAndNodes, "Button", "button", true, true,
     data::kButtonProps, kButtonEventsAll, data::kButtonConstraints,
     "text-only children become props.label; with an element child each run is a synthetic Text"},
    {"TextInput", "TextInput", ChildrenKind::None, "TextInput", "textbox", true, true,
     data::kTextInputProps, kTextInputEventsAll, data::kTextInputConstraints,
     "leaf; children are rejected"},
    {"TextArea", "TextArea", ChildrenKind::None, "TextArea", "textbox", true, true,
     data::kTextInputProps, kTextInputEventsAll, data::kTextInputConstraints,
     "multi-line; rows and wrap exist, secure does not"},
    {"Image", "Image", ChildrenKind::None, "Image", "img", true, true, data::kImageProps,
     kImageEventsAll, data::kImageConstraints, "alt=\"\" makes it decorative"},
    {"Path", "Path", ChildrenKind::None, "Path", "img", true, true, data::kPathProps,
     kPathEventsAll, data::kPathConstraints,
     "role img only when label is present; otherwise decorative"},
    {"Scroll",
     "Scroll",
     ChildrenKind::Nodes,
     "Scroll",
     "scroll view",
     true,
     true,
     data::kScrollProps,
     kScrollEventsAll,
     {},
     "the only built-in scroll container"},
    {"Spacer",
     "Spacer",
     ChildrenKind::None,
     "",
     "presentation",
     false,
     false,
     data::kSpacerProps,
     {},
     data::kSpacerConstraints,
     "always decorative; no className or style"},
    {"VirtualList", "VirtualList", ChildrenKind::Template, "VirtualList", "list", true, true,
     data::kVirtualListProps, kVirtualEventsAll, data::kVirtualListConstraints,
     "exactly one `.map` template child"},
    {"VirtualGrid", "VirtualGrid", ChildrenKind::Template, "VirtualGrid", "list", true, true,
     data::kVirtualGridProps, kVirtualEventsAll, data::kVirtualGridConstraints,
     "exactly one `.map` template child"},
    {"ErrorBoundary", "ErrorBoundary", ChildrenKind::One, "", "", false, false,
     data::kErrorBoundaryProps, data::kErrorBoundaryEvents, data::kErrorBoundaryConstraints,
     "not painted, no layout effect"},
    {"Suspense",
     "Suspense",
     ChildrenKind::One,
     "",
     "",
     false,
     false,
     data::kSuspenseProps,
     {},
     data::kSuspenseConstraints,
     "not painted, no layout effect; shows fallback while a read loads"},
    // ADR-081: draws nothing where it is written; its one child is built into the host's overlay
    // content root while `open` is true.
    {"Overlay", "Overlay", ChildrenKind::One, "", "", false, false, data::kOverlayProps,
     data::kOverlayEvents, data::kOverlayConstraints,
     "not painted where written; the child is mounted in the host overlay layer while open"},
    {"CustomElement",
     "CustomElement",
     ChildrenKind::None,
     "CustomElement",
     "",
     true,
     true,
     data::kCustomElementProps,
     kCustomElementEventsAll,
     {},
     "manifest ui/elements.json supplies props, events and semantics"},
    // P18 (docs/design/canvas-seam.md section 5): a leaf box painted by a registered foreign
    // surface, with the View event set and a Path-style `label`. Implied role img, so the
    // a11y tree reads it as an image with a name - or decorative without one, like Path.
    {"Canvas", "Canvas", ChildrenKind::None, "Canvas", "img", true, true, data::kCanvasProps,
     kViewEventsAll, data::kCanvasConstraints,
     "paints nothing by itself; a registered canvas::CanvasSurface draws into its box"},
    // Issue #1793: the media components (docs/specs/media-components-v1.md).
    {"Video",
     "Video",
     ChildrenKind::None,
     "Video",
     "img",
     true,
     true,
     data::kMediaProps,
     kMediaEventsAll,
     {},
     "video surface, poster and optional chrome; sources lower to media_sources"},
    {"AudioPlayer",
     "AudioPlayer",
     ChildrenKind::None,
     "AudioPlayer",
     "",
     true,
     true,
     data::kMediaProps,
     kMediaEventsAll,
     {},
     "audio-only player with chrome; sources lower to media_sources"},
    // Issue #1615: a runtime Markdown document renderer (docs/specs/components/Markdown.md).
    {"Markdown", "Markdown", ChildrenKind::None, "Markdown", "region", true, true,
     data::kMarkdownProps, data::kMarkdownEvents, data::kMarkdownConstraints,
     "runtime CommonMark renderer; onLink passes the pressed link destination"},
    // Issue #1323: a Lottie animation (docs/specs/components/Lottie.md).
    {"Lottie",
     "Lottie",
     ChildrenKind::None,
     "Lottie",
     "img",
     true,
     true,
     data::kLottieProps,
     kLottieEventsAll,
     {},
     "a Lottie animation that plays on the runtime clock"},
};

constexpr bool element_rows_are_valid(std::span<const ElementRow> list) {
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (list[i].tag.empty() || list[i].ir_kind.empty()) {
            return false;
        }
        for (std::size_t j = i + 1; j < list.size(); ++j) {
            if (list[i].tag == list[j].tag) {
                return false;
            }
        }
        for (const PropRow& prop : list[i].props) {
            if (prop.name.empty() || prop.lowers_to.empty()) {
                return false;
            }
        }
        for (const EventRow& event : list[i].events) {
            if (event.name.empty()) {
                return false;
            }
        }
        for (const ConstraintRow& constraint : list[i].constraints) {
            if (constraint.code.empty()) {
                return false;
            }
        }
    }
    return true;
}

static_assert(std::size(kElements) == 20,
              "the intrinsic list has 20 tags (16 plus Video/AudioPlayer/Markdown/Lottie)");

static_assert(element_rows_are_valid(kElements), "element rows have names and lowering targets");

} // namespace tessera::schema::internal
