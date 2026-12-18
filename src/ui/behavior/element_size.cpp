// SPDX-License-Identifier: MIT

#include "tessera/ui/behavior/element_size.hpp"
#include "tessera/ui/layout/layout_read_model.hpp"
#include "tessera/ui/scene/node.hpp"

#include <optional>

namespace tessera::ui::behavior {

void ElementSize::attach(const Targets& targets, const Services& services, const ArgsView& args) {
    (void)args; // no options
    if (!targets.all_attached() || targets.nodes.empty()) {
        return;
    }
    target_ = targets.nodes.front();
    model_ = services.layout;
    measure();
}

void ElementSize::update(const ArgsView& args) {
    (void)args;
    measure();
}

void ElementSize::tick(double now_s) {
    (void)now_s;
    measure();
}

void ElementSize::detach() {
    target_ = nullptr;
    model_ = nullptr;
    outputs_ = {};
}

std::span<const OutputValue> ElementSize::outputs() const {
    return outputs_;
}

void ElementSize::measure() {
    outputs_[0].kind = OutputValue::Kind::Number;
    outputs_[1].kind = OutputValue::Kind::Number;
    outputs_[0].number = 0.0;
    outputs_[1].number = 0.0;
    if (target_ == nullptr || model_ == nullptr) {
        return;
    }
    const std::optional<layout::LayoutInfo> box = model_->find(*target_);
    if (!box.has_value()) {
        return;
    }
    outputs_[0].number = static_cast<double>(box->border_box.width);
    outputs_[1].number = static_cast<double>(box->border_box.height);
}

std::unique_ptr<Behavior> create_element_size() {
    return std::make_unique<ElementSize>();
}

} // namespace tessera::ui::behavior
