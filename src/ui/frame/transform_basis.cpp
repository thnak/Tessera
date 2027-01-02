// SPDX-License-Identifier: MIT
//
// The matrix of a transform-family sample: `transform`, `transform-origin` and the `translate`,
// `rotate` and `scale` longhands compose into one matrix, so a sampled component is combined with
// the static values of the ones that are not animating (CSS Transforms 2 section 5).

#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/style_value.hpp"
#include "tessera/foundation/value/symbol.hpp"
#include "tessera/foundation/value/typed_tables.hpp"
#include "tessera/ui/frame_interpolation.hpp"
#include "tessera/ui/style/transform/transform.hpp"
#include "tessera/ui/style/values/transform_parse.hpp"

namespace tessera::ui::frame {
namespace {

template<typename T>
const T* aggregate_of(const style::ComputedValue& typed, style::AggregateKind kind) {
    if (typed.tag != style::ValueTag::InlineRef) {
        return nullptr;
    }
    const style::AggregateTable::Entry& entry =
        style::inline_typed_tables().aggregates.at(typed.payload);
    return entry.kind == kind ? std::get_if<T>(&entry.value) : nullptr;
}

// Copies the sampled value of one transform-family declaration into `basis`; false for any other
// property. A value that does not parse leaves the component as it was.
bool apply_component(TransformBasis& basis, const style::Declaration& declaration,
                     const style::TransformValue* sampled_transform) {
    const bool none = declaration.value == "none";
    switch (style::property_id(declaration.property)) {
    case style::PropertyId::Transform:
        if (sampled_transform != nullptr) {
            basis.transform = *sampled_transform;
            return true;
        }
        if (const auto* typed = aggregate_of<style::TransformValue>(
                declaration.typed, style::AggregateKind::Transform)) {
            basis.transform = *typed;
            return true;
        }
        if (none ||
            (declaration.typed.tag == style::ValueTag::InlineKeyword &&
             style::keyword_equals(style::symbols().name(style::Symbol{declaration.typed.payload}),
                                   "none"))) {
            basis.transform.reset();
            return true;
        }
        return false;
    case style::PropertyId::TransformOrigin:
        if (const auto* typed = aggregate_of<style::TransformOriginValue>(
                declaration.typed, style::AggregateKind::TransformOrigin)) {
            basis.origin = *typed;
            return true;
        }
        return false;
    case style::PropertyId::Translate:
        if (const auto value = style::parse_translate_value(declaration.value, false);
            value || none) {
            basis.translate = value;
            return true;
        }
        return false;
    case style::PropertyId::Rotate:
        if (const auto value = style::parse_rotate_value(declaration.value); value || none) {
            basis.rotate = value;
            return true;
        }
        return false;
    case style::PropertyId::Scale:
        if (const auto value = style::parse_scale_value(declaration.value); value || none) {
            basis.scale = value;
            return true;
        }
        return false;
    default:
        return false;
    }
}

template<typename T> const T* pointer_or_null(const std::optional<T>& value) {
    return value ? &*value : nullptr;
}

} // namespace

void record_transform_basis(TransformBases& bases, NodeId node, const style::ComputedStyle& style) {
    // Presence first: most nodes have none, and a lookup that finds nothing must cost nothing.
    const auto present = [&style](style::PropertyId id) { return style.contains(id); };
    if (!present(style::PropertyId::Transform) && !present(style::PropertyId::TransformOrigin) &&
        !present(style::PropertyId::Translate) && !present(style::PropertyId::Rotate) &&
        !present(style::PropertyId::Scale)) {
        if (!bases.empty()) {
            bases.erase(node);
        }
        return;
    }
    const auto transform = style.find(style::PropertyId::Transform);
    const auto origin = style.find(style::PropertyId::TransformOrigin);
    const auto translate = style.find(style::PropertyId::Translate);
    const auto rotate = style.find(style::PropertyId::Rotate);
    const auto scale = style.find(style::PropertyId::Scale);
    TransformBasis& basis = bases[node];
    basis = {};
    if (transform != nullptr) {
        basis.transform = style::parse_transform_value(*transform, false);
    }
    if (origin != nullptr) {
        basis.origin = style::parse_transform_origin_value(*origin, false);
    }
    if (translate != nullptr) {
        basis.translate = style::parse_translate_value(*translate, false);
    }
    if (rotate != nullptr) {
        basis.rotate = style::parse_rotate_value(*rotate);
    }
    if (scale != nullptr) {
        basis.scale = style::parse_scale_value(*scale);
    }
}

std::optional<rendering::rhi::Mat3>
sampled_transform_matrix(const std::vector<style::Declaration>& declarations,
                         const style::TransformValue* sampled_transform, TransformBasis& basis,
                         float width, float height) {
    bool moved = false;
    for (const style::Declaration& declaration : declarations) {
        moved = apply_component(basis, declaration, sampled_transform) || moved;
    }
    if (!moved) {
        return std::nullopt;
    }
    return style::compute_transform(pointer_or_null(basis.transform), pointer_or_null(basis.origin),
                                    pointer_or_null(basis.translate), pointer_or_null(basis.rotate),
                                    pointer_or_null(basis.scale), width, height);
}

} // namespace tessera::ui::frame
