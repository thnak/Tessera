// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/behavior/behavior.hpp"

#include <cstdint>
#include <span>
#include <string_view>

// `window_event` (ADR-110, issue #1527): `useWindowEvent(name, handler)` runs a handler when the
// window resizes, gains focus or loses it, the substitute of `window.addEventListener`.
//
// **Why it registers nothing.** A window event is not an input binding, so it does not go through
// the router's accelerator table. The host (`HostBehaviorBinding`, the `TestApp` kit) reports a
// notice by calling the component's dispatch with a reserved binding id,
// `window_event_binding(kind)`, from a range the router never allocates; this behavior answers
// `handler_for_binding` for the id of the one event it listens to. Mounting and unmounting is
// therefore the whole subscription: no handle exists and none can leak.
// **Why a closed name list.** The manifest types `name` as a literal union, so a misspelled event
// is a compile-time error; an unknown name at run time (a hand-built option) listens to nothing.
namespace tessera::ui::behavior {

enum class WindowEventKind : std::uint8_t {
    Resize = 1,
    Focus = 2,
    Blur = 3,
};

// The binding ids a host dispatches. Router ids count up from 1, so this range cannot collide.
inline constexpr std::uint32_t kWindowEventBindingBase = 0xFFFF0000U;

[[nodiscard]] constexpr std::uint32_t window_event_binding(WindowEventKind kind) {
    return kWindowEventBindingBase + static_cast<std::uint32_t>(kind);
}

class WindowEvent final : public Behavior {
public:
    WindowEvent() = default;

    void attach(const Targets& targets, const Services& services, const ArgsView& args) override;
    void update(const ArgsView& args) override;
    void detach() override;
    [[nodiscard]] std::span<const OutputValue> outputs() const override;
    [[nodiscard]] std::uint32_t handler_for_binding(std::uint32_t fired) const override;

    // The event a name spells (`"resize"`, `"focus"`, `"blur"`), or false for anything else.
    [[nodiscard]] static bool parse_name(std::string_view name, WindowEventKind& out);

private:
    void apply(const ArgsView& args);

    bool attached_ = false;
    WindowEventKind kind_ = WindowEventKind::Resize;
    bool listening_ = false;
    std::uint32_t handler_ = 0;
};

// The factory this behavior's generated hook attaches (issue #1559): one symbol per
// behavior, so generated code that uses this behavior links only this behavior.
[[nodiscard]] std::unique_ptr<Behavior> create_window_event();

} // namespace tessera::ui::behavior
