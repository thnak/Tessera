// SPDX-License-Identifier: MIT

#include "tessera/ui/behavior/window_event.hpp"

#include <string_view>

namespace tessera::ui::behavior {
namespace {

// The manifest's option order: `name`, `onEvent`.
constexpr std::string_view kOptionNames[] = {"name", "onEvent"};

} // namespace

bool WindowEvent::parse_name(std::string_view name, WindowEventKind& out) {
    if (name == "resize") {
        out = WindowEventKind::Resize;
        return true;
    }
    if (name == "focus") {
        out = WindowEventKind::Focus;
        return true;
    }
    if (name == "blur") {
        out = WindowEventKind::Blur;
        return true;
    }
    return false;
}

void WindowEvent::attach(const Targets& targets, const Services& services, const ArgsView& args) {
    (void)targets;  // a window event belongs to the window, not to an element
    (void)services; // the host reports it through the component's dispatch
    attached_ = true;
    apply(args);
}

void WindowEvent::update(const ArgsView& args) {
    if (attached_) {
        apply(args);
    }
}

void WindowEvent::detach() {
    attached_ = false;
    listening_ = false;
    handler_ = 0;
}

std::span<const OutputValue> WindowEvent::outputs() const {
    return {};
}

std::uint32_t WindowEvent::handler_for_binding(std::uint32_t fired) const {
    if (!attached_ || !listening_ || fired != window_event_binding(kind_)) {
        return 0;
    }
    return handler_;
}

void WindowEvent::apply(const ArgsView& args) {
    const ArgValue* name = args.find("name", kOptionNames);
    const ArgValue* handler = args.find("onEvent", kOptionNames);
    listening_ =
        name != nullptr && name->kind == ArgValue::Kind::String && parse_name(name->text, kind_);
    handler_ =
        handler != nullptr && handler->kind == ArgValue::Kind::Handler ? handler->handler : 0;
}

std::unique_ptr<Behavior> create_window_event() {
    return std::make_unique<WindowEvent>();
}

} // namespace tessera::ui::behavior
