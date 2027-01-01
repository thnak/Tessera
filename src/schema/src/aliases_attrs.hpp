// SPDX-License-Identifier: MIT

// The attribute rewrites of the lowercase HTML tag aliases (docs/specs/jsx-intrinsics-v1/
// html-aliases.md section 3), split from aliases.cpp so neither file outgrows the 500-line limit.

#pragma once

#include "tables.hpp"

#include <array>
#include <cstddef>
#include <iterator>
#include <span>

namespace tessera::schema::internal::alias_data {

template<typename Row, std::size_t N> constexpr std::span<const Row> rows(const Row (&list)[N]) {
    return std::span<const Row>(list);
}

// --- attribute rewrites ---------------------------------------------------------------------

inline constexpr AliasValue kButtonTypeValues[] = {
    {"button", "", false, ""},
    // submit/reset lower to the `form::submit`/`form::reset` click action of the enclosing
    // `form` (#1134); a button outside a form is a codegen error.
    {"submit", "form::submit", false, ""},
    {"reset", "form::reset", false, ""},
};

inline constexpr AliasAttr kButtonAttrs[] = {
    {"type", AliasAttrKind::ValueMap, "", "use `type=\"button\"`, `\"submit\"` or `\"reset\"`",
     rows(kButtonTypeValues), "must be a string literal"},
};

inline constexpr AliasValue kWrapValues[] = {
    {"soft", "word", false, ""},
    {"off", "none", false, ""},
    {"hard", "", true, "HTML hard wrapping has no V1 equivalent"},
};

inline constexpr AliasAttr kTextAreaAttrs[] = {
    {"wrap", AliasAttrKind::ValueMap, "", "HTML hard wrapping has no V1 equivalent",
     rows(kWrapValues), ""},
    {"cols", AliasAttrKind::Reject, "", "set a width in `style`", {}, ""},
};

inline constexpr AliasAttr kInputAttrs[] = {
    {"autoComplete",
     AliasAttrKind::Rename,
     "autofill",
     "",
     {},
     "tokens email/username/current-password/new-password/one-time-code/name/tel/"
     "street-address/postal-code pass; `off` is dropped; any other token is HTML_ATTR [Q19]"},
    {"checked",
     AliasAttrKind::Reject,
     "",
     "form and validation belong to library `Form`/`Field`",
     {},
     ""},
    {"defaultChecked",
     AliasAttrKind::Reject,
     "",
     "form and validation belong to library `Form`/`Field`",
     {},
     ""},
    {"name",
     AliasAttrKind::Reject,
     "",
     "form and validation belong to library `Form`/`Field`",
     {},
     ""},
    {"required",
     AliasAttrKind::Reject,
     "",
     "form and validation belong to library `Form`/`Field`",
     {},
     ""},
    {"pattern",
     AliasAttrKind::Reject,
     "",
     "form and validation belong to library `Form`/`Field`",
     {},
     ""},
    {"min",
     AliasAttrKind::Reject,
     "",
     "form and validation belong to library `Form`/`Field`",
     {},
     ""},
    {"max",
     AliasAttrKind::Reject,
     "",
     "form and validation belong to library `Form`/`Field`",
     {},
     ""},
    {"step",
     AliasAttrKind::Reject,
     "",
     "form and validation belong to library `Form`/`Field`",
     {},
     ""},
    {"minLength",
     AliasAttrKind::Reject,
     "",
     "use `maxLength`; minimum length is a form rule",
     {},
     ""},
    {"multiple", AliasAttrKind::Reject, "", "no V1 meaning", {}, ""},
    {"accept", AliasAttrKind::Reject, "", "no V1 meaning", {}, ""},
    {"list", AliasAttrKind::Reject, "", "no V1 meaning", {}, ""},
    {"form", AliasAttrKind::Reject, "", "no V1 meaning", {}, ""},
    {"size", AliasAttrKind::Reject, "", "no V1 meaning", {}, ""},
    {"autoFocus",
     AliasAttrKind::Reject,
     "",
     "not in V1 on inputs; use it on a focusable `View`",
     {},
     ""},
    {"spellCheck", AliasAttrKind::Reject, "", "not in V1", {}, ""},
    {"autoCapitalize", AliasAttrKind::Reject, "", "not in V1", {}, ""},
    {"autoCorrect", AliasAttrKind::Reject, "", "not in V1", {}, ""},
};

inline constexpr AliasAttr kImgAttrs[] = {
    {"width",
     AliasAttrKind::ToStyle,
     "width",
     "",
     {},
     "a number or numeric string is dp; with `style.width` it is TESSERA_JSX_PROP_CONFLICT"},
    {"height",
     AliasAttrKind::ToStyle,
     "height",
     "",
     {},
     "a number or numeric string is dp; with `style.height` it is TESSERA_JSX_PROP_CONFLICT"},
    {"srcSet", AliasAttrKind::Keep, "", "", {}, "a responsive candidate list (#1299)"},
    {"sizes", AliasAttrKind::Keep, "", "", {}, "the layout width for `w` descriptors (#1299)"},
    {"loading", AliasAttrKind::Reject, "", "no V1 meaning", {}, ""},
    {"decoding", AliasAttrKind::Reject, "", "no V1 meaning", {}, ""},
    {"crossOrigin", AliasAttrKind::Reject, "", "no V1 meaning", {}, ""},
    // `img onLoad`/`onError` lower onto the `Image` load-outcome events (#1358, ADR-098): the
    // sink reports once per resolved selection, the generated component defers the handler to the
    // next flush.
    {"onLoad",
     AliasAttrKind::Keep,
     "",
     "",
     {},
     "the Image onLoad event: the winning candidate index (#1358)"},
    {"onError",
     AliasAttrKind::Keep,
     "",
     "",
     {},
     "the Image onError event: no candidate loaded (#1358)"},
};

// `<video>` / `<audio>` (docs/specs/media-components-v1.md section 3.2; #1301, #1793): lowercase
// media tags lower onto the `Video` / `AudioPlayer` components with the `sources` list built from
// `src` and `<source>` children, `width`/`height` as layout size, `currentTime` -> `position`,
// `defaultMuted` -> uncontrolled `muted`, and the ignored attributes diagnosed once each.
inline constexpr AliasAttr kMediaAttrs[] = {
    {"src",
     AliasAttrKind::Keep,
     "",
     "",
     {},
     "the declared media source; shorthand for one `sources` entry (#1301)"},
    {"poster",
     AliasAttrKind::Keep,
     "",
     "",
     {},
     "the poster image shown before the first frame and after device loss"},
    {"width",
     AliasAttrKind::ToStyle,
     "width",
     "",
     {},
     "a number or numeric string is dp; with `style.width` it is TESSERA_JSX_PROP_CONFLICT"},
    {"height",
     AliasAttrKind::ToStyle,
     "height",
     "",
     {},
     "a number or numeric string is dp; with `style.height` it is TESSERA_JSX_PROP_CONFLICT"},
    {"controls",
     AliasAttrKind::Keep,
     "",
     "",
     {},
     "the library chrome part set; `false` for custom controls"},
    {"loop",
     AliasAttrKind::Keep,
     "",
     "",
     {},
     "restart at the start on end; `onEnded` does not fire"},
    {"muted", AliasAttrKind::Keep, "", "", {}, "the muted prop"},
    {"defaultMuted",
     AliasAttrKind::Rename,
     "muted",
     "",
     {},
     "uncontrolled `muted`; never together with `muted`"},
    {"currentTime",
     AliasAttrKind::Rename,
     "position",
     "",
     {},
     "seconds; the initial/seek position prop"},
    {"preload",
     AliasAttrKind::Keep,
     "",
     "",
     {},
     "`none`, `metadata` (default) or `auto`; a hint the governor may lower"},
    {"autoplay",
     AliasAttrKind::Keep,
     "",
     "",
     {},
     "`playing` only together with `muted` or `defaultMuted`; otherwise a diagnostic"},
    {"autoPlay", AliasAttrKind::Keep, "", "", {}, "React spelling of `autoplay`"},
    {"playsInline",
     AliasAttrKind::Reject,
     "",
     "ignored with one build-time diagnostic each",
     {},
     "no native meaning; ignored with one build-time diagnostic"},
    {"crossorigin",
     AliasAttrKind::Reject,
     "",
     "ignored with one build-time diagnostic each",
     {},
     "no native meaning; ignored with one build-time diagnostic"},
    {"crossOrigin",
     AliasAttrKind::Reject,
     "",
     "ignored with one build-time diagnostic each",
     {},
     "no native meaning; ignored with one build-time diagnostic"},
    {"controlslist",
     AliasAttrKind::Reject,
     "",
     "ignored with one build-time diagnostic each",
     {},
     "no native meaning; ignored with one build-time diagnostic"},
    {"controlsList",
     AliasAttrKind::Reject,
     "",
     "ignored with one build-time diagnostic each",
     {},
     "no native meaning; ignored with one build-time diagnostic"},
    {"disablePictureInPicture",
     AliasAttrKind::Reject,
     "",
     "ignored with one build-time diagnostic each",
     {},
     "no native meaning; ignored with one build-time diagnostic"},
    {"disableRemotePlayback",
     AliasAttrKind::Reject,
     "",
     "ignored with one build-time diagnostic each",
     {},
     "no native meaning; ignored with one build-time diagnostic"},
};

// `ol start`/`reversed` and `li value` number the markers of the list (docs/design/list-style.md
// section 2). They are carried as `aria-*` pairs on the node, which the marker painter reads.
inline constexpr AliasAttr kOrderedListAttrs[] = {
    {"start", AliasAttrKind::Rename, "aria-start", "", {}, "a static integer"},
    {"reversed", AliasAttrKind::Rename, "aria-reversed", "", {}, "a bare flag or a static boolean"},
};

inline constexpr AliasAttr kListItemAttrs[] = {
    {"value", AliasAttrKind::Rename, "aria-value", "", {}, "a static integer"},
};

// Table spans (docs/design/table-layout.md section 2) are carried as `aria-colspan`/`aria-rowspan`,
// the ARIA names of the same facts; the layout input and the accessibility tree both read them.
inline constexpr AliasAttr kCellAttrs[] = {
    {"colSpan", AliasAttrKind::Rename, "aria-colspan", "", {}, "a static integer"},
    {"rowSpan",
     AliasAttrKind::Rename,
     "aria-rowspan",
     "",
     {},
     "a static integer; 0 spans the group"},
};

// `th scope` (issue #1049): `row` makes the cell a row header (`role="rowheader"`), `col` keeps the
// column header the tag injects, and the group values and `auto` are accepted and dropped (the
// accessibility tree has no group scope). Any other value is rejected.
inline constexpr AliasValue kScopeValues[] = {
    {"col", "", false, ""},      {"row", "rowheader", false, ""}, {"colgroup", "", false, ""},
    {"rowgroup", "", false, ""}, {"auto", "", false, ""},
};

inline constexpr AliasAttr kHeaderCellAttrs[] = {
    {"colSpan", AliasAttrKind::Rename, "aria-colspan", "", {}, "a static integer"},
    {"rowSpan",
     AliasAttrKind::Rename,
     "aria-rowspan",
     "",
     {},
     "a static integer; 0 spans the group"},
    {"scope", AliasAttrKind::ValueMap, "",
     "write scope=\"row\", \"col\", \"rowgroup\" or \"colgroup\"", rows(kScopeValues),
     "must be a string literal; `row` is `role=\"rowheader\"`"},
};

inline constexpr AliasAttr kColumnAttrs[] = {
    {"span", AliasAttrKind::Rename, "aria-colspan", "", {}, "a static integer"},
};

// `href` is the only attribute with behavior (issue #542): an absolute route path goes through the
// navigation service, a URL with an allowed scheme through the shell service. `target` and `rel`
// describe browser window and privacy behavior the engine does not have, so the values a port
// writes everywhere are accepted and dropped; any other value is rejected.
inline constexpr AliasValue kAnchorTargetValues[] = {
    {"_self", "", false, ""},
    {"_blank", "", false, ""},
};

inline constexpr AliasValue kAnchorRelValues[] = {
    {"noopener", "", false, ""},
    {"noreferrer", "", false, ""},
    {"noopener noreferrer", "", false, ""},
    {"nofollow", "", false, ""},
    {"external", "", false, ""},
};

inline constexpr AliasAttr kAnchorAttrs[] = {
    {"href", AliasAttrKind::Rename, "aria-href", "", {}, "a static string of at most 2048 bytes"},
    {"target", AliasAttrKind::ValueMap, "",
     "an external URL always opens through the shell service", rows(kAnchorTargetValues),
     "must be a string literal"},
    {"rel", AliasAttrKind::ValueMap, "", "an external URL always opens through the shell service",
     rows(kAnchorRelValues), "must be a string literal"},
    {"download",
     AliasAttrKind::Reject,
     "",
     "no V1 meaning; use the shell service's save dialog",
     {},
     ""},
};

inline constexpr AliasAttr kLabelAttrs[] = {
    {"htmlFor", AliasAttrKind::Rename, "aria-for", "", {}, "a static string naming a control's id"},
};

// --- svg rewrite typings (html-aliases.md section 5.1, issue #1159) ----------------------------
// The attributes the svg rewrite pass reads. A paint attribute is read from the `svg`, each `g`
// and each shape; a geometry attribute must be a plain number literal.

inline constexpr AliasRewriteProp kSvgPaint[] = {
    {"fill", "string", false},
    {"stroke", "string", false},
    {"strokeWidth", "number | string", false},
    {"strokeLinecap", "\"butt\" | \"round\" | \"square\"", false},
    {"strokeDasharray", "number | string", false},
    {"strokeDashoffset", "number | string", false},
    {"strokeLinejoin", "\"miter\" | \"round\" | \"bevel\"", false},
    {"fillRule", "\"nonzero\" | \"evenodd\"", false},
    {"opacity", "number | string", false},
    {"fillOpacity", "number | string", false},
    {"strokeOpacity", "number | string", false},
    {"transform", "string", false},
};

inline constexpr AliasRewriteProp kSvgRootProps[] = {
    {"viewBox", "string", true},          {"width", "number | string", false},
    {"height", "number | string", false}, {"xmlns", "string", false},
    {"version", "string", false},         {"focusable", "boolean | string", false},
};

inline constexpr AliasRewriteProp kSvgGroupProps[] = {
    {"key", "string | number", false},
    {"id", "string", false},
};

inline constexpr AliasRewriteProp kSvgPathProps[] = {{"d", "string", true},
                                                     {"pathLength", "number | string", false}};
inline constexpr AliasRewriteProp kSvgRectProps[] = {
    {"x", "number | string", false},         {"y", "number | string", false},
    {"width", "number | string", true},      {"height", "number | string", true},
    {"rx", "number | string", false},        {"ry", "number | string", false},
    {"pathLength", "number | string", false}};
inline constexpr AliasRewriteProp kSvgCircleProps[] = {{"cx", "number | string", false},
                                                       {"cy", "number | string", false},
                                                       {"r", "number | string", true}};
inline constexpr AliasRewriteProp kSvgEllipseProps[] = {{"cx", "number | string", false},
                                                        {"cy", "number | string", false},
                                                        {"rx", "number | string", true},
                                                        {"ry", "number | string", true}};
inline constexpr AliasRewriteProp kSvgLineProps[] = {{"x1", "number | string", false},
                                                     {"y1", "number | string", false},
                                                     {"x2", "number | string", false},
                                                     {"y2", "number | string", false},
                                                     {"pathLength", "number | string", false}};
inline constexpr AliasRewriteProp kSvgPointsProps[] = {{"points", "string", true},
                                                       {"pathLength", "number | string", false}};
// `<use>` carries its reference and optional translation (html-aliases.md section 5.1, #1159).
inline constexpr AliasRewriteProp kSvgUseProps[] = {{"href", "string", false},
                                                    {"xlinkHref", "string", false},
                                                    {"x", "number | string", false},
                                                    {"y", "number | string", false}};
// `<text>` inside an `<svg>` maps to a positioned host `Text` (#1159): coordinates, font,
// solid fill and single-line start-anchored alphabetic baseline only.
inline constexpr AliasRewriteProp kSvgTextProps[] = {
    {"x", "number | string", false},
    {"y", "number | string", false},
    {"fontSize", "number | string", false},
    {"fontFamily", "string", false},
    {"fontWeight", "number | string", false},
    {"fill", "string", false},
    {"stroke", "\"none\"", false},
    {"opacity", "number | string", false},
    {"fillOpacity", "number | string", false},
    {"textAnchor", "\"start\"", false},
    {"dominantBaseline", "\"auto\" | \"alphabetic\"", false},
    {"key", "string | number", false},
    {"id", "string", false},
};
// `<picture>`/`<source>` are rewritten onto the `<img>` and its structured `sources` (#1299,
// #1159). `picture` carries only `key`; `source` carries the grouping attributes.
inline constexpr AliasRewriteProp kPictureProps[] = {{"key", "string | number", false}};
// `<option>` is folded into its `<select>`'s lists by the front end (#1132).
inline constexpr AliasRewriteProp kOptionProps[] = {
    {"value", "string | number", false},
    {"disabled", "boolean", false},
    {"key", "string | number", false},
    {"children", "string | number | (string | number)[]", false}};
inline constexpr AliasRewriteProp kSourceProps[] = {{"srcSet", "string", false},
                                                    {"media", "string", false},
                                                    {"sizes", "string", false},
                                                    {"type", "string", false},
                                                    {"key", "string | number", false}};

template<std::size_t A, std::size_t B>
constexpr std::array<AliasRewriteProp, A + B> join(const AliasRewriteProp (&a)[A],
                                                   const AliasRewriteProp (&b)[B]) {
    std::array<AliasRewriteProp, A + B> out{};
    for (std::size_t i = 0; i < A; ++i) {
        out[i] = a[i];
    }
    for (std::size_t i = 0; i < B; ++i) {
        out[A + i] = b[i];
    }
    return out;
}

// Every shape carries its geometry, `key`, `id` and the paint; `svg` and `g` the paint only.
template<std::size_t N> constexpr auto shape_props(const AliasRewriteProp (&geometry)[N]) {
    constexpr std::size_t kIdentity = std::size(kSvgGroupProps);
    std::array<AliasRewriteProp, N + kIdentity + std::size(kSvgPaint)> out{};
    std::size_t at = 0;
    for (const AliasRewriteProp& prop : geometry) {
        out[at++] = prop;
    }
    for (const AliasRewriteProp& prop : kSvgGroupProps) {
        out[at++] = prop;
    }
    for (const AliasRewriteProp& prop : kSvgPaint) {
        out[at++] = prop;
    }
    return out;
}

inline constexpr auto kSvgRoot = join(kSvgRootProps, kSvgPaint);
inline constexpr auto kSvgGroup = join(kSvgGroupProps, kSvgPaint);
inline constexpr auto kSvgPath = shape_props(kSvgPathProps);
inline constexpr auto kSvgRect = shape_props(kSvgRectProps);
inline constexpr auto kSvgCircle = shape_props(kSvgCircleProps);
inline constexpr auto kSvgEllipse = shape_props(kSvgEllipseProps);
inline constexpr auto kSvgLine = shape_props(kSvgLineProps);
inline constexpr auto kSvgPoints = shape_props(kSvgPointsProps);
inline constexpr auto kSvgUse = shape_props(kSvgUseProps);
inline constexpr auto kSvgText = std::to_array(kSvgTextProps);

} // namespace tessera::schema::internal::alias_data
