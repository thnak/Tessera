// SPDX-License-Identifier: MIT

#include "tessera/ui/behavior/menu_aim_arbiter.hpp"
#include "tessera/ui/scene/node.hpp"

namespace tessera::ui::behavior {

MenuAimArbiter::Entry* MenuAimArbiter::find(const void* owner) {
    for (std::size_t i = 0; i < count_; ++i) {
        if (entries_[i].owner == owner) {
            return &entries_[i];
        }
    }
    return nullptr;
}

const MenuAimArbiter::Entry* MenuAimArbiter::find(const void* owner) const {
    for (std::size_t i = 0; i < count_; ++i) {
        if (entries_[i].owner == owner) {
            return &entries_[i];
        }
    }
    return nullptr;
}

bool MenuAimArbiter::register_owner(const void* owner, const Node* anchor, const Node* panel) {
    if (owner == nullptr || anchor == nullptr || panel == nullptr) {
        return false;
    }
    if (Entry* existing = find(owner); existing != nullptr) {
        existing->anchor = anchor;
        existing->panel = panel;
        return true;
    }
    if (count_ >= kCapacity) {
        return false;
    }
    Entry& entry = entries_[count_++];
    entry = Entry{};
    entry.owner = owner;
    entry.anchor = anchor;
    entry.panel = panel;
    return true;
}

void MenuAimArbiter::unregister(const void* owner) {
    for (std::size_t i = 0; i < count_; ++i) {
        if (entries_[i].owner != owner) {
            continue;
        }
        for (std::size_t j = i + 1; j < count_; ++j) {
            entries_[j - 1] = entries_[j];
        }
        --count_;
        entries_[count_] = Entry{};
        return;
    }
}

void MenuAimArbiter::update(const void* owner, bool active, bool has_apex, AimPoint apex) {
    Entry* entry = find(owner);
    if (entry == nullptr) {
        return;
    }
    entry->active = active;
    entry->has_apex = has_apex;
    entry->apex = apex;
}

bool MenuAimArbiter::blocked(const void* owner, const Node* anchor, AimPoint point) const {
    if (anchor == nullptr) {
        return false;
    }
    const Node* group = anchor->parent();
    for (std::size_t i = 0; i < count_; ++i) {
        const Entry& entry = entries_[i];
        if (entry.owner == owner || !entry.active || entry.anchor == nullptr ||
            entry.panel == nullptr || entry.anchor->parent() != group) {
            continue;
        }
        const rhi::Rect panel = entry.panel->world_bounds();
        if (menu_aim_in_rect(point, panel)) {
            return true;
        }
        if (!entry.has_apex) {
            continue;
        }
        const AimTriangle triangle = menu_aim_triangle(entry.apex, panel);
        if (menu_aim_in_triangle(point, triangle)) {
            return true;
        }
    }
    return false;
}

} // namespace tessera::ui::behavior
