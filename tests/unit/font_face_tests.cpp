// SPDX-License-Identifier: MIT

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/text/font_face.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>
#include <vector>

#if !defined(_WIN32)
#include <sys/stat.h>
#include <sys/types.h>
#endif

namespace {

using tessera::ui::text::FontErrorCode;
using tessera::ui::text::FontFace;
using tessera::ui::text::FontFaceMetrics;
using tessera::ui::text::kMaxFontBytes;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "font_face: " << message << "\n";
    }
    return condition;
}

std::vector<std::uint8_t> read_file(const char* path) {
    std::ifstream stream(path, std::ios::binary);
    return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(stream),
                                     std::istreambuf_iterator<char>());
}

// A scratch path under the temp directory, removed on scope exit. The test never depends on the
// name, so a leftover from a crashed run is truncated before use.
class TempFile {
public:
    explicit TempFile(const char* name)
        : path_(std::filesystem::temp_directory_path() / name) {}
    ~TempFile() {
        std::error_code code;
        std::filesystem::remove(path_, code);
    }
    TempFile(const TempFile&) = delete;
    TempFile& operator=(const TempFile&) = delete;

    [[nodiscard]] const std::filesystem::path& path() const noexcept {
        return path_;
    }

private:
    std::filesystem::path path_;
};

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        tessera::testing::err() << "font_face: missing font path" << "\n";
        return 1;
    }
    const char* font_path = argv[1];

    const auto loaded = FontFace::load_from_file(font_path);
    if (!loaded) {
        tessera::testing::err() << "font_face: cannot load fixture: " << loaded.error().message
                                << "\n";
        return 1;
    }
    const FontFace& face = *loaded;

    if (!expect(face.valid(), "loaded face is valid") ||
        !expect(static_cast<bool>(face), "explicit bool conversion") ||
        !expect(face.face_count() >= 1, "face count") ||
        !expect(face.family_name() == "Noto Sans", "family name")) {
        return 2;
    }

    const FontFaceMetrics metrics = face.design_metrics();
    if (!expect(metrics.units_per_em > 0, "units per em") ||
        !expect(metrics.ascender > 0, "positive ascender") ||
        !expect(metrics.descender < 0, "negative descender") ||
        !expect(metrics.height >= metrics.ascender - metrics.descender, "line height")) {
        return 3;
    }

    if (!expect(face.has_glyph(U'A'), "glyph for A") ||
        !expect(face.has_glyph(U'\u20AC'), "glyph for euro sign") ||
        !expect(!face.has_glyph(U'\U0010FFFF'), "no glyph for U+10FFFF")) {
        return 4;
    }

    const std::vector<std::uint8_t> bytes = read_file(font_path);
    const auto from_memory = FontFace::load_from_memory(bytes);
    if (!from_memory) {
        tessera::testing::err() << "font_face: cannot load fixture bytes: "
                                << from_memory.error().message << "\n";
        return 5;
    }
    if (!expect(from_memory->design_metrics().units_per_em == metrics.units_per_em,
                "memory face units per em") ||
        !expect(from_memory->has_glyph(U'A'), "memory face glyph") ||
        !expect(from_memory->family_name() == face.family_name(), "memory face family")) {
        return 6;
    }

    FontFace copied = face;
    if (!expect(copied.valid(), "copied handle is valid") ||
        !expect(copied.design_metrics().ascender == metrics.ascender, "copied handle metrics")) {
        return 7;
    }

    FontFace moved = std::move(copied);
    // Not asserted here: the moved-from handle's state. The move is the defaulted shared_ptr move,
    // which leaves `copied` valid-but-unspecified (in practice null, since a default move steals
    // the pointer), so reading `copied.valid()` after the move is use-after-move: clang-tidy
    // (bugprone-use-after-move) flags it, and the standard only guarantees the moved-from object
    // stays valid for assignment/destruction. The destination holding the face is the contract.
    if (!expect(moved.valid(), "moved handle is valid")) {
        return 8;
    }

    const auto missing = FontFace::load_from_file("tessera-no-such-font.ttf");
    if (!expect(!missing, "missing file fails") ||
        !expect(missing.error().code == FontErrorCode::file_not_found, "missing file error code") ||
        !expect(!missing.error().message.empty(), "missing file message")) {
        return 9;
    }

    const std::vector<std::uint8_t> garbage(64, 0);
    const auto invalid = FontFace::load_from_memory(garbage);
    if (!expect(!invalid, "garbage fails") ||
        !expect(invalid.error().code == FontErrorCode::invalid_font, "garbage error code")) {
        return 10;
    }

    const auto empty = FontFace::load_from_memory({});
    if (!expect(!empty, "empty data fails") ||
        !expect(empty.error().code == FontErrorCode::invalid_font, "empty data error code")) {
        return 11;
    }

    const FontFace default_face;
    if (!expect(!default_face.valid(), "default face is invalid") ||
        !expect(!default_face.has_glyph(U'A'), "default face has no glyphs") ||
        !expect(default_face.face_count() == 0, "default face count") ||
        !expect(default_face.design_metrics().units_per_em == 0, "default face metrics")) {
        return 12;
    }

    // Regression (#1495): `load_from_file` used to slurp the whole file with no size bound. A
    // regular file over the cap is now refused before any read (the file is sparse, so making it
    // costs no disk), as is a non-regular file, which would otherwise block or never end.
    const TempFile oversized("tessera-font-face-oversized.bin");
    {
        std::error_code code;
        // `resize_file` needs an existing file; an empty one plus a sparse enlarge costs no disk.
        {
            std::ofstream create(oversized.path(), std::ios::binary | std::ios::trunc);
        }
        std::filesystem::resize_file(oversized.path(), kMaxFontBytes + 1U, code);
        if (!expect(!code, "created an oversized scratch file")) {
            return 13;
        }
    }
    const auto too_large = FontFace::load_from_file(oversized.path().string());
    if (!expect(!too_large, "a file over the cap is refused") ||
        !expect(too_large.error().code == FontErrorCode::file_too_large,
                "oversized file error code")) {
        return 14;
    }

    // A directory is not a regular file: refused rather than read.
    const TempFile not_regular("tessera-font-face-dir");
    {
        std::error_code code;
        std::filesystem::create_directory(not_regular.path(), code);
        if (code && code != std::errc::file_exists) {
            tessera::testing::err()
                << "font_face: cannot create scratch directory: " << code.message() << "\n";
            return 15;
        }
    }
    const auto directory = FontFace::load_from_file(not_regular.path().string());
    if (!expect(!directory, "a directory is refused") ||
        !expect(directory.error().code == FontErrorCode::file_not_found, "directory error code")) {
        return 16;
    }

#if !defined(_WIN32)
    // A FIFO has no size and no end: opening it to read would block, so it must be refused by the
    // regular-file check before the read starts.
    const TempFile fifo("tessera-font-face-fifo");
    if (mkfifo(fifo.path().c_str(), 0600) == 0) {
        const auto pipe = FontFace::load_from_file(fifo.path().string());
        if (!expect(!pipe, "a FIFO is refused") ||
            !expect(pipe.error().code == FontErrorCode::file_not_found, "FIFO error code")) {
            return 17;
        }
    }
#endif

    tessera::testing::out() << "font_face: ok\n";
    return 0;
}
