// SPDX-License-Identifier: MIT

#include "drag_announcer.hpp"
#include "tessera/ui/behavior/draggable.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"

#include <string_view>

namespace tessera::ui::behavior {
namespace {

// The manifest's option order.
constexpr std::string_view kOptionNames[] = {"id", "group", "disabled", "onDragStart", "onDragEnd"};

} // namespace

Draggable::~Draggable() {
    if (source_.session != nullptr) {
        source_.session->remove(source_);
    }
}

void Draggable::attach(const Targets& targets, const Services& services, const ArgsView& args) {
    detach();
    if (services.router == nullptr || targets.nodes.empty() || !targets.all_attached()) {
        return;
    }
    source_.node = targets.nodes.front();
    source_.node_id = source_.node->id();
    apply(args);
    // The keyboard path starts from focus, so a source is a Tab stop.
    if (!source_.node->focusable()) {
        source_.node->set_focusable(true);
        made_focusable_ = true;
    }
    services.router->drag().add(source_);
    sample();
    announce_drag_on(services.router->drag(), services.announcements);
}

void Draggable::update(const ArgsView& args) {
    if (source_.node != nullptr) {
        apply(args);
        sample();
    }
}

// The session moves `dragging` outside any call into the behavior, so the output is a sample taken
// here: `Instance::refresh` tells a change by comparing the outputs before and after this.
void Draggable::sample() {
    outputs_[0].kind = OutputValue::Kind::Bool;
    outputs_[0].boolean = source_.dragging;
}

void Draggable::detach() {
    if (source_.node == nullptr) {
        return;
    }
    if (source_.session != nullptr) {
        source_.session->remove(source_);
    }
    if (made_focusable_) {
        source_.node->set_focusable(false);
        made_focusable_ = false;
    }
    source_.node = nullptr;
    start_handler_ = 0;
    end_handler_ = 0;
    outputs_ = {};
}

std::span<const OutputValue> Draggable::outputs() const {
    return outputs_;
}

std::uint32_t Draggable::handler_for_binding(std::uint32_t fired) const {
    if (source_.session == nullptr) {
        return 0;
    }
    if (fired == source_.binding(DragEventKind::Start)) {
        return start_handler_;
    }
    return fired == source_.binding(DragEventKind::End) ? end_handler_ : 0;
}

CallbackPayload Draggable::payload_for_binding(std::uint32_t fired) const {
    CallbackPayload payload;
    (void)payload.push_string(source_.id);
    if (fired == source_.binding(DragEventKind::End)) {
        (void)payload.push_bool(source_.dropped);
    }
    return payload;
}

void Draggable::apply(const ArgsView& args) {
    const ArgValue* const id = args.find("id", kOptionNames);
    const ArgValue* const group = args.find("group", kOptionNames);
    const ArgValue* const disabled = args.find("disabled", kOptionNames);
    source_.id = id != nullptr ? std::string(id->text) : std::string();
    source_.group = group != nullptr ? std::string(group->text) : std::string();
    source_.disabled = disabled != nullptr && disabled->boolean;
    // An omitted callback is not in the list at all, so the two handlers are told apart by their
    // place only when both are written; the arg names travel with the IR, not with the values.
    start_handler_ = 0;
    end_handler_ = 0;
    const ArgValue* const start = args.find("onDragStart", kOptionNames);
    const ArgValue* const end = args.find("onDragEnd", kOptionNames);
    if (start != nullptr && start->kind == ArgValue::Kind::Handler) {
        start_handler_ = start->handler;
    }
    if (end != nullptr && end->kind == ArgValue::Kind::Handler) {
        end_handler_ = end->handler;
    }
}

std::unique_ptr<Behavior> create_draggable() {
    return std::make_unique<Draggable>();
}

} // namespace tessera::ui::behavior
