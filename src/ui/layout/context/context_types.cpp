// SPDX-License-Identifier: MIT

#include "context/context_types.hpp"

#include <optional>

namespace tessera::ui::layout::ctx {

namespace {

// Writes one axis of the key.
void normalize_axis(const std::optional<float>& known, const AvailableSpace& avail,
                    float& known_out, float& avail_out, bool& has_known,
                    AvailableSpace::Kind& kind_out) noexcept {
    if (known.has_value()) {
        has_known = true;
        known_out = *known;
        kind_out = AvailableSpace::Kind::MaxContent;
        avail_out = 0.0f;
        return;
    }
    has_known = false;
    known_out = 0.0f;
    kind_out = avail.kind;
    avail_out = avail.kind == AvailableSpace::Kind::Definite ? avail.value : 0.0f;
}

} // namespace

ContextKey make_key(const ContextInput& input) noexcept {
    ContextKey key;
    normalize_axis(input.known.width, input.avail.width, key.known_width, key.avail_width,
                   key.has_known_width, key.width_kind);
    normalize_axis(input.known.height, input.avail.height, key.known_height, key.avail_height,
                   key.has_known_height, key.height_kind);
    if (key.has_known_height && input.content_height) {
        key.avail_height = 1.0f;
    }
    return key;
}

} // namespace tessera::ui::layout::ctx
