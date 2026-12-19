// SPDX-License-Identifier: MIT
//
// The element-kind name table. The engine's own names are a fixed array found by length and first
// letter (no lock, no hash); any other name goes through a mutex-guarded table that never frees, so
// a returned view stays valid, and whose published prefix is read without the lock.

#include "tessera/foundation/value/string_op_counters.hpp"
#include "tessera/ui/scene/element_kind.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <deque>
#include <mutex>
#include <string>
#include <unordered_map>

namespace tessera::ui {

namespace {

constexpr std::array<std::string_view, kBuiltinElementKinds> kBuiltinNames = {
    "View",     "Text",          "Button",    "TextInput",   "TextArea",    "Image",
    "Path",     "Scroll",        "Spacer",    "VirtualList", "VirtualGrid", "ErrorBoundary",
    "Suspense", "CustomElement", "Component", "Slot",        "VirtualItem", "Canvas",
};

// The id of a builtin name, or 0. Candidates are narrowed by length then compared, so the common
// case (a literal handed to set_element_kind while a list row is built) costs a few compares.
ElementKind::Id builtin_id(std::string_view name) noexcept {
    for (std::size_t index = 0; index < kBuiltinNames.size(); ++index) {
        const std::string_view candidate = kBuiltinNames[index];
        if (candidate.size() == name.size() && candidate == name) {
            return static_cast<ElementKind::Id>(index + 1);
        }
    }
    return 0;
}

struct DynamicTable {
    std::mutex mutex;
    std::unordered_map<std::string_view, ElementKind::Id> index;
    std::deque<std::string> storage;
    std::array<std::string_view, ElementKind::kMaxDynamic> names{};
    std::atomic<std::size_t> count{0};
};

// Leaked on purpose: a node destroyed during static destruction still names its kind.
DynamicTable& table() {
    static DynamicTable* instance = new DynamicTable();
    return *instance;
}

} // namespace

ElementKind ElementKind::named(std::string_view name) {
    name = name.substr(0, std::min(name.size(), kMaxNameBytes));
    if (name.empty()) {
        return {};
    }
    if (const Id builtin = builtin_id(name); builtin != 0) {
        return ElementKind(builtin);
    }
    DynamicTable& dynamic = table();
    const std::lock_guard<std::mutex> lock(dynamic.mutex);
    if (const auto found = dynamic.index.find(name); found != dynamic.index.end()) {
        return ElementKind(found->second);
    }
    const std::size_t used = dynamic.count.load(std::memory_order_relaxed);
    if (used >= kMaxDynamic) {
        return {};
    }
    const std::string_view owned = dynamic.storage.emplace_back(name);
    tessera::ui::style::count_string_op(tessera::ui::style::StringOpKind::InternElementKind);
    tessera::ui::style::count_string_op(tessera::ui::style::StringOpKind::IdentifierString);
    const Id id = static_cast<Id>(kBuiltinElementKinds + 1 + used);
    dynamic.names[used] = owned;
    dynamic.index.emplace(owned, id);
    dynamic.count.store(used + 1, std::memory_order_release);
    return ElementKind(id);
}

std::string_view ElementKind::name() const noexcept {
    if (id_ == 0) {
        return {};
    }
    if (id_ <= kBuiltinElementKinds) {
        return kBuiltinNames[static_cast<std::size_t>(id_) - 1];
    }
    const std::size_t slot = static_cast<std::size_t>(id_) - kBuiltinElementKinds - 1;
    DynamicTable& dynamic = table();
    return slot < dynamic.count.load(std::memory_order_acquire) ? dynamic.names[slot]
                                                                : std::string_view{};
}

} // namespace tessera::ui
