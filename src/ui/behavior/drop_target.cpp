// SPDX-License-Identifier: MIT

#include "drag_announcer.hpp"
#include "tessera/ui/behavior/drop_target.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"

#include <string_view>

namespace tessera::ui::behavior {
namespace {

// The manifest's option order.
constexpr std::string_view kOptionNames[] = {"group",       "disabled",   "accept",
                                             "onDrop",      "onFile",     "onFilesRejected",
                                             "onFileEnter", "onFileLeave"};

std::uint32_t handler_arg(const ArgsView& args, std::string_view name) {
    const ArgValue* const value = args.find(name, kOptionNames);
    return value != nullptr && value->kind == ArgValue::Kind::Handler ? value->handler : 0;
}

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
    target_.dropped = {};
    drop_handler_ = file_handler_ = rejected_handler_ = enter_handler_ = leave_handler_ = 0;
    outputs_ = {};
}

std::span<const OutputValue> DropTargetBehavior::outputs() const {
    return outputs_;
}

std::uint32_t DropTargetBehavior::file_of_binding(std::uint32_t fired) const {
    const auto count = static_cast<std::uint32_t>(target_.dropped.paths.size());
    const std::uint32_t first = target_.binding(DragEventKind::File);
    return fired >= first && fired - first < count ? fired - first : count;
}

std::uint32_t DropTargetBehavior::handler_for_binding(std::uint32_t fired) const {
    if (target_.session == nullptr) {
        return 0;
    }
    if (fired == target_.binding(DragEventKind::Drop)) {
        return drop_handler_;
    }
    if (fired == target_.binding(DragEventKind::FileEnter)) {
        return enter_handler_;
    }
    if (fired == target_.binding(DragEventKind::FileLeave)) {
        return leave_handler_;
    }
    if (fired == target_.binding(DragEventKind::FilesRejected)) {
        return rejected_handler_;
    }
    return file_of_binding(fired) < target_.dropped.paths.size() ? file_handler_ : 0;
}

CallbackPayload DropTargetBehavior::payload_for_binding(std::uint32_t fired) const {
    CallbackPayload payload;
    if (fired == target_.binding(DragEventKind::Drop)) {
        (void)payload.push_string(target_.drop_id);
        (void)payload.push_number(target_.drop_x);
        (void)payload.push_number(target_.drop_y);
    } else if (fired == target_.binding(DragEventKind::FilesRejected)) {
        (void)payload.push_number(target_.dropped.rejected);
    } else if (const std::uint32_t file = file_of_binding(fired);
               file < target_.dropped.paths.size()) {
        const std::string& path = target_.dropped.paths[file];
        (void)payload.push_string(path);
        (void)payload.push_string(dropped_file_name(path));
        (void)payload.push_number(file);
        (void)payload.push_number(static_cast<double>(target_.dropped.paths.size()));
    }
    return payload;
}

void DropTargetBehavior::apply(const ArgsView& args) {
    const ArgValue* const group = args.find("group", kOptionNames);
    const ArgValue* const disabled = args.find("disabled", kOptionNames);
    target_.group = group != nullptr ? std::string(group->text) : std::string();
    target_.disabled = disabled != nullptr && disabled->boolean;
    const ArgValue* const accept = args.find("accept", kOptionNames);
    target_.accept = accept != nullptr ? std::string(accept->text) : std::string();
    drop_handler_ = handler_arg(args, "onDrop");
    file_handler_ = handler_arg(args, "onFile");
    rejected_handler_ = handler_arg(args, "onFilesRejected");
    enter_handler_ = handler_arg(args, "onFileEnter");
    leave_handler_ = handler_arg(args, "onFileLeave");
    target_.accepts_files = file_handler_ != 0 || rejected_handler_ != 0;
}

std::unique_ptr<Behavior> create_drop_target() {
    return std::make_unique<DropTargetBehavior>();
}

} // namespace tessera::ui::behavior
