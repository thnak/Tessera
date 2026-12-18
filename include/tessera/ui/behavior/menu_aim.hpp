// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/behavior/behavior.hpp"
#include "tessera/ui/behavior/menu_aim_geometry.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

// `menu_aim` (issue #1890, docs/specs/use-menu-aim-v1.md): hover intent for a menu submenu or a
// hover card. The hook takes the anchor (the row/trigger the pointer starts from) and the panel
// (the open submenu/card) and reports whether the pointer is aiming at the panel.
//
// The geometry and the state machine are native: a triangle from the pointer sample that opened or
// last touched the anchor to the two near corners of the panel (no square root), tested with a
// cross product. Outputs, in manifest order:
//
//   hovered  the pointer is over the anchor subtree
//   aiming   the panel is active and the pointer is over the anchor, over the panel, or inside
//            the aim triangle (keep the panel open; ignore sibling hovers)
//   leaving  the panel is active and the pointer has left the aim region (switch immediately)
//   idle     the pointer has rested inside the triangle (not on the anchor or panel) for at least
//            `idleMs` on the runtime clock; the component yields so the menu cannot stay stuck
//   blocked  the pointer is inside the aim triangle of another active sibling panel in the same
//            list (anchor parent) from the host's `MenuAimArbiter`; a closed item ignores hover
//            while true
//
// **Why the deadline is requested from the host.** `tick` alone only runs while a frame runs; an
// idle scene would never advance the idle threshold. The behavior calls `Services::deadline` with
// the absolute instant the idle threshold expires, so the host parks until it and wakes to tick
// the behaviors. No TSX timer exists.
namespace tessera::ui::behavior {

class MenuAim final : public Behavior {
public:
    // The manifest's output order: hovered, aiming, leaving, idle, blocked.
    static constexpr std::size_t kOutputCount = 5;
    static constexpr double kDefaultIdleMs = 150.0;

    MenuAim() = default;

    void attach(const Targets& targets, const Services& services, const ArgsView& args) override;
    void update(const ArgsView& args) override;
    void tick(double now_s) override;
    void detach() override;
    [[nodiscard]] std::span<const OutputValue> outputs() const override;

    [[nodiscard]] const Node* anchor() const {
        return anchor_;
    }
    [[nodiscard]] const Node* panel() const {
        return panel_;
    }
    [[nodiscard]] double idle_ms() const {
        return idle_ms_;
    }
    // The absolute runtime-clock instant the idle threshold expires, or infinity when none is
    // armed. Exposed so a test can assert what the deadline sink was asked for.
    [[nodiscard]] double next_deadline_s() const {
        return deadline_s_;
    }

private:
    void read_options(const ArgsView& args);
    void recompute(bool fresh_active);
    void reset_tracking();
    void request_deadline(double at_s);
    void set_outputs(bool hovered, bool aiming, bool leaving, bool idle, bool blocked);

    Node* anchor_ = nullptr;
    Node* panel_ = nullptr;
    InputRouter* router_ = nullptr;
    MenuAimArbiter* arbiter_ = nullptr;
    bool arbiter_registered_ = false;
    Services::DeadlineSink deadline_{};
    bool attached_ = false;
    bool active_ = false;
    double idle_ms_ = kDefaultIdleMs;
    // The geometry state: the apex is the pointer sample that opened the panel or last rested on
    // the anchor; the triangle is rebuilt from the live panel rect every refresh.
    bool has_apex_ = false;
    AimPoint apex_{};
    std::uint64_t apex_sequence_ = 0;
    // The pointer sample the behavior last evaluated (so a stale sample is not a pointer move).
    bool has_sample_ = false;
    std::uint64_t sample_sequence_ = 0;
    AimPoint sample_{};
    double sample_timestamp_s_ = 0.0;
    // Idle tracking: the sample instant at which the pointer became idle inside the triangle.
    bool idle_tracking_ = false;
    bool idle_reached_ = false;
    double idle_since_s_ = 0.0;
    std::uint64_t tracked_sequence_ = 0;
    double deadline_s_ = 0.0;
    std::array<OutputValue, kOutputCount> outputs_{};
};

// The factory this behavior's generated hook attaches: one symbol per behavior, so generated code
// that uses this behavior links only this behavior (issue #1559).
[[nodiscard]] std::unique_ptr<Behavior> create_menu_aim();

} // namespace tessera::ui::behavior
