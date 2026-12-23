// SPDX-License-Identifier: MIT

#include "glyph_page_format.hpp"
#include "tessera/ui/scale/render_scale.hpp"
#include "tessera/ui/text/glyph_page.hpp"

#include <bit>
#include <utility>

namespace tessera::ui::text {
namespace {

// Bounds-checked little-endian reads; a short read latches `ok` to false and yields zero.
struct Reader {
    std::span<const std::uint8_t> bytes;
    bool ok = true;

    std::span<const std::uint8_t> take(std::size_t count) {
        if (!ok || count > bytes.size()) {
            ok = false;
            return {};
        }
        const std::span<const std::uint8_t> out = bytes.first(count);
        bytes = bytes.subspan(count);
        return out;
    }

    template<typename T> T read() {
        const std::span<const std::uint8_t> raw = take(sizeof(T));
        std::uint64_t value = 0;
        for (std::size_t i = 0; i < raw.size(); ++i) {
            value |= static_cast<std::uint64_t>(raw[i]) << (8U * i);
        }
        return static_cast<T>(value);
    }
};

} // namespace

std::size_t seed_glyph_atlas(GlyphAtlas& atlas, std::span<const std::uint8_t> page,
                             float render_scale) {
    Reader reader{page};
    if (reader.read<std::uint32_t>() != detail::kGlyphPageMagic ||
        reader.read<std::uint32_t>() != detail::kGlyphPageVersion ||
        reader.read<std::uint32_t>() != freetype_version()) {
        return 0;
    }
    const auto faces = reader.read<std::uint8_t>();
    const auto sections = reader.read<std::uint8_t>();
    static_cast<void>(reader.read<std::uint16_t>());
    // A face that is not the one the page was built from must not take its glyph ids.
    std::vector<bool> face_matches(faces, false);
    for (std::size_t face = 0; face < faces; ++face) {
        const auto identity = reader.read<std::uint64_t>();
        face_matches[face] = face < atlas.face_count() &&
                             identity == atlas.face_identity(static_cast<std::uint16_t>(face));
    }
    const std::int32_t step = scale::render_scale_index(scale::quantize_render_scale(render_scale));

    std::size_t seeded = 0;
    for (std::size_t section = 0; reader.ok && section < sections; ++section) {
        const auto record_step = reader.read<std::uint8_t>();
        const auto hinting = static_cast<GlyphHinting>(reader.read<std::uint8_t>());
        const auto aa_mode = static_cast<GlyphAaMode>(reader.read<std::uint8_t>());
        static_cast<void>(reader.read<std::uint8_t>());
        const auto count = reader.read<std::uint32_t>();
        const bool wanted = static_cast<std::int32_t>(record_step) == step &&
                            hinting == atlas.hinting() && aa_mode == atlas.aa_mode();
        for (std::uint32_t record = 0; reader.ok && record < count; ++record) {
            GlyphAtlasKey key;
            key.face = reader.read<std::uint16_t>();
            key.pixel_size = reader.read<std::uint16_t>();
            key.glyph_index = reader.read<std::uint32_t>();
            key.x_subpixel = reader.read<std::uint8_t>();
            const auto flags = reader.read<std::uint8_t>();
            GlyphBitmap bitmap;
            bitmap.width = reader.read<std::uint16_t>();
            bitmap.height = reader.read<std::uint16_t>();
            bitmap.bearing_x = reader.read<std::int16_t>();
            bitmap.bearing_y = reader.read<std::int16_t>();
            bitmap.advance = std::bit_cast<float>(reader.read<std::uint32_t>());
            bitmap.color = (flags & detail::kGlyphPageColor) != 0;
            bitmap.aa_mode =
                (flags & detail::kGlyphPageLcd) != 0 ? GlyphAaMode::Lcd : GlyphAaMode::Grayscale;
            const std::size_t size =
                static_cast<std::size_t>(bitmap.width) * bitmap.height * (bitmap.color ? 4U : 1U);
            const std::span<const std::uint8_t> pixels = reader.take(size);
            if (!reader.ok || !wanted || key.face >= face_matches.size() ||
                !face_matches[key.face]) {
                continue;
            }
            auto& target = bitmap.color ? bitmap.rgba : bitmap.coverage;
            target.assign(pixels.begin(), pixels.end());
            seeded += atlas.insert_prerasterized(key, bitmap) ? 1U : 0U;
        }
    }
    return seeded;
}

} // namespace tessera::ui::text
