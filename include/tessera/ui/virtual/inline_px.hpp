// SPDX-License-Identifier: MIT
#pragma once

#include "tessera/foundation/value/property_id.hpp"
#include "tessera/foundation/value/typed_value.hpp"
#include "tessera/ui/scene/node.hpp"

#include <array>
#include <cstddef>
#include <cstdio>
#include <string_view>

namespace tessera::ui::virtualization {

// Writes one `<n>px` pixel value as an inline-style declaration (ADR-085 slices 6/7b). A registered
// longhand goes through the typed setter, so no text is authored, parsed or borrowed and the node
// itself suppresses an unchanged rewrite; the `gap` shorthand (what a virtual list's gap uses)
// expands to its two typed longhands. An unregistered name keeps the borrowed-text fallback.
class InlinePx {
public:
    void apply(Node& node, std::string_view property, float px) noexcept {
        using style::ComputedValue;
        using style::PropertyId;
        if (property == "gap") {
            (void)node.set_inline_style(PropertyId::RowGap, ComputedValue::px(px));
            (void)node.set_inline_style(PropertyId::ColumnGap, ComputedValue::px(px));
            return;
        }
        if (const PropertyId id = style::property_id(property); id != PropertyId::Count) {
            (void)node.set_inline_style(id, ComputedValue::px(px));
            return;
        }
        std::array<char, kCapacity> text{};
        const int written =
            std::snprintf(text.data(), text.size(), "%.2fpx", static_cast<double>(px));
        if (written <= 0 || static_cast<std::size_t>(written) >= text.size()) {
            return;
        }
        const std::string_view next(text.data(), static_cast<std::size_t>(written));
        if (set_ && next == std::string_view(buffers_[current_].data(), lengths_[current_])) {
            return;
        }
        const std::size_t slot = set_ ? 1 - current_ : 0;
        buffers_[slot] = text;
        lengths_[slot] = next.size();
        current_ = slot;
        set_ = true;
        // The node borrows the text, so hand it the stable member buffer, not the local `text`
        // stack array (issue #1560).
        const std::string_view stored(buffers_[slot].data(), lengths_[slot]);
        (void)node.set_inline_style_text(property, stored);
    }

private:
    static constexpr std::size_t kCapacity = 32;
    std::array<std::array<char, kCapacity>, 2> buffers_{};
    std::array<std::size_t, 2> lengths_{};
    std::size_t current_ = 0;
    bool set_ = false;
};

} // namespace tessera::ui::virtualization
