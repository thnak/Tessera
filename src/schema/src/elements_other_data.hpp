// SPDX-License-Identifier: MIT

// Table data of the intrinsic elements, split by element spec so no file outgrows the 500-line
// hard limit. Included by the single element row table in elements_data.hpp.

#pragma once

#include "data_helpers.hpp"

namespace tessera::schema::internal::data {
inline constexpr EventRow kScrollEvents[] = {
    {"onScroll", "ScrollEvent", ""},
    // A click on a row inside the scrollport bubbles to the Scroll exactly as it does to a View, so
    // the container that owns the rows can react to the press without an extra wrapper (issue
    // #1244). It is a pointer-only event; a Scroll is not focusable, so no keyboard activation.
    {"onClick", "ClickEvent", ""},
    {"onDoubleClick", "ClickEvent",
     "the second click on this node within 500 ms and 8 px; follows that click"},
    {"onPointerDown", "PointerEvent", ""},
    {"onPointerUp", "PointerEvent", ""},
    {"onPointerMove", "PointerEvent", ""},
    {"onPointerEnter", "PointerEvent", ""},
    {"onPointerLeave", "PointerEvent", ""},
    {"onPointerCancel", "PointerEvent", ""},
    {"onWheel", "WheelEvent", ""},
    {"onLongPress", "LongPressEvent",
     "fires once when the press has been held for the long-press threshold (500 ms default); "
     "a long-press-only action needs a keyboard or menu alternative"},
    {"onContextMenu", "ContextMenuEvent",
     "secondary button, Shift+F10, Menu key or touch long-press; `preventDefault` suppresses the "
     "default menu (#1327)"},
    {"onSizeChange", "SizeChangeEvent", "layout observation; no bubbling, not a pointer event"},
};

inline constexpr EventRow kImageEvents[] = {
    {"onSizeChange", "SizeChangeEvent", "layout observation; no bubbling, not a pointer event"},
    // The paint sink's load outcome (#1358, ADR-098), delivered once per resolved source
    // selection (the matching candidate chain plus the winning candidate). `onLoad` takes the
    // winning candidate index; `onError` takes no payload and fires only when the whole matching
    // chain failed.
    {"onLoad", "ImageLoadEvent", "the winning source index, once per resolved selection (#1358)"},
    {"onError", "", "every matching candidate failed, once per resolved selection (#1358)"},
};

inline constexpr EventRow kPathEvents[] = {
    {"onSizeChange", "SizeChangeEvent", "layout observation; no bubbling, not a pointer event"},
};

inline constexpr PropRow kImageProps[] = {
    {"src",
     "string",
     ValueKind::Expression,
     true,
     "",
     "props.src",
     {},
     {},
     "a project-relative asset path (the file must exist and be PNG/JPEG/WebP) or an https:// URL "
     "(#1300); http, file and data are rejected; an expression is checked at run time"},
    {"alt",
     "string",
     ValueKind::Expression,
     true,
     "",
     "props.alt",
     {},
     {},
     "required even though it is an expression; empty means decorative"},
    {"fit",
     "\"contain\" | \"cover\" | \"fill\" | \"none\"",
     ValueKind::Literal,
     false,
     "contain",
     "props.fit",
     {},
     {},
     "CSS object-fit: contain fits the whole image inside the box, cover fills and crops, fill "
     "stretches, none draws the intrinsic size (issue #1311)"},
    {"decodeSize",
     "\"display\" | \"original\"",
     ValueKind::Literal,
     false,
     "display",
     "props.decodeSize",
     {},
     {},
     "display decodes at layout size x DPR; original keeps the source size (zoom and edit)"},
    {"srcSet",
     "string",
     ValueKind::Literal,
     false,
     "",
     "props.srcSet",
     {},
     {},
     "responsive candidates as `url 1x, url2 2x` or `url 400w, url2 800w` (#1299); the runtime "
     "picks the smallest that covers the display box at its device scale"},
    {"sizes",
     "string",
     ValueKind::Literal,
     false,
     "",
     "props.sizes",
     {},
     {},
     "the width a `w` descriptor is measured against, as HTML `img sizes` "
     "(`(min-width: 800px) 50vw, 100vw`); only meaningful with a `w` `srcSet` (#1299)"},
    {"placeholder",
     "string",
     ValueKind::Literal,
     false,
     "",
     "props.placeholder",
     {},
     {},
     "shown until the image is decoded (#1300): a hex colour (#rgb, #rrggbb, #rrggbbaa) or a "
     "project-relative asset path; never a URL"},
    {"loading",
     "\"eager\" | \"lazy\"",
     ValueKind::Literal,
     false,
     "eager",
     "props.loading",
     {},
     {},
     "lazy starts a network fetch when the image first comes near the viewport (#1300)"},
    {"sources",
     "ImageSourceGroup[]",
     ValueKind::Expression,
     false,
     "",
     "props.sources",
     {},
     {},
     "a structured `<picture>` source list (ADR-092, #1299): an array of groups "
     "`{ media?, sizes?, type?, candidates: [{ src, x?, w? }] }`, each a priority step; the first "
     "matching group wins. Written by the `<picture>` rewrite; lowers to `image_sources`"},
};

inline constexpr PropRow kPathProps[] = {
    {"d",
     "string",
     ValueKind::Literal,
     true,
     "",
     "props.d",
     {},
     {},
     "SVG path data; parsed by the analysis pass"},
    {"viewBox",
     "string",
     ValueKind::Literal,
     true,
     "",
     "props.viewBox",
     {},
     {},
     "four numbers; width and height greater than 0"},
    {"fill",
     "color | var(--name) | \"none\"",
     ValueKind::Literal,
     false,
     "none",
     "props.fill",
     {},
     {},
     ""},
    {"fillGradient",
     "string",
     ValueKind::Literal,
     false,
     "",
     "props.fillGradient",
     {},
     {},
     "canonical gradient paint-server descriptor written by the `<svg>` rewrite (#1159)"},
    {"stroke",
     "color | var(--name) | \"none\"",
     ValueKind::Literal,
     false,
     "none",
     "props.stroke",
     {},
     {},
     ""},
    {"strokeGradient",
     "string",
     ValueKind::Literal,
     false,
     "",
     "props.strokeGradient",
     {},
     {},
     "canonical gradient paint-server descriptor for the stroke, written by the `<svg>` rewrite "
     "(#1159)"},
    {"strokeWidth",
     "number",
     ValueKind::Literal,
     false,
     "1",
     "props.strokeWidth",
     {},
     {},
     "viewBox units; ignored when stroke is none"},
    {"strokeLinecap",
     "\"butt\" | \"round\" | \"square\"",
     ValueKind::Literal,
     false,
     "butt",
     "props.strokeLinecap",
     {},
     {},
     "stroke end caps; ignored when stroke is none"},
    {"strokeLinejoin",
     "\"miter\" | \"round\" | \"bevel\"",
     ValueKind::Literal,
     false,
     "miter",
     "props.strokeLinejoin",
     {},
     {},
     "stroke corner joins; ignored when stroke is none"},
    {"fillRule",
     "\"nonzero\" | \"evenodd\"",
     ValueKind::Literal,
     false,
     "nonzero",
     "props.fillRule",
     {},
     {},
     "which regions a self-overlapping path fills"},
    {"opacity",
     "number",
     ValueKind::Literal,
     false,
     "1",
     "props.opacity",
     {},
     {},
     "whole-document opacity, clamped to 0..1 (issue #1159)"},
    {"fillOpacity",
     "number",
     ValueKind::Literal,
     false,
     "1",
     "props.fillOpacity",
     {},
     {},
     "fill opacity, clamped to 0..1 (issue #1159)"},
    {"strokeOpacity",
     "number",
     ValueKind::Literal,
     false,
     "1",
     "props.strokeOpacity",
     {},
     {},
     "stroke opacity, clamped to 0..1 (issue #1159)"},
    {"label",
     "string",
     ValueKind::Expression,
     false,
     "",
     "props.label",
     {},
     {},
     "accessible name; without it the path is decorative"},
};

inline constexpr PropRow kScrollProps[] = {
    {"axis",
     "\"y\" | \"x\" | \"both\"",
     ValueKind::Literal,
     false,
     "y",
     "props.axis",
     {},
     {},
     "scroll axes [Q10]"},
};

inline constexpr PropRow kSpacerProps[] = {
    {"size",
     "length",
     ValueKind::Literal,
     false,
     "",
     "props.size",
     {},
     {},
     "fixed main-axis size; one of size or grow"},
    {"grow",
     "number",
     ValueKind::Literal,
     false,
     "0",
     "props.grow",
     {},
     {},
     "share of the free main-axis space; 0 or greater"},
};

inline constexpr std::string_view kSpacerSizeProps[] = {"size", "grow"};
inline constexpr ConstraintRow kImageConstraints[] = {
    {ConstraintKind::Custom,
     {},
     false,
     "TESSERA_JSX_IMAGE_SRC",
     "the src file must exist, be PNG/JPEG/WebP and within the resource limits"},
    {ConstraintKind::Custom, {}, false, "TESSERA_JSX_IMAGE_ALT", "alt is required"},
    {ConstraintKind::Custom, {}, false, "TESSERA_JSX_IMAGE_FORMAT", ""},
    {ConstraintKind::Custom, {}, false, "TESSERA_JSX_IMAGE_SIZE", ""},
};

inline constexpr ConstraintRow kPathConstraints[] = {
    {ConstraintKind::Custom, {}, false, "TESSERA_JSX_PATH_DATA", "d must parse as SVG path data"},
};

inline constexpr ConstraintRow kSpacerConstraints[] = {
    {ConstraintKind::OneOf, tags(kSpacerSizeProps), false, "TESSERA_JSX_SPACER_EMPTY",
     "a Spacer needs exactly one of size and grow"},
};

// `Canvas` (P18, docs/design/canvas-seam.md section 5): a leaf box whose painting belongs to
// an embedding library through a registered canvas::CanvasSurface, never to a PaintData
// payload of its own. It takes the View event set because a foreign surface is interactive
// (pointer, wheel, focus) exactly like a View; `label` is its accessible name, like
// `Path.label`. There are no size props: width/height/aspect-ratio are ordinary style, and
// the box is laid out by the style engine like any other leaf.
inline constexpr PropRow kCanvasProps[] = {
    {"label",
     "string",
     ValueKind::Expression,
     false,
     "",
     "props.label",
     {},
     {},
     "accessible name, like Path.label; without it the surface is decorative"},
};

inline constexpr ConstraintRow kCanvasConstraints[] = {
    {ConstraintKind::Custom,
     {},
     false,
     "TESSERA_JSX_CANVAS_CHILDREN",
     "children of any kind are an error; content comes from a registered surface"},
};

} // namespace tessera::schema::internal::data