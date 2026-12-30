// SPDX-License-Identifier: MIT

#include "edit_grapheme.hpp"
#include "tessera/ui/text/secure_mask.hpp"

#include <algorithm>

namespace tessera::ui::text {
namespace {

// The end of the cluster starting at `offset`, always past it so a walk terminates.
std::size_t cluster_end(std::string_view text, std::size_t offset) {
    const auto next =
        static_cast<std::size_t>(edit_detail::next_cluster(text, static_cast<EditOffset>(offset)));
    return std::min(std::max(next, offset + 1), text.size());
}

} // namespace

std::string mask_secure_text(std::string_view text) {
    std::string masked;
    masked.reserve(text.size() * kSecureMaskGlyph.size());
    for (std::size_t at = 0; at < text.size(); at = cluster_end(text, at)) {
        masked.append(kSecureMaskGlyph);
    }
    return masked;
}

std::size_t masked_offset(std::string_view text, std::size_t offset) {
    std::size_t masked = 0;
    for (std::size_t at = 0; at < text.size(); at = cluster_end(text, at)) {
        if (cluster_end(text, at) > offset) {
            break;
        }
        masked += kSecureMaskGlyph.size();
    }
    return masked;
}

std::size_t unmasked_offset(std::string_view text, std::size_t masked) {
    std::size_t at = 0;
    for (std::size_t left = masked / kSecureMaskGlyph.size(); left > 0 && at < text.size();
         --left) {
        at = cluster_end(text, at);
    }
    return at;
}

} // namespace tessera::ui::text
