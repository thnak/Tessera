// SPDX-License-Identifier: MIT

#include "drag_announcer.hpp"
#include "tessera/ui/behavior/drop_target.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"

#include <string_view>

namespace tessera::ui::behavior {
namespace {

// The manifest's option order.
constexpr std::string_view kOptionNames[] = {"group", "disabled", "onDrop"};

} // namespace

DropTargetBehavior::~DropTargetBehavior() {
    if (target_.session != nullptr) {
        target_.session->remove(target_);
    }
}

void DropTargetBehavior::attach(const Targets& targets, const Services& services,
                                const ArgsView& args) {
    detach();
    if (services.router == nullptr || targets.nodes.empty() || !targets.all_attached()) {
        return;
    }
    target_.node = targets.nodes.front();
    target_.node_id = target_.node->id();
    apply(args);
    services.router->drag().add(target_);
    sample();
    announce_drag_on(services.router->drag(), services.announcements);
}

void DropTargetBehavior::update(const ArgsView& args) {
    if (target_.node != nullptr) {
        apply(args);
        sample();
    }
}

// A sample, for the reason in draggable.cpp.
void DropTargetBehavior::sample() {
    outputs_[0].kind = OutputValue::Kind::Bool;
    outputs_[0].boolean = target_.over;
}

void DropTargetBehavior::detach() {
    if (target_.session != nullptr) {
        target_.session->remove(target_);
    }
    target_.node = nullptr;
    drop_handler_ = 0;
    outputs_ = {};
}

std::span<const OutputValue> DropTargetBehavior::outputs() const {
    return outputs_;
}

std::uint32_t DropTargetBehavior::handler_for_binding(std::uint32_t fired) const {
    return target_.session != nullptr && fired == target_.binding(DragEventKind::Drop)
               ? drop_handler_
               : 0;
}

CallbackPayload DropTargetBehavior::payload_for_binding(std::uint32_t /*fired*/) const {
    CallbackPayload payload;
    (void)payload.push_string(target_.drop_id);
    (void)payload.push_number(target_.drop_x);
    (void)payload.push_number(target_.drop_y);
    return payload;
}

void DropTargetBehavior::apply(const ArgsView& args) {
    const ArgValue* const group = args.find("group", kOptionNames);
    const ArgValue* const disabled = args.find("disabled", kOptionNames);
    const ArgValue* const drop = args.find("onDrop", kOptionNames);
    target_.group = group != nullptr ? std::string(group->text) : std::string();
    target_.disabled = disabled != nullptr && disabled->boolean;
    drop_handler_ = drop != nullptr && drop->kind == ArgValue::Kind::Handler ? drop->handler : 0;
}

std::unique_ptr<Behavior> create_drop_target() {
    return std::make_unique<DropTargetBehavior>();
}

} // namespace tessera::ui::behavior
