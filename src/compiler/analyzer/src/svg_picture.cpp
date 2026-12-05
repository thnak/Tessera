// SPDX-License-Identifier: MIT

// See svg_picture.hpp. The `<picture>` rewrite (docs/specs/jsx-intrinsics-v1/html-aliases.md
// section 5.1, issue #1299). Split from svg_rewrite.cpp, which owns the `<svg>`-to-`Path` folding
// and is at its size budget.

#include "svg_picture.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>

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

} // namespace

// `<picture>` folds to its `<img>` (the fallback every picture carries), carrying the sources'
// responsive candidates where the `Image` encoding can express them.
//
// One media-less `<source>` with a `srcSet`, over an `<img src>` fallback, is exactly the existing
// `srcSet` + `src` shape: the candidates become the `Image`'s `srcSet` (one priority group, all
// conditional on nothing) and the `<img src>` stays the last fallback. That is the common
// `<picture>` and it lowers with no new IR. Everything else -- a source `media` condition, a
// `type`, or several sources (which need one priority group each) -- needs the structured
// `Image sources={[...]}` prop (#1299), so those keep the `<img>` and the warning.
void convert_picture(JsxNode& picture, DiagnosticSink& sink) {
    JsxNode* image = nullptr;
    JsxNode* source = nullptr;
    bool more_than_one_group = false;
    for (JsxPtr& child : picture.children) {
        if (child->kind != JsxKind::Element) {
            continue;
        }
        if (child->tag == "img" && image == nullptr) {
            image = child.get();
        } else if (child->tag == "source") {
            if (source != nullptr) {
                more_than_one_group = true; // a second source is a second priority group
            } else {
                source = child.get();
            }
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
    // The one source that maps onto the flat `srcSet` form: no `media`, no `type`, and no second
    // source. Its `srcSet` and `sizes` move onto the `<img>`.
    std::string src_set;
    std::string sizes;
    bool foldable = source != nullptr && !more_than_one_group;
    if (foldable) {
        for (const JsxAttribute& attribute : source->attributes) {
            if (attribute.kind != JsxAttrKind::String) {
                foldable = false; // a dynamic value cannot be copied as a literal
                break;
            }
            if (attribute.name == "srcSet") {
                src_set = attribute.string_value;
            } else if (attribute.name == "sizes") {
                sizes = attribute.string_value;
            } else if (attribute.name == "media" || attribute.name == "type") {
                foldable = false; // a condition or a format needs a priority group
            } else {
                foldable = false; // an unknown source attribute: let the Image reject it
            }
        }
        foldable = foldable && !src_set.empty();
    }
    if (!foldable) {
        if (source != nullptr) {
            sink.report(kPictureCode, Severity::Warning,
                        "`<source>` selection by `media`, `type` or several sources is not "
                        "lowered yet; the `<img>` is used",
                        picture.span, "write the image you want as the `<img src>`");
        }
        JsxNode keep = std::move(*image);
        picture = std::move(keep);
        return;
    }
    // Copy the source's `srcSet`/`sizes` onto the `<img>` (the fallback), which is what the
    // existing `Image` lowering and codegen already accept. An explicit `srcSet` on the `<img>`
    // wins over the source's; an author who wrote both meant the `<img>`'s.
    if (!has_attribute(*image, "srcSet")) {
        image->attributes.push_back(string_attribute("srcSet", src_set, source->span));
    }
    if (!sizes.empty() && !has_attribute(*image, "sizes")) {
        image->attributes.push_back(string_attribute("sizes", sizes, source->span));
    }
    JsxNode keep = std::move(*image);
    picture = std::move(keep);
}

} // namespace tessera::compiler::jsx::shim
