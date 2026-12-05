// SPDX-License-Identifier: MIT

// See svg_picture.hpp. The `<picture>` rewrite (docs/specs/jsx-intrinsics-v1/html-aliases.md
// section 5.1, issue #1299). Split from svg_rewrite.cpp, which owns the `<svg>`-to-`Path` folding
// and is at its size budget.

#include "svg_picture.hpp"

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
    if (url.empty() || url.find(':') != std::string_view::npos) {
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

// One `<source>` as a group `{ media?, sizes?, type?, candidates: [...] }` object, or null when its
// `srcSet` is missing or malformed.
ExprPtr group_expr(const JsxNode& source, Span span) {
    const std::string* src_set = string_of(source, "srcSet");
    if (src_set == nullptr || src_set->empty()) {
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
    auto candidates = std::make_unique<Expr>();
    candidates->kind = ExprKind::Array;
    candidates->span = span;
    candidates->height = 2;
    std::size_t begin = 0;
    const std::string_view list = *src_set;
    while (begin <= list.size()) {
        const std::size_t comma = list.find(',', begin);
        const std::size_t end = comma == std::string_view::npos ? list.size() : comma;
        const std::string_view entry = list.substr(begin, end - begin);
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
    object->properties.push_back(ObjectProperty{"candidates", false, span, std::move(candidates)});
    return object;
}

// The `<img>` fallback as the last group. Its `src` is the unconditional candidate; an explicit
// `srcSet` adds its candidates. The group carries the `<img>`'s own `sizes` when it has one. A
// missing `src` is fine: an empty group selects nothing and the chain skips it.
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
    // A single media-less source is exactly the flat `srcSet` shape: copy its `srcSet`/`sizes` onto
    // the `<img>`, which the existing `Image` lowering and codegen already accept.
    if (sources.size() == 1 && string_of(*sources.front(), "media") == nullptr &&
        string_of(*sources.front(), "type") == nullptr) {
        const std::string* src_set = string_of(*sources.front(), "srcSet");
        if (src_set != nullptr && !src_set->empty()) {
            if (!has_attribute(*image, "srcSet")) {
                image->attributes.push_back(
                    string_attribute("srcSet", *src_set, sources.front()->span));
            }
            if (const std::string* sizes = string_of(*sources.front(), "sizes");
                sizes != nullptr && !has_attribute(*image, "sizes")) {
                image->attributes.push_back(
                    string_attribute("sizes", *sizes, sources.front()->span));
            }
            JsxNode keep = std::move(*image);
            picture = std::move(keep);
            return;
        }
    }
    // Otherwise build the structured `sources` array (ADR-092): one group per `<source>`, then the
    // `<img>` as the last group (its `src`/`srcSet` are the fallback). Any source this cannot turn
    // into a group (a dynamic attribute, a malformed `srcSet`) keeps the `<img>` with a warning.
    if (sources.empty()) {
        JsxNode keep = std::move(*image);
        picture = std::move(keep);
        return;
    }
    auto array = std::make_unique<Expr>();
    array->kind = ExprKind::Array;
    array->span = picture.span;
    array->height = 3;
    for (const JsxNode* source : sources) {
        ExprPtr group = group_expr(*source, source->span);
        if (!group) {
            sink.report(kPictureCode, Severity::Warning,
                        "`<source>` has a dynamic or malformed `srcSet`; the `<img>` is used",
                        source->span, "write the `srcSet` as a comma list of `url x` or `url w`");
            JsxNode keep = std::move(*image);
            picture = std::move(keep);
            return;
        }
        array->operands.push_back(std::move(group));
    }
    // The `<img>` fallback is the last group, so a window that matches no `<source>` still paints
    // its `src` (`select_image_source` tries the first group with a match, then this one).
    array->operands.push_back(fallback_group_expr(*image, image->span));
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
