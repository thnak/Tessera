// SPDX-License-Identifier: MIT

#include "font_face_state.hpp"
#include "tessera/ui/text/font_face.hpp"

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_TRUETYPE_TABLES_H

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace tessera::ui::text {
namespace {

FontError error_from(FT_Error error, FontErrorCode fallback, std::string_view context) {
    FontErrorCode code = fallback;
    if (error == FT_Err_Cannot_Open_Resource) {
        code = FontErrorCode::file_not_found;
    } else if (error == FT_Err_Unknown_File_Format) {
        code = FontErrorCode::invalid_font;
    } else if (error == FT_Err_Invalid_Argument || error == FT_Err_Invalid_File_Format) {
        code = FontErrorCode::index_out_of_range;
    }
    std::string message(context);
    message += " (FreeType error ";
    message += std::to_string(static_cast<int>(error));
    message += ')';
    return FontError{code, std::move(message)};
}

bool make_scalable(const detail::FontFaceState& state) {
    if (!FT_IS_SCALABLE(state.face)) {
        return false;
    }
    // Text runs are indexed by Unicode codepoint; a face without a Unicode charmap cannot
    // answer has_glyph, so leave the default map in place and let the caller decide.
    FT_Select_Charmap(state.face, FT_ENCODING_UNICODE);
    return true;
}

// A font over the cap, or a path that is not a regular file (FIFO, device, directory), is refused
// before any bytes are read: reading a FIFO would block the caller forever and `/dev/zero` would
// grow the buffer without bound. The size is taken from the file system, not by reading to EOF, so
// the same rule bounds a file swapped underneath us. A face over `FT_Long` is refused too rather
// than truncating on Windows, where `FT_Long` is 32-bit.
std::expected<std::vector<std::uint8_t>, FontError> read_file(std::string_view path) {
    const std::filesystem::path target{std::string(path)};
    std::error_code code;
    // `file_size` follows the path and reports a non-regular file as an error on some platforms;
    // `is_regular_file` makes the refusal explicit and portable.
    if (!std::filesystem::is_regular_file(target, code) || code) {
        return std::unexpected(FontError{FontErrorCode::file_not_found,
                                         "font is not a regular file: " + std::string(path)});
    }
    const std::uintmax_t size = std::filesystem::file_size(target, code);
    if (code) {
        return std::unexpected(FontError{FontErrorCode::file_not_found,
                                         "cannot stat font file: " + std::string(path)});
    }
    if (size > static_cast<std::uintmax_t>(kMaxFontBytes)) {
        return std::unexpected(FontError{FontErrorCode::file_too_large,
                                         "font file exceeds the size cap: " + std::string(path)});
    }
    if (size > static_cast<std::uintmax_t>(std::numeric_limits<FT_Long>::max())) {
        return std::unexpected(FontError{FontErrorCode::file_too_large,
                                         "font file does not fit FT_Long: " + std::string(path)});
    }
    std::ifstream stream(target, std::ios::binary);
    if (!stream) {
        return std::unexpected(FontError{FontErrorCode::file_not_found,
                                         "cannot open font file: " + std::string(path)});
    }
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    if (size != 0) {
        // `read` fills exactly `size` bytes or sets failbit (a short read), so it covers the case.
        stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size));
        if (!stream) {
            return std::unexpected(FontError{FontErrorCode::file_not_found,
                                             "cannot read font file: " + std::string(path)});
        }
    }
    return bytes;
}

} // namespace

FontFace::FontFace(std::shared_ptr<detail::FontFaceState> state)
    : state_(std::move(state)) {}

std::expected<FontFace, FontError> FontFace::load_from_file(std::string_view path,
                                                            std::uint32_t face_index) {
    if (path.empty()) {
        return std::unexpected(FontError{FontErrorCode::file_not_found, "font path is empty"});
    }
    auto bytes = read_file(path);
    if (!bytes) {
        return std::unexpected(std::move(bytes.error()));
    }
    return load_owned(std::move(*bytes), face_index);
}

std::expected<FontFace, FontError> FontFace::load_from_memory(std::span<const std::uint8_t> data,
                                                              std::uint32_t face_index) {
    std::vector<std::uint8_t> bytes(data.begin(), data.end());
    return load_owned(std::move(bytes), face_index);
}

std::expected<FontFace, FontError> FontFace::load_owned(std::vector<std::uint8_t> bytes,
                                                        std::uint32_t face_index) {
    if (bytes.empty()) {
        return std::unexpected(FontError{FontErrorCode::invalid_font, "font data is empty"});
    }
    // `load_from_file` bounds the size, but `load_from_memory` does not: never let a length that
    // does not fit `FT_Long` reach the cast, where it would truncate (32-bit `FT_Long` on Windows).
    if (bytes.size() > static_cast<std::size_t>(std::numeric_limits<FT_Long>::max())) {
        return std::unexpected(
            FontError{FontErrorCode::file_too_large, "font data does not fit FT_Long"});
    }

    auto state = std::make_shared<detail::FontFaceState>();
    state->owned_bytes = std::move(bytes);
    state->face_index = face_index;
    FT_Error error = FT_Init_FreeType(&state->library);
    if (error != 0) {
        return std::unexpected(
            error_from(error, FontErrorCode::invalid_font, "initializing FreeType"));
    }
    // FreeType keeps a pointer to the buffer for the lifetime of the face, so the bytes live in
    // the shared state rather than referencing caller memory.
    error = FT_New_Memory_Face(state->library, state->owned_bytes.data(),
                               static_cast<FT_Long>(state->owned_bytes.size()),
                               static_cast<FT_Long>(face_index), &state->face);
    if (error != 0) {
        return std::unexpected(error_from(error, FontErrorCode::invalid_font, "loading font data"));
    }
    if (!make_scalable(*state)) {
        return std::unexpected(FontError{FontErrorCode::not_scalable, "font face is not scalable"});
    }
    return FontFace(std::move(state));
}

std::expected<FontFace, FontError> FontFace::clone_independent() const {
    if (!valid()) {
        return std::unexpected(
            FontError{FontErrorCode::invalid_font, "cannot clone an empty face"});
    }
    // Reads only the immutable byte buffer and index, never the FreeType objects, so it is safe
    // on a worker while the owning thread keeps rasterizing from the original.
    return load_owned(state_->owned_bytes, state_->face_index);
}

bool FontFace::valid() const noexcept {
    return state_ != nullptr && state_->face != nullptr;
}

FontFaceMetrics FontFace::design_metrics() const noexcept {
    if (!valid()) {
        return {};
    }
    const FT_Face face = state_->face;
    return FontFaceMetrics{
        static_cast<std::uint16_t>(face->units_per_EM),
        static_cast<std::int16_t>(face->ascender),
        static_cast<std::int16_t>(face->descender),
        static_cast<std::int16_t>(face->height),
    };
}

std::uint32_t FontFace::face_count() const noexcept {
    if (!valid()) {
        return 0;
    }
    return static_cast<std::uint32_t>(state_->face->num_faces);
}

bool FontFace::has_glyph(char32_t codepoint) const noexcept {
    if (!valid()) {
        return false;
    }
    return FT_Get_Char_Index(state_->face, static_cast<FT_ULong>(codepoint)) != 0;
}

bool FontFace::fixed_pitch() const noexcept {
    return valid() && FT_IS_FIXED_WIDTH(state_->face) != 0;
}

std::string FontFace::family_name() const {
    if (!valid() || state_->face->family_name == nullptr) {
        return {};
    }
    return state_->face->family_name;
}

int FontFace::weight() const noexcept {
    if (!valid()) {
        return 400;
    }
    // FreeType owns the table; it stays valid for the life of the face.
    const auto* os2 = static_cast<const TT_OS2*>(FT_Get_Sfnt_Table(state_->face, FT_SFNT_OS2));
    if (os2 != nullptr && os2->usWeightClass >= 1 && os2->usWeightClass <= 1000) {
        return static_cast<int>(os2->usWeightClass);
    }
    return (state_->face->style_flags & FT_STYLE_FLAG_BOLD) != 0 ? 700 : 400;
}

std::uint64_t FontFace::identity() const noexcept {
    if (!valid()) {
        return 0;
    }
    std::uint64_t hash = 14695981039346656037ULL; // FNV-1a
    const auto mix = [&hash](std::uint64_t byte) { hash = (hash ^ byte) * 1099511628211ULL; };
    const std::span<const std::uint8_t> bytes = data();
    // An sfnt directory holds a checksum per table, so it stands for the whole file without
    // reading it; another container hashes the same leading bytes plus the size.
    constexpr std::size_t kDirectoryBytes = 12 + 16 * 64;
    for (const std::uint8_t byte : bytes.first(std::min(bytes.size(), kDirectoryBytes))) {
        mix(byte);
    }
    mix(bytes.size());
    mix(static_cast<std::uint64_t>(state_->face->face_index));
    mix(static_cast<std::uint64_t>(state_->face->num_glyphs));
    return hash;
}

std::uint32_t freetype_version() noexcept {
    return (FREETYPE_MAJOR << 16U) | (FREETYPE_MINOR << 8U) | FREETYPE_PATCH;
}

std::span<const std::uint8_t> FontFace::data() const noexcept {
    if (!valid()) {
        return {};
    }
    return state_->owned_bytes;
}

} // namespace tessera::ui::text
