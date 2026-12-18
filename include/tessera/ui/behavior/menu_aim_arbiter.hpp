// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/behavior/menu_aim_geometry.hpp"

#include <array>
#include <cstddef>

namespace tessera::ui {
struct Node;
}

// The per-window coordination table for `useMenuAim` (issue #1890): one fixed-capacity registration
// per attached aim behavior, so a sibling item can ask whether the pointer is currently inside an
// open sibling panel's aim triangle. Fixed storage and a linear scan over at most kCapacity
// entries keep the pointer path allocation-free; the table lives with the host (the router
// services), so two scenes never share aim state.
namespace tessera::ui::behavior {

class MenuAimArbiter {
public:
    static constexpr std::size_t kCapacity = 16;

    // Registers `owner` for `anchor`/`panel`. Returns false when the table is full (the behavior
    // still works standalone, without sibling suppression). An existing owner replaces its entry.
    bool register_owner(const void* owner, const Node* anchor, const Node* panel);
    void unregister(const void* owner);

    // Records the owner's current active state and aim apex. `has_apex` false clears the triangle.
    void update(const void* owner, bool active, bool has_apex, AimPoint apex);

    // True when `point` lies inside the aim triangle (or inside the panel rect) of another active
    // entry that shares this anchor's list group (same parent node). The owner itself never blocks
    // itself.
    [[nodiscard]] bool blocked(const void* owner, const Node* anchor, AimPoint point) const;

private:
    struct Entry {
        const void* owner = nullptr;
        const Node* anchor = nullptr;
        const Node* panel = nullptr;
        AimPoint apex{};
        bool active = false;
        bool has_apex = false;
    };

    [[nodiscard]] Entry* find(const void* owner);
    [[nodiscard]] const Entry* find(const void* owner) const;

    std::array<Entry, kCapacity> entries_{};
    std::size_t count_ = 0;
};

} // namespace tessera::ui::behavior
