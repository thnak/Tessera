// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <string>
#include <string_view>

// What a `secure` text field shows in place of its value (docs/specs/text-editing-v1.md section 6):
// one bullet per grapheme cluster, the clusters the editor steps over. The painted text is the only
// copy paint, hit testing, accessibility and snapshots ever read, so the plaintext stays in the
// edit buffer. Offsets are UTF-8 bytes on both sides.
namespace tessera::ui::text {

inline constexpr std::string_view kSecureMaskGlyph = "\xE2\x80\xA2"; // U+2022 BULLET

[[nodiscard]] std::string mask_secure_text(std::string_view text);

// The offset in `mask_secure_text(text)` of the buffer offset `offset`. An offset inside a cluster
// maps to the start of that cluster's bullet; one past the end maps to the mask's end.
[[nodiscard]] std::size_t masked_offset(std::string_view text, std::size_t offset);

// The buffer offset of an offset in `mask_secure_text(text)`: the inverse on cluster boundaries.
[[nodiscard]] std::size_t unmasked_offset(std::string_view text, std::size_t masked);

} // namespace tessera::ui::text
