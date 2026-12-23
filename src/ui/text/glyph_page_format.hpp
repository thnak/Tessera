// SPDX-License-Identifier: MIT
//
// The glyph page byte layout, shared by the builder and the reader. Little-endian, unaligned:
//   header: magic u32, version u32, FreeType version u32, face count u8, section count u8, pad u16
//   faces:  identity u64 per face
//   section: scale step u8, hinting u8, AA mode u8, pad u8, record count u32, then the records
//   record: face u16, pixel size u16, glyph u32, x subpixel u8, flags u8, width u16, height u16,
//           bearing x i16, bearing y i16, advance f32, then the pixels (width * height bytes, or
//           four times that for a color glyph)

#pragma once

#include <cstdint>

namespace tessera::ui::text::detail {

inline constexpr std::uint32_t kGlyphPageMagic = 0x50475354U; // "TSGP"
inline constexpr std::uint32_t kGlyphPageVersion = 1;
inline constexpr std::uint8_t kGlyphPageColor = 1U << 0U;
inline constexpr std::uint8_t kGlyphPageLcd = 1U << 1U;

} // namespace tessera::ui::text::detail
