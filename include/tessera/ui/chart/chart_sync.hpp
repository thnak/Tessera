// SPDX-License-Identifier: MIT
//
// Synced charts and the brush chart (docs/design/chart-axes-composition.md section 6): shared
// selection state between two or more chart surfaces. A ChartSyncGroup holds the shared x window (a
// fraction of the full domain, so charts with different category counts still agree) and the shared
// cursor; each member keeps what it last saw. sync_chart connects a ChartInteraction to a group:
//
//  - a Brush chart (a small overview with the brush selection on) publishes its brush window and
//    follows the window other members publish;
//  - a View chart (the detail chart, zoom on) publishes its zoom window and follows the others.
//
// Both roles also share the pointer: moving over one chart puts the crosshair and tooltip on the
// others at the same fraction of their width. Pure state: no clock, no allocation per call after
// the members joined. The group does not own the charts; call sync_chart for each member after its
// input and once per frame.

#pragma once

#include "tessera/ui/chart/chart_viewport.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace tessera::ui::chart {

class ChartInteraction;

class ChartSyncGroup {
public:
    using Member = std::uint32_t;

    // Adds a member. Its first take sees the current window.
    [[nodiscard]] Member join();
    void leave(Member member) noexcept;
    [[nodiscard]] std::size_t members() const noexcept;

    // The shared window as fractions of the full domain, [0, 1] initially. A published window is
    // clamped into [0, 1] and must be non-empty; false when it is invalid or equal to the current
    // one. `who` has seen it (take_window does not return it to them).
    bool publish_window(Member who, ChartWindow fraction);
    // The window another member published since `who` last published or took one.
    [[nodiscard]] std::optional<ChartWindow> take_window(Member who);
    [[nodiscard]] const ChartWindow& window() const noexcept {
        return window_;
    }
    [[nodiscard]] std::uint64_t version() const noexcept {
        return version_;
    }

    // The pointer of a member as a fraction of the plot width; nullopt clears it. Only the member
    // that set the cursor can clear it.
    void publish_cursor(Member who, std::optional<double> fraction);
    // The cursor another member holds, nullopt when none or when it is `who`'s own.
    [[nodiscard]] std::optional<double> cursor_for(Member who) const noexcept;

private:
    struct Slot {
        Member id = 0;
        std::uint64_t seen = 0;
        bool live = true;
    };
    [[nodiscard]] Slot* find(Member who) noexcept;

    std::vector<Slot> slots_;
    ChartWindow window_{0.0, 1.0};
    std::uint64_t version_ = 0;
    Member next_ = 1;
    std::optional<double> cursor_;
    Member cursor_owner_ = 0;
};

enum class ChartSyncRole : std::uint8_t {
    Brush, // the overview: its brush window is the shared window
    View,  // the detail chart: its zoom window is the shared window
};

struct ChartSyncResult {
    bool applied = false;   // the chart took a window from another member
    bool published = false; // the chart's own window changed and was published
    bool cursor = false;    // the chart's tooltip changed to follow another member's pointer
    [[nodiscard]] bool any() const noexcept {
        return applied || published || cursor;
    }
};

// One round for `interaction` as member `member` of `group`: it takes the window another member
// published, or publishes its own when that moved; and it follows or publishes the cursor.
ChartSyncResult sync_chart(ChartSyncGroup& group, ChartSyncGroup::Member member, ChartSyncRole role,
                           ChartInteraction& interaction, bool animate = true);

} // namespace tessera::ui::chart
