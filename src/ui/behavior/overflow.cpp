// SPDX-License-Identifier: MIT

#include "tessera/ui/behavior/overflow.hpp"
#include "tessera/ui/layout/layout_read_model.hpp"
#include "tessera/ui/scene/node.hpp"

#include <optional>

namespace tessera::ui::behavior {
namespace {

// The manifest's option order: `reserved`, `gap`.
constexpr std::string_view kOptionNames[] = {"reserved", "gap"};

double option_number(const ArgsView& args, std::string_view name, double fallback) {
    const ArgValue* value = args.find(name, kOptionNames);
    if (value == nullptr || value->kind != ArgValue::Kind::Number) {
        return fallback;
    }
    return value->number;
}

} // namespace

void Overflow::attach(const Targets& targets, const Services& services, const ArgsView& args) {
    if (!targets.all_attached() || targets.nodes.empty()) {
        return;
    }
    target_ = targets.nodes.front();
    model_ = services.layout;
    reserved_ = option_number(args, "reserved", 0.0);
    gap_ = option_number(args, "gap", 0.0);
    measure();
}

void Overflow::update(const ArgsView& args) {
    if (target_ == nullptr) {
        return;
    }
    reserved_ = option_number(args, "reserved", 0.0);
    gap_ = option_number(args, "gap", 0.0);
    measure();
}

void Overflow::tick(double /*now_s*/) {
    // The host ticks behaviors after the frame's layout (the post-layout hook), which is the one
    // moment the read model holds the new boxes: re-measure there, as `Intersection` and
    // `ElementSize` do, so a resize re-splits without waiting for an input dispatch. The options
    // are unchanged, so `reserved_`/`gap_` stand; an unchanged answer costs one walk.
    measure();
}

void Overflow::detach() {
    target_ = nullptr;
    model_ = nullptr;
    reserved_ = 0.0;
    gap_ = 0.0;
    outputs_ = {};
}

std::span<const OutputValue> Overflow::outputs() const {
    return outputs_;
}

void Overflow::measure() {
    outputs_[0].kind = OutputValue::Kind::Number;
    outputs_[1].kind = OutputValue::Kind::Bool;
    if (target_ == nullptr || model_ == nullptr) {
        // No measurement available: report that nothing fits rather than claiming everything does.
        // A component that renders `count` items then renders none, which is the safe direction for
        // a first frame (the same rule `size_class_for` applies to an unmeasured width).
        outputs_[0].number = 0.0;
        outputs_[1].boolean = true;
        return;
    }
    const std::optional<layout::LayoutInfo> own = model_->find(*target_);
    if (!own.has_value()) {
        outputs_[0].number = 0.0;
        outputs_[1].boolean = true;
        return;
    }
    // The width the items may use: the target's content box minus the reserved trailing slot.
    const double available = static_cast<double>(own->content_box.width) - reserved_;
    double used = 0.0;
    std::size_t count = 0;
    std::size_t total = 0;
    for (const auto& child : target_->children()) {
        ++total;
        // A component host (`display: contents`, as `MenuItem` and `SelectOption` use) is a
        // zero-width wrapper: its sole child root is the item the layout actually sized.
        // Resolve through it so a row of library components measures its items, not their
        // hosts. An unmeasured item stops the walk below either way.
        const Node* item = child.get();
        if (item->children().size() == 1) {
            const Node* only = item->children().front().get();
            const std::optional<layout::LayoutInfo> host_box = model_->find(*item);
            const std::optional<layout::LayoutInfo> only_box = model_->find(*only);
            if (only_box.has_value() &&
                (!host_box.has_value() || host_box->border_box.width == 0.0f)) {
                item = only;
            }
        }
        const std::optional<layout::LayoutInfo> box = model_->find(*item);
        if (!box.has_value()) {
            // A child the last pass did not measure (added since) cannot be counted: counting it
            // would claim a width nobody measured.
            break;
        }
        const double width = static_cast<double>(box->border_box.width);
        const double next = used + (count == 0 ? 0.0 : gap_) + width;
        if (next > available) {
            break;
        }
        used = next;
        ++count;
    }
    outputs_[0].number = static_cast<double>(count);
    outputs_[1].boolean = count < total;
}

std::unique_ptr<Behavior> create_overflow() {
    return std::make_unique<Overflow>();
}

} // namespace tessera::ui::behavior
