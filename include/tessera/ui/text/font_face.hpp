// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::text {

enum class FontErrorCode : std::uint8_t {
    file_not_found,
    file_too_large, // the file is over kMaxFontBytes, or does not fit FT_Long
    invalid_font,
    not_scalable,
    index_out_of_range,
};

// The largest font file `load_from_file` will read. A font is an asset a build ships, not user
// data: every pinned face is well under this, and the cap keeps a mistyped path to a huge file (or
// a special file such as `/dev/zero`) from allocating without bound. A non-regular file (FIFO,
// device, directory) is refused regardless of size, since reading it would block or never end.
inline constexpr std::size_t kMaxFontBytes = 128U * 1024U * 1024U;

struct FontError {
    FontErrorCode code = FontErrorCode::invalid_font;
    std::string message;
};

// Design-unit metrics from the font file. They are independent of the requested pixel size;
// FreeTypeFontMetricsProvider scales them for layout.
struct FontFaceMetrics {
    std::uint16_t units_per_em = 0;
    std::int16_t ascender = 0;
    std::int16_t descender = 0;
    std::int16_t height = 0;
};

namespace detail {
struct FontFaceState;
}

// The FreeType library this build rasterizes with, as major << 16 | minor << 8 | patch.
[[nodiscard]] std::uint32_t freetype_version() noexcept;

// A loaded, immutable font face. Copies share the underlying FreeType state; a face is safe to
// hand to several consumers but is not safe to use from several threads at once.
class FontFace {
public:
    [[nodiscard]] static std::expected<FontFace, FontError>
    load_from_file(std::string_view path, std::uint32_t face_index = 0);

    [[nodiscard]] static std::expected<FontFace, FontError>
    load_from_memory(std::span<const std::uint8_t> data, std::uint32_t face_index = 0);

    FontFace() = default;
    FontFace(const FontFace&) = default;
    FontFace(FontFace&&) noexcept = default;
    FontFace& operator=(const FontFace&) = default;
    FontFace& operator=(FontFace&&) noexcept = default;
    ~FontFace() = default;

    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] explicit operator bool() const noexcept {
        return valid();
    }

    // Metrics are in font design units; callers scale by pixel_size / units_per_em.
    [[nodiscard]] FontFaceMetrics design_metrics() const noexcept;
    [[nodiscard]] std::uint32_t face_count() const noexcept;
    [[nodiscard]] bool has_glyph(char32_t codepoint) const noexcept;
    [[nodiscard]] std::string family_name() const;
    // True when every glyph advances by the same width; generic `monospace` picks such a face.
    [[nodiscard]] bool fixed_pitch() const noexcept;
    // The CSS weight (1..1000) this face is: the OS/2 `usWeightClass` when the font has one, else
    // 700 for a face flagged bold and 400 otherwise. Used to pick a face for a `font-weight`.
    [[nodiscard]] int weight() const noexcept;

    // A second face over the same bytes with its own FreeType library, so a worker thread can
    // rasterize while the original keeps serving the UI thread. It reads only the immutable bytes,
    // so it may run on any thread; the clone is then owned by that thread alone. Copies the bytes.
    [[nodiscard]] std::expected<FontFace, FontError> clone_independent() const;

    // A cheap value that changes when the font file or the face index does: the glyph ids of two
    // faces with one identity mean the same glyphs. Reads the table directory only.
    [[nodiscard]] std::uint64_t identity() const noexcept;

    // The original font file bytes; shapers parse the same pinned asset that FreeType loaded.
    [[nodiscard]] std::span<const std::uint8_t> data() const noexcept;

private:
    friend class GlyphRasterizer;

    explicit FontFace(std::shared_ptr<detail::FontFaceState> state);
    [[nodiscard]] static std::expected<FontFace, FontError>
    load_owned(std::vector<std::uint8_t> bytes, std::uint32_t face_index);

    std::shared_ptr<detail::FontFaceState> state_;
};

} // namespace tessera::ui::text
