// SPDX-License-Identifier: MIT
//
// `NodeMetadata` aria storage (split out of `node_metadata.cpp`, which is at its source-size
// budget): the bounded borrowed pairs, with the process-wide aria-modal count kept in step.

#include "tessera/ui/scene/node_metadata.hpp"
#include "tessera/ui/scene/structure_epoch.hpp"

#include <algorithm>
#include <string_view>

namespace tessera::ui {
namespace {

// A template so it can name the (private) table type without befriending a free function.
template<typename Table> bool aria_holds_modal_name(const Table& table) {
    for (std::size_t i = 0; i < table.count; ++i) {
        if (aria_key_from_name(table.items[i].name) == AriaKey::Modal) {
            return true;
        }
    }
    return false;
}

std::string_view bounded_aria_view(std::string_view text, std::size_t max_bytes) {
    return text.substr(0, std::min(text.size(), max_bytes));
}

} // namespace

bool NodeMetadata::set_aria_entry(AriaKey key, std::string_view bounded_name,
                                  std::string_view bounded_value) {
    if (!aria_) {
        aria_ = std::make_unique<AriaTable>();
    }
    for (std::size_t i = 0; i < aria_->count; ++i) {
        if (aria_->items[i].name == bounded_name) {
            aria_->items[i].value = bounded_value;
            aria_state_.update(key, bounded_value);
            return true;
        }
    }
    if (aria_->count == kMaxAriaPairs) {
        return false;
    }
    aria_->items[aria_->count++] = AriaAttribute{bounded_name, bounded_value};
    aria_state_.update(key, bounded_value);
    if (key == AriaKey::Modal) {
        note_aria_modal_change(true);
    }
    return true;
}

bool NodeMetadata::set_aria(std::string_view name, std::string_view value) {
    const std::string_view bounded_name = bounded_aria_view(name, kMaxAriaNameBytes);
    if (bounded_name.empty()) {
        return false;
    }
    const AriaKey key = aria_key_from_name(bounded_name);
    const std::string_view bounded_value =
        bounded_aria_view(value, key == AriaKey::Href ? kMaxAriaHrefBytes : kMaxAriaValueBytes);
    return set_aria_entry(key, bounded_name, bounded_value);
}

bool NodeMetadata::set_aria(AriaKey key, std::string_view value) {
    const std::string_view name = aria_key_name(key);
    if (name.empty()) {
        return false;
    }
    const std::string_view bounded_value =
        bounded_aria_view(value, key == AriaKey::Href ? kMaxAriaHrefBytes : kMaxAriaValueBytes);
    return set_aria_entry(key, name, bounded_value);
}

bool NodeMetadata::remove_aria(AriaKey key) {
    const std::string_view name = aria_key_name(key);
    return !name.empty() && remove_aria(name);
}

bool NodeMetadata::remove_aria(std::string_view name) {
    if (!aria_) {
        return false;
    }
    for (std::size_t i = 0; i < aria_->count; ++i) {
        if (aria_->items[i].name != name) {
            continue;
        }
        const AriaKey key = aria_key_from_name(aria_->items[i].name);
        for (std::size_t j = i + 1; j < aria_->count; ++j) {
            aria_->items[j - 1] = aria_->items[j];
        }
        --aria_->count;
        aria_->items[aria_->count] = AriaAttribute{};
        aria_state_.clear(key);
        if (key == AriaKey::Modal) {
            note_aria_modal_change(false);
        }
        return true;
    }
    return false;
}

void NodeMetadata::clear_aria() {
    if (aria_) {
        if (aria_holds_modal_name(*aria_)) {
            note_aria_modal_change(false);
        }
        aria_->count = 0;
    }
    aria_state_.reset();
}
} // namespace tessera::ui
