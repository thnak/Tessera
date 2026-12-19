// SPDX-License-Identifier: MIT

#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/behavior/intersection.hpp"
#include "tessera/ui/layout/layout_read_model.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <string_view>

namespace tessera::ui::behavior {
namespace {

// The manifest's option order: `threshold`.
constexpr std::string_view kOptionNames[] = {"threshold"};

struct Box {
    float left = 0;
    float top = 0;
    float right = 0;
    float bottom = 0;
};

Box to_box(const rhi::Rect& rect) {
    return {rect.x, rect.y, rect.x + rect.width, rect.y + rect.height};
}

bool clip_to(Box& box, const Box& clip) {
    box.left = std::max(box.left, clip.left);
    box.top = std::max(box.top, clip.top);
    box.right = std::min(box.right, clip.right);
    box.bottom = std::min(box.bottom, clip.bottom);
    return box.right > box.left && box.bottom > box.top;
}

} // namespace

void Intersection::attach(const Targets& targets, const Services& services, const ArgsView& args) {
    if (!targets.all_attached() || targets.nodes.empty()) {
        return;
    }
    target_ = targets.nodes.front();
    model_ = services.layout;
    read_options(args);
    measure();
}

void Intersection::update(const ArgsView& args) {
    read_options(args);
    measure();
}

void Intersection::tick(double now_s) {
    (void)now_s;
    measure();
}

void Intersection::detach() {
    target_ = nullptr;
    model_ = nullptr;
    threshold_ = 0.0;
    outputs_ = {};
}

std::span<const OutputValue> Intersection::outputs() const {
    return outputs_;
}

void Intersection::read_options(const ArgsView& args) {
    const ArgValue* threshold = args.find("threshold", kOptionNames);
    if (threshold != nullptr && threshold->kind == ArgValue::Kind::Number) {
        threshold_ = std::clamp(threshold->number, 0.0, 1.0);
    }
}

void Intersection::measure() {
    outputs_[0].kind = OutputValue::Kind::Bool;
    outputs_[0].boolean = false;
    outputs_[1].kind = OutputValue::Kind::Number;
    outputs_[1].number = 0.0;
    if (target_ == nullptr) {
        return;
    }
    if (model_ != nullptr && !model_->find(*target_).has_value()) {
        return; // not measured yet: nothing is known to be visible
    }
    const Box full = to_box(target_->world_bounds());
    const float area = (full.right - full.left) * (full.bottom - full.top);
    if (!(area > 0.0f)) {
        return;
    }
    Box visible = full;
    for (const Node* ancestor = target_->parent(); ancestor != nullptr;
         ancestor = ancestor->parent()) {
        if (!ancestor->scrollable_x() && !ancestor->scrollable_y()) {
            continue;
        }
        if (!clip_to(visible, to_box(ancestor->world_bounds()))) {
            return;
        }
    }
    const double ratio =
        static_cast<double>((visible.right - visible.left) * (visible.bottom - visible.top)) /
        static_cast<double>(area);
    outputs_[1].number = std::clamp(ratio, 0.0, 1.0);
    outputs_[0].boolean = outputs_[1].number > 0.0 && outputs_[1].number >= threshold_;
}

std::unique_ptr<Behavior> create_intersection() {
    return std::make_unique<Intersection>();
}

} // namespace tessera::ui::behavior
