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
#include "transform_typed.hpp"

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

// The sampled value, else the declaration's parsed one (`none` clears the component). False when
// the declaration carries neither, which leaves the component as it was.
template<typename T>
bool take(std::optional<T>& component, const std::optional<T>* sampled,
          const style::ComputedValue& typed, style::AggregateKind kind) {
    if (sampled != nullptr && *sampled) {
        component = *sampled;
        return true;
    }
    if (const T* value = aggregate_of<T>(typed, kind)) {
        component = *value;
        return true;
    }
    if (typed.tag == style::ValueTag::InlineKeyword &&
        style::keyword_equals(style::symbols().name(style::Symbol{typed.payload}), "none")) {
        component.reset();
        return true;
    }
    return false;
}

// Copies the sampled value of one transform-family declaration into `basis`; false for any other
// property.
bool apply_component(TransformBasis& basis, const style::Declaration& declaration,
                     const style::TransformValue* sampled_transform,
                     const style::IndividualTransformValues* individual) {
    const style::ComputedValue& typed = declaration.typed;
    switch (style::property_id(declaration.property)) {
    case style::PropertyId::Transform:
        if (sampled_transform != nullptr) {
            basis.transform = *sampled_transform;
            return true;
        }
        return take<style::TransformValue>(basis.transform, nullptr, typed,
                                           style::AggregateKind::Transform);
    case style::PropertyId::TransformOrigin:
        return take<style::TransformOriginValue>(basis.origin, nullptr, typed,
                                                 style::AggregateKind::TransformOrigin);
    case style::PropertyId::Translate:
        return take(basis.translate, individual != nullptr ? &individual->translate : nullptr,
                    typed, style::AggregateKind::Translate);
    case style::PropertyId::Rotate:
        return take(basis.rotate, individual != nullptr ? &individual->rotate : nullptr, typed,
                    style::AggregateKind::Rotate);
    case style::PropertyId::Scale:
        return take(basis.scale, individual != nullptr ? &individual->scale : nullptr, typed,
                    style::AggregateKind::Scale);
    default:
        return false;
    }
}

template<typename T> const T* pointer_or_null(const std::optional<T>& value) {
    return value ? &*value : nullptr;
}

} // namespace

void record_transform_basis(TransformBases& bases, NodeId node, const style::ComputedStyle& style) {
    if (!animation::has_transform_values(style)) {
        if (!bases.empty()) {
            bases.erase(node);
        }
        return;
    }
    animation::read_transform_basis(style, bases[node]);
}

std::optional<rendering::rhi::Mat3>
sampled_transform_matrix(const std::vector<style::Declaration>& declarations,
                         const style::TransformValue* sampled_transform, TransformBasis& basis,
                         float width, float height,
                         const style::IndividualTransformValues* individual) {
    bool moved = false;
    for (const style::Declaration& declaration : declarations) {
        moved = apply_component(basis, declaration, sampled_transform, individual) || moved;
    }
    if (!moved) {
        return std::nullopt;
    }
    return style::compute_transform(pointer_or_null(basis.transform), pointer_or_null(basis.origin),
                                    pointer_or_null(basis.translate), pointer_or_null(basis.rotate),
                                    pointer_or_null(basis.scale), width, height);
}

} // namespace tessera::ui::frame
