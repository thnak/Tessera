// SPDX-License-Identifier: MIT

// See svg_picture.hpp. The `<picture>` rewrite (docs/specs/jsx-intrinsics-v1/html-aliases.md
// section 5.1, issue #1299). Split from svg_rewrite.cpp, which owns the `<svg>`-to-`Path` folding
// and is at its size budget.

#include "image_target_scope.hpp"
#include "svg_picture.hpp"
#include "tessera/compiler/html_approximations.hpp"
#include "tessera/compiler/image_capabilities.hpp"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx::shim {
namespace {

constexpr std::string_view kCode = "TESSERA_JSX_SUBSET_SVG";
constexpr std::string_view kPictureCode = "TESSERA_JSX_PICTURE_SOURCE";

JsxAttribute string_attribute(std::string name, std::string value, Span span) {
    JsxAttribute attribute;
    attribute.name = std::move(name);
    attribute.name_span = span;
    attribute.span = span;
    attribute.kind = JsxAttrKind::String;
    attribute.string_value = std::move(value);
    return attribute;
}

bool has_attribute(const JsxNode& node, std::string_view name) {
    return std::ranges::any_of(
        node.attributes, [&](const JsxAttribute& attribute) { return attribute.name == name; });
}

// A `<source>`'s literal string attribute, or null when absent or not a string.
const std::string* string_of(const JsxNode& source, std::string_view name) {
    for (const JsxAttribute& attribute : source.attributes) {
        if (attribute.name == name && attribute.kind == JsxAttrKind::String) {
            return &attribute.string_value;
        }
    }
    return nullptr;
}

ExprPtr string_expr(std::string text, Span span) {
    auto expr = std::make_unique<Expr>();
    expr->kind = ExprKind::String;
    expr->span = span;
    expr->text = std::move(text);
    return expr;
}

// One `srcSet` entry as a `{ src, x?, w? }` object expression. The descriptor is `1x`/`2x` or
// `800w`; a bare url is `1x` (no descriptor). A malformed entry yields null (the caller warns).
ExprPtr candidate_expr(std::string_view entry, Span span) {
    while (!entry.empty() && (entry.front() == ' ' || entry.front() == '\t')) {
        entry.remove_prefix(1);
    }
    while (!entry.empty() && (entry.back() == ' ' || entry.back() == '\t')) {
        entry.remove_suffix(1);
    }
    const std::size_t space = entry.find_first_of(" \t");
    const std::string_view url = entry.substr(0, space);
    // A project path, or an `https://` URL (#1300); any other scheme is not a source V1 loads.
    const bool https =
        url.size() > 8 && (url.substr(0, 8) == "https://" || url.substr(0, 8) == "HTTPS://");
    if (url.empty() || (url.find(':') != std::string_view::npos && !https)) {
        return nullptr;
    }
    auto object = std::make_unique<Expr>();
    object->kind = ExprKind::Object;
    object->span = span;
    object->height = 2;
    object->properties.push_back(
        ObjectProperty{"src", false, span, string_expr(std::string(url), span)});
    if (space != std::string_view::npos) {
        std::string_view descriptor = entry.substr(space);
        while (!descriptor.empty() && (descriptor.front() == ' ' || descriptor.front() == '\t')) {
            descriptor.remove_prefix(1);
        }
        const char unit = descriptor.empty() ? '\0' : descriptor.back();
        const std::string_view number =
            descriptor.empty() ? descriptor : descriptor.substr(0, descriptor.size() - 1);
        char* stop = nullptr;
        const std::string buffer(number);
        if (unit == 'x') {
            const double value = std::strtod(buffer.c_str(), &stop);
            if (stop == nullptr || *stop != '\0' || !(value > 0.0)) {
                return nullptr;
            }
            auto expr = std::make_unique<Expr>();
            expr->kind = ExprKind::Number;
            expr->span = span;
            expr->number = value;
            expr->text = buffer;
            object->properties.push_back(ObjectProperty{"x", false, span, std::move(expr)});
        } else if (unit == 'w') {
            const long value = std::strtol(buffer.c_str(), &stop, 10);
            if (stop == nullptr || *stop != '\0' || value < 1) {
                return nullptr;
            }
            auto expr = std::make_unique<Expr>();
            expr->kind = ExprKind::Number;
            expr->span = span;
            expr->number = static_cast<double>(value);
            expr->text = buffer;
            object->properties.push_back(ObjectProperty{"w", false, span, std::move(expr)});
        } else {
            return nullptr;
        }
    }
    return object;
}

// Whether the active target keeps the `<source>`: a source with no `type` always, a source whose
// `type` names a format the target decodes, and nothing else (issue #1299 decision 2, #1359).
bool is_decodable_source(const JsxNode& source, std::string_view target) {
    const std::string* type = string_of(source, "type");
    return type == nullptr || image_format_decodable(target, *type);
}

// The warning for a dropped `<source type>`; it names the source (`srcSet`/`type`) and, when a
// target is in force, the target.
void warn_dropped_source(const JsxNode& source, DiagnosticSink& sink, std::string_view target) {
    const std::string* type = string_of(source, "type");
    const std::string* src_set = string_of(source, "srcSet");
    std::string where = "`<source";
    if (src_set != nullptr && !src_set->empty()) {
        where += " srcSet=\"" + *src_set + "\"";
    }
    where += " type=\"" + (type != nullptr ? *type : std::string()) + "\">`";
    sink.report(kPictureCode, Severity::Warning,
                where + (target.empty()
                             ? " is not a format this build decodes; the source is left out"
                             : " is not a format target `" + std::string(target) +
                                   "` decodes; the source is left out"),
                source.span, "use image/png, image/jpeg or image/webp");
}

// One `srcSet` string as a `[{ src, x?, w? }, ...]` array, or null when an entry is malformed (the
// caller warns and keeps the `<img>`). An empty list is null too: a group with no candidate paints
// nothing.
ExprPtr candidates_expr(std::string_view src_set, Span span) {
    auto candidates = std::make_unique<Expr>();
    candidates->kind = ExprKind::Array;
    candidates->span = span;
    candidates->height = 2;
    std::size_t begin = 0;
    while (begin <= src_set.size()) {
        const std::size_t comma = src_set.find(',', begin);
        const std::size_t end = comma == std::string_view::npos ? src_set.size() : comma;
        const std::string_view entry = src_set.substr(begin, end - begin);
        begin = end + 1;
        if (entry.find_first_not_of(" \t") == std::string_view::npos) {
            continue;
        }
        ExprPtr candidate = candidate_expr(entry, span);
        if (!candidate) {
            return nullptr;
        }
        candidates->operands.push_back(std::move(candidate));
    }
    if (candidates->operands.empty()) {
        return nullptr;
    }
    return candidates;
}

// Whether a `srcSet` entry names a URL (a `scheme:` before the first `/`) rather than a project
// asset path. `candidate_expr` rejects both a URL and a malformed entry with null; this lets the
// caller warn with the reason that applies, so a `https://` source points at #1300 instead of
// reading as a typo.
bool srcset_names_url(std::string_view src_set) {
    std::size_t begin = 0;
    while (begin <= src_set.size()) {
        const std::size_t comma = src_set.find(',', begin);
        const std::size_t end = comma == std::string_view::npos ? src_set.size() : comma;
        std::string_view entry = src_set.substr(begin, end - begin);
        begin = end + 1;
        while (!entry.empty() && (entry.front() == ' ' || entry.front() == '\t')) {
            entry.remove_prefix(1);
        }
        const std::string_view url = entry.substr(0, entry.find_first_of(" \t"));
        const std::size_t colon = url.find(':');
        const std::size_t slash = url.find('/');
        const bool https = url.size() > 8 && url.substr(0, 8) == "https://";
        if (!https && colon != std::string_view::npos &&
            (slash == std::string_view::npos || colon < slash)) {
            return true;
        }
    }
    return false;
}

// The warning for a `<source>` whose `srcSet` cannot become a group; keeps the `<img>` as the
// fallback. A `srcSet` that names a URL is well-formed, just not something this build embeds
// (network images are #1300), so it gets that reason instead of reading as malformed.
void report_bad_srcset(const JsxNode& source, DiagnosticSink& sink) {
    const std::string* src_set = string_of(source, "srcSet");
    if (src_set != nullptr && srcset_names_url(*src_set)) {
        sink.report(kPictureCode, Severity::Warning,
                    "`<source>` names a URL whose scheme V1 does not load (only https:// "
                    "and project paths, #1300), so the `<img>` is used",
                    source.span, "use an https:// URL or a project-relative asset path");
    } else {
        sink.report(kPictureCode, Severity::Warning,
                    "`<source>` has a dynamic or malformed `srcSet`; the `<img>` is used",
                    source.span, "write the `srcSet` as a comma list of `url x` or `url w`");
    }
}

// One `<source>` as a group `{ media?, sizes?, type?, candidates: [...] }` object, or null when its
// `srcSet` is missing or malformed.
ExprPtr group_expr(const JsxNode& source, Span span) {
    const std::string* src_set = string_of(source, "srcSet");
    if (src_set == nullptr || src_set->empty()) {
        return nullptr;
    }
    ExprPtr candidates = candidates_expr(*src_set, span);
    if (!candidates) {
        return nullptr;
    }
    auto object = std::make_unique<Expr>();
    object->kind = ExprKind::Object;
    object->span = span;
    object->height = 2;
    for (const std::string_view key : {"media", "sizes", "type"}) {
        if (const std::string* text = string_of(source, key); text != nullptr) {
            object->properties.push_back(
                ObjectProperty{std::string(key), false, span, string_expr(*text, span)});
        }
    }
    object->properties.push_back(ObjectProperty{"candidates", false, span, std::move(candidates)});
    return object;
}

// The `<img>` fallback as the last group. Its `src` is the unconditional candidate and an explicit
// `srcSet` adds its candidates, so a window that matches no `<source>` still paints the `<img>`. A
// malformed `srcSet` yields null (the caller warns and keeps the `<img>`); the `src` alone is a
// valid group even with a bad `srcSet`.
ExprPtr fallback_group_expr(const JsxNode& image, Span span) {
    auto candidates = std::make_unique<Expr>();
    candidates->kind = ExprKind::Array;
    candidates->span = span;
    candidates->height = 2;
    if (const std::string* src = string_of(image, "src"); src != nullptr && !src->empty()) {
        auto entry = std::make_unique<Expr>();
        entry->kind = ExprKind::Object;
        entry->span = span;
        entry->height = 2;
        entry->properties.push_back(ObjectProperty{"src", false, span, string_expr(*src, span)});
        candidates->operands.push_back(std::move(entry));
    }
    if (const std::string* src_set = string_of(image, "srcSet");
        src_set != nullptr && !src_set->empty()) {
        ExprPtr extra = candidates_expr(*src_set, span);
        if (!extra) {
            return nullptr;
        }
        for (ExprPtr& entry : extra->operands) {
            candidates->operands.push_back(std::move(entry));
        }
    }
    auto object = std::make_unique<Expr>();
    object->kind = ExprKind::Object;
    object->span = span;
    object->height = 2;
    if (const std::string* sizes = string_of(image, "sizes"); sizes != nullptr && !sizes->empty()) {
        object->properties.push_back(
            ObjectProperty{"sizes", false, span, string_expr(*sizes, span)});
    }
    object->properties.push_back(ObjectProperty{"candidates", false, span, std::move(candidates)});
    return object;
}

} // namespace

// `<picture>` folds to its `<img>` (the fallback every picture carries), carrying the sources'
// responsive candidates where the `Image` encoding can express them.
//
// One media-less `<source>` with a `srcSet`, over an `<img src>` fallback, is exactly the existing
// `srcSet` + `src` shape: the candidates become the `Image`'s `srcSet` (one priority group, all
// conditional on nothing) and the `<img src>` stays the last fallback. That is the common
// `<picture>` and it lowers with no new IR. Everything else -- a source `media` condition, a
// `type`, or several sources (which need one priority group each) -- becomes the structured
// `Image sources={[...]}` prop (ADR-092, #1299), with the `<img>` as the last group.
void convert_picture(JsxNode& picture, DiagnosticSink& sink) {
    JsxNode* image = nullptr;
    std::vector<JsxNode*> sources;
    for (JsxPtr& child : picture.children) {
        if (child->kind != JsxKind::Element) {
            continue;
        }
        if (child->tag == "img" && image == nullptr) {
            image = child.get();
        } else if (child->tag == "source") {
            sources.push_back(child.get());
        } else {
            sink.error(kCode, "`<picture>` holds only `<source>` and one `<img>`", child->span,
                       "keep the `<img>` fallback and remove `<" + child->tag + ">`");
            return;
        }
    }
    if (image == nullptr) {
        sink.error(kCode, "`<picture>` needs an `<img>` fallback", picture.span,
                   "add `<img src alt />` inside the picture");
        return;
    }
    // `<picture>` itself is replaced by its `<img>`: its only supported attribute is the list
    // `key`, which moves to the <img>; anything else has no wrapper to live on (ADR-059 group F).
    for (JsxAttribute& attribute : picture.attributes) {
        if (attribute.kind == JsxAttrKind::Spread) {
            sink.error(kCode, "an attribute spread on `<picture>` is not supported", attribute.span,
                       "write the attributes on its `<img>`");
            return;
        }
        if (attribute.name != "key") {
            sink.error(kCode,
                       "the attribute `" + std::string(attribute.name) +
                           "` of `<picture>` is not supported",
                       attribute.span, "put it on the `<img>` inside the picture");
            return;
        }
        if (has_attribute(*image, "key")) {
            sink.error(kCode, "`key` on both `<picture>` and its `<img>` is ambiguous",
                       attribute.span, "keep `key` on the `<picture>` only");
            return;
        }
        image->attributes.push_back(std::move(attribute));
    }
    for (const JsxNode* source : sources) {
        for (const JsxAttribute& attribute : source->attributes) {
            if (attribute.kind == JsxAttrKind::Spread) {
                sink.error(kCode, "an attribute spread on `<source>` is not supported",
                           attribute.span, "write the attributes out");
                return;
            }
            const std::string name = std::string(attribute.name);
            if (name != "srcSet" && name != "sizes" && name != "media" && name != "type" &&
                name != "key") {
                sink.error(kCode, "the attribute `" + name + "` of `<source>` is not supported",
                           attribute.span, "put it on the `<img>` or remove it");
                return;
            }
        }
    }
    // Decision 2 of #1299: a source whose `type` the active target cannot decode is dropped here,
    // with a warning naming the source and the target, before it can become a group the runtime
    // would only fail to decode. The drop is a filter, not an error: a `<picture>` whose remaining
    // sources (or `<img>` fallback) still cover the window lowers as usual.
    const std::string_view target = internal::active_image_target();
    std::vector<const JsxNode*> kept;
    std::vector<const JsxNode*> dropped;
    for (const JsxNode* source : sources) {
        if (is_decodable_source(*source, target)) {
            kept.push_back(source);
        } else {
            dropped.push_back(source);
        }
    }
    // No source left for the target is an error, not a warning (decision 2): the `<img>` fallback
    // is a source too, so this only fires when every `<source>` was dropped and the `<img>` names
    // no candidate of its own (a literal `src`/`srcSet`, or a dynamic expression whose value is
    // settled at run time). The error replaces the per-source warnings so the first diagnostic a
    // CLI surfaces is the reason the build stopped.
    const auto has_fallback = [&](std::string_view name) {
        for (const JsxAttribute& attribute : image->attributes) {
            if (attribute.name != name) {
                continue;
            }
            if (attribute.kind == JsxAttrKind::String) {
                return !attribute.string_value.empty();
            }
            return true;
        }
        return false;
    };
    if (!sources.empty() && kept.empty() && !has_fallback("src") && !has_fallback("srcSet")) {
        sink.error(kPictureCode,
                   target.empty()
                       ? "`<picture>` has no source left for this build: every `<source>` was "
                         "dropped and the `<img>` has no fallback"
                       : "`<picture>` has no source left for target `" + std::string(target) +
                             "`: every `<source>` was dropped and the `<img>` has no fallback",
                   picture.span, "keep a decodable source or add a fallback `<img src alt />`");
        return;
    }
    // `picture` is an approximated row (issue #1212): one warning per element that lowers.
    sink.report("TESSERA_JSX_HTML_APPROX", Severity::Warning,
                "`<picture>` is approximated: " + std::string(kPictureDeviation), picture.tag_span,
                "check the picture on each target; a plain `<img srcSet sizes>` has no such "
                "difference");
    for (const JsxNode* source : dropped) {
        warn_dropped_source(*source, sink, target);
    }
    // A single media-less source is exactly the flat `srcSet` shape: copy its `srcSet`/`sizes` onto
    // the `<img>`, which the existing `Image` lowering and codegen already accept.
    if (kept.size() == 1 && string_of(*kept.front(), "media") == nullptr &&
        string_of(*kept.front(), "type") == nullptr) {
        const std::string* src_set = string_of(*kept.front(), "srcSet");
        if (src_set != nullptr && !src_set->empty()) {
            if (!candidates_expr(*src_set, kept.front()->span)) {
                report_bad_srcset(*kept.front(), sink);
                JsxNode keep = std::move(*image);
                picture = std::move(keep);
                return;
            }
            if (!has_attribute(*image, "srcSet")) {
                image->attributes.push_back(
                    string_attribute("srcSet", *src_set, kept.front()->span));
            }
            if (const std::string* sizes = string_of(*kept.front(), "sizes");
                sizes != nullptr && !has_attribute(*image, "sizes")) {
                image->attributes.push_back(string_attribute("sizes", *sizes, kept.front()->span));
            }
            JsxNode keep = std::move(*image);
            picture = std::move(keep);
            return;
        }
    }
    // Otherwise build the structured `sources` array (ADR-092): one group per kept `<source>`, then
    // the `<img>` as the last group (its `src`/`srcSet` are the fallback). Any source this cannot
    // turn into a group (a dynamic attribute, a malformed `srcSet`) keeps the `<img>` with a
    // warning.
    if (kept.empty()) {
        JsxNode keep = std::move(*image);
        picture = std::move(keep);
        return;
    }
    auto array = std::make_unique<Expr>();
    array->kind = ExprKind::Array;
    array->span = picture.span;
    array->height = 3;
    for (const JsxNode* source : kept) {
        ExprPtr group = group_expr(*source, source->span);
        if (!group) {
            report_bad_srcset(*source, sink);
            JsxNode keep = std::move(*image);
            picture = std::move(keep);
            return;
        }
        array->operands.push_back(std::move(group));
    }
    // The `<img>` fallback is the last group, so a window that matches no `<source>` still paints
    // its `src` (`select_image_source` tries the first group with a match, then this one).
    if (ExprPtr fallback = fallback_group_expr(*image, image->span); fallback) {
        array->operands.push_back(std::move(fallback));
    }
    JsxAttribute sources_attr;
    sources_attr.name = "sources";
    sources_attr.name_span = picture.span;
    sources_attr.span = picture.span;
    sources_attr.kind = JsxAttrKind::Expression;
    sources_attr.expr = std::move(array);
    if (!has_attribute(*image, "sources")) {
        image->attributes.push_back(std::move(sources_attr));
    }
    JsxNode keep = std::move(*image);
    picture = std::move(keep);
}

} // namespace tessera::compiler::jsx::shim
