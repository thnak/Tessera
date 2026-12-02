// SPDX-License-Identifier: MIT
#pragma once

#include "tessera/ui/scene/node.hpp"

#include <array>
#include <cstddef>
#include <cstdio>
#include <string_view>

namespace tessera::ui::virtualization {

// Writes one `<n>px` inline-style declaration on a node. A node borrows the declaration's value
// view (it never copies it), so the text must outlive the write and must not change under the
// view: this keeps two fixed buffers and alternates, so the previous view stays valid until the
// node has been given the new one. An unchanged value writes nothing and marks nothing dirty.
class InlinePx {
public:
    void apply(Node& node, std::string_view property, float px) noexcept {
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
        (void)node.set_inline_style(property,
                                    std::string_view(buffers_[slot].data(), lengths_[slot]));
    }

private:
    static constexpr std::size_t kCapacity = 32;
    std::array<std::array<char, kCapacity>, 2> buffers_{};
    std::array<std::size_t, 2> lengths_{};
    std::size_t current_ = 0;
    bool set_ = false;
};

} // namespace tessera::ui::virtualization
