// SPDX-License-Identifier: MIT

// The project's embedded image bundle (`<module>_images.hpp`). See regenerate_images.hpp.

#include "regenerate_images.hpp"
#include "tessera/compiler/spelling.hpp"
#include "tessera/rendering/image/image_loader.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::cli::internal {
namespace {

namespace fs = std::filesystem;
namespace image = tessera::rendering::image;

constexpr std::size_t kBytesPerLine = 12;
constexpr char kHexDigits[] = "0123456789abcdef";

// The asset name of one embedded image: its path under the project root, POSIX separators.
std::string asset_name_of(const fs::path& root, const fs::path& file) {
    std::error_code error;
    fs::path relative = fs::relative(file, root, error);
    if (error) {
        relative = file.filename();
    }
    std::string name = relative.generic_string();
    return name;
}

// A name the generated `AssetEntry` table can hold and an `Image src` can spell: relative, POSIX,
// with no `.`/`..`/empty segment. This mirrors the normalized-asset-name rule of
// include/tessera/ui/assets/asset_bundle.hpp (the normative statement is `assets.images` in
// docs/specs/project-config-v1.md): only A-Z a-z 0-9 '.' '_' '-' '+' '@' '~' '(' ')' '[' ']' and
// '/' separators. The earlier denylist (`" \ ' # ;` and controls) let names through that the
// bundle lookup then refused as `invalid_name`, so only to fail at paint time (#1727); the
// allowlist refuses them here, naming the offending character.
bool valid_asset_name(std::string_view name, std::string& reason) {
    if (name.empty()) {
        reason = "the path is empty";
        return false;
    }
    if (name.front() == '/') {
        reason = "an absolute path is not a project-relative asset name";
        return false;
    }
    if (name.size() > 1 && name[1] == ':') { // Windows drive letter
        reason = "the character `:` (a drive-letter prefix) is not allowed in an asset name";
        return false;
    }
    std::size_t start = 0;
    while (true) {
        const std::size_t slash = name.find('/', start);
        const std::size_t end = slash == std::string_view::npos ? name.size() : slash;
        const std::string_view segment = name.substr(start, end - start);
        if (segment.empty()) {
            reason = "an empty path segment";
            return false;
        }
        if (segment == "." || segment == "..") {
            reason = "the segment `" + std::string(segment) + "` is not allowed";
            return false;
        }
        for (const char character : segment) {
            const auto byte = static_cast<unsigned char>(character);
            const bool allowed =
                (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') ||
                (character >= '0' && character <= '9') || character == '.' || character == '_' ||
                character == '-' || character == '+' || character == '@' || character == '~' ||
                character == '(' || character == ')' || character == '[' || character == ']';
            if (!allowed) {
                if (byte < 0x20 || byte == 0x7F) {
                    constexpr char kHex[] = "0123456789abcdef";
                    reason = "the control character U+00";
                    reason += kHex[(byte >> 4) & 0xF];
                    reason += kHex[byte & 0xF];
                } else {
                    reason = "the character `" + std::string(1, character) + "`";
                }
                reason += " is not allowed in an asset name ([A-Za-z0-9._/+@~()\\[\\]/] and `/` "
                          "separators only)";
                return false;
            }
        }
        if (slash == std::string_view::npos) {
            return true;
        }
        start = slash + 1;
    }
}

std::string mime_of(image::ImageFormat format) {
    switch (format) {
    case image::ImageFormat::png:
        return "image/png";
    case image::ImageFormat::jpeg:
        return "image/jpeg";
    case image::ImageFormat::webp:
        return "image/webp";
    case image::ImageFormat::unknown:
        break;
    }
    return "application/octet-stream";
}

// A Lottie document is embedded beside the images, for `<Lottie src>` (ADR-154). Only the double
// extension, so an unrelated JSON file under an `assets.images` root stays out of the binary.
bool is_lottie_document(const fs::path& file) {
    return file.filename().string().ends_with(".lottie.json");
}

bool has_image_extension(const fs::path& file) {
    const std::string ext = file.extension().string();
    return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".webp" ||
           is_lottie_document(file);
}

std::optional<std::vector<std::uint8_t>> read_bytes(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(in),
                                     std::istreambuf_iterator<char>());
}

// Checks one file's header against the documented limits. Reports the reason and returns false on
// a format the decoder does not know, an oversized file or an over-limit dimension.
bool check_limits(const ProjectIdentity& identity, const std::string& path,
                  std::span<const std::uint8_t> bytes, image::ImageFormat& format,
                  Outcome& outcome) {
    if (bytes.size() > identity.image_max_file_bytes) {
        report(outcome, true,
               path + ": TESSERA_JSX_IMAGE_SIZE: " + std::to_string(bytes.size()) +
                   " bytes exceeds imageMaxFileBytes (" +
                   std::to_string(identity.image_max_file_bytes) + ")");
        return false;
    }
    if (is_lottie_document(path)) {
        return true; // vector data: the decoder caps it when it loads (LottieLimits)
    }
    const std::expected<image::ImageSizeProbe, image::ImageError> probe =
        image::probe_image_size(bytes);
    if (!probe) {
        report(outcome, true,
               path + ": TESSERA_JSX_IMAGE_FORMAT: not a PNG, JPEG or WebP image (" +
                   std::string(image::format_name(image::detect_format(bytes))) + ")");
        return false;
    }
    if (probe->width > identity.image_max_dimension ||
        probe->height > identity.image_max_dimension) {
        report(outcome, true,
               path + ": TESSERA_JSX_IMAGE_SIZE: " + std::to_string(probe->width) + "x" +
                   std::to_string(probe->height) + " exceeds imageMaxDimension (" +
                   std::to_string(identity.image_max_dimension) + ")");
        return false;
    }
    const std::uint64_t decoded = static_cast<std::uint64_t>(probe->width) * probe->height * 4U;
    if (decoded > identity.image_max_decoded_bytes) {
        report(outcome, true,
               path + ": TESSERA_JSX_IMAGE_SIZE: decoded " + std::to_string(decoded) +
                   " bytes exceeds imageMaxDecodedBytes");
        return false;
    }
    format = probe->format;
    return true;
}

std::string byte_text(std::uint8_t value) {
    std::string text("0x");
    text += kHexDigits[(value >> 4U) & 0xFU];
    text += kHexDigits[value & 0xFU];
    return text;
}

// A small indenting writer (the CLI has no CppWriter; codegen's lives in a private src header).
struct Writer {
    std::string text;
    std::string indent;

    void line(std::string_view value) {
        text.append(indent);
        text.append(value);
        text.push_back('\n');
    }
};

// One `assets.images` root: a file embeds directly, a directory is walked recursively. `by_name`
// rejects a duplicate asset name (two roots naming the same file) instead of silently choosing one.
bool collect_root(const ProjectIdentity& identity, const std::string& root_path,
                  std::map<std::string, ImageAsset>& by_name, Outcome& outcome) {
    const fs::path root = identity.root / fs::path(root_path);
    std::error_code error;
    if (!fs::exists(root, error)) {
        report(outcome, true,
               root_path + ": TESSERA_JSX_IMAGE_SRC: `assets.images` names a path that does not "
                           "exist");
        return false;
    }
    // The root itself may be, or contain, a symbolic link that leaves the project (#1475): the
    // walk below never follows one, and a root that resolves outside is refused here.
    if (!inside_project_root(identity, root)) {
        report(outcome, true,
               root_path + ": TESSERA_SEC_PATH_ESCAPE: `assets.images` root resolves outside the "
                           "project root");
        return false;
    }
    std::vector<fs::path> files;
    if (fs::is_directory(root, error)) {
        fs::recursive_directory_iterator it(root, error);
        for (; !error && it != fs::recursive_directory_iterator(); it.increment(error)) {
            const fs::directory_entry& entry = *it;
            // A symbolic link is resolved and judged, then never followed: inside the root it is
            // listed and skipped, outside it is a refusal (the MCP project-walk rule).
            if (entry.is_symlink(error)) {
                it.disable_recursion_pending();
                if (!inside_project_root(identity, entry.path())) {
                    report(outcome, true,
                           entry.path().generic_string() +
                               ": TESSERA_SEC_PATH_ESCAPE: a symbolic link leaves the project "
                               "root");
                    return false;
                }
                continue;
            }
            if (entry.is_regular_file(error) && has_image_extension(entry.path())) {
                files.push_back(entry.path());
            }
        }
    } else if (has_image_extension(root)) {
        files.push_back(root);
    }
    if (error) {
        report(outcome, true, root_path + ": TESSERA_JSX_IMAGE_SRC: cannot read the directory");
        return false;
    }
    std::sort(files.begin(), files.end());
    for (const fs::path& file : files) {
        const std::optional<std::vector<std::uint8_t>> bytes = read_bytes(file);
        if (!bytes) {
            report(outcome, true, file.generic_string() + ": TESSERA_JSX_IMAGE_SRC: cannot read");
            return false;
        }
        image::ImageFormat format = image::ImageFormat::unknown;
        if (!check_limits(identity, file.generic_string(), *bytes, format, outcome)) {
            return false;
        }
        ImageAsset asset;
        asset.name = asset_name_of(identity.root, file);
        // The name is written into the generated `AssetEntry` table and looked up by `Image`
        // nodes, so it is a project-relative POSIX path: no `..`, no absolute form, no byte outside
        // the asset-name charset (#1475, #1477, #1727). `fs::relative` of a file under a root
        // cannot normally produce either, so this is the check that keeps that true if the
        // collection changes. The refusal names the offending character or segment.
        std::string reason;
        if (!valid_asset_name(asset.name, reason)) {
            report(outcome, true,
                   file.generic_string() + ": TESSERA_JSX_IMAGE_SRC: asset name `" + asset.name +
                       "` is not a normalized project-relative asset path: " + reason);
            return false;
        }
        asset.mime = is_lottie_document(file) ? "application/lottie+json" : mime_of(format);
        asset.bytes = *bytes;
        if (!by_name.emplace(asset.name, std::move(asset)).second) {
            report(outcome, true,
                   file.generic_string() + ": TESSERA_JSX_IMAGE_SRC: asset name `" +
                       asset_name_of(identity.root, file) +
                       "` is embedded twice by `assets.images`");
            return false;
        }
    }
    return true;
}

} // namespace

bool collect_project_images(const ProjectIdentity& identity, std::vector<ImageAsset>& images,
                            Outcome& outcome) {
    std::map<std::string, ImageAsset> by_name;
    for (const std::string& root : identity.image_roots) {
        if (!collect_root(identity, root, by_name, outcome)) {
            return false;
        }
    }
    images.clear();
    images.reserve(by_name.size());
    for (auto& [name, asset] : by_name) {
        images.push_back(std::move(asset));
    }
    return true;
}

std::string emit_project_images_header(std::string_view module_name,
                                       const std::vector<ImageAsset>& images) {
    if (images.empty()) {
        return {};
    }
    Writer writer;
    writer.line("// SPDX-License-Identifier: MIT");
    writer.line("// Generated by tessera_codegen from `assets.images`; do not edit.");
    writer.line("// Embedded project raster images: the AssetBundle an Image node's `src` names.");
    writer.line("#pragma once");
    writer.line("#include \"tessera/ui/assets/asset_bundle.hpp\"");
    writer.line("#include <cstddef>");
    writer.line("#include <span>");
    writer.line("");
    writer.line("namespace " + std::string(module_name) + " {");
    writer.line("namespace gen {");
    writer.line("namespace images {");
    writer.line("");
    writer.indent = "  ";

    std::size_t total_bytes = 0;
    for (const ImageAsset& asset : images) {
        total_bytes += asset.bytes.size();
    }
    writer.line("inline constexpr std::size_t kAssetCount = " + std::to_string(images.size()) +
                ";");
    writer.line("inline constexpr std::size_t kAssetBytes = " + std::to_string(total_bytes) + ";");
    writer.line("");
    writer.line("inline constexpr unsigned char kAssetData[] = {");
    writer.indent = "    ";
    std::string line_text;
    std::size_t written = 0;
    for (const ImageAsset& asset : images) {
        for (const std::uint8_t byte : asset.bytes) {
            line_text += byte_text(byte);
            line_text += ", ";
            ++written;
            if (written % kBytesPerLine == 0) {
                line_text.pop_back();
                writer.line(line_text);
                line_text.clear();
            }
        }
    }
    if (!line_text.empty()) {
        line_text.pop_back();
        writer.line(line_text);
    }
    writer.indent = "  ";
    writer.line("};");
    writer.line("");
    writer.line("inline constexpr ::tessera::ui::assets::AssetEntry kAssetEntries[] = {");
    writer.indent = "    ";
    std::uint32_t offset = 0;
    for (const ImageAsset& asset : images) {
        const auto size = static_cast<std::uint32_t>(asset.bytes.size());
        // The name and the MIME type are project- and content-derived text, so both go through the
        // shared C++ literal escaper rather than a bare concatenation (#1477).
        writer.line("{" + spelling::cpp_string_literal(asset.name) + ", " + std::to_string(offset) +
                    ", " + std::to_string(size) + ", " + spelling::cpp_string_literal(asset.mime) +
                    "},");
        offset += size;
    }
    writer.indent = "  ";
    writer.line("};");
    writer.line("");
    writer.line("[[nodiscard]] inline ::tessera::ui::assets::AssetBundle bundle() noexcept {");
    writer.indent = "    ";
    writer.line("return ::tessera::ui::assets::AssetBundle(");
    writer.indent = "        ";
    writer.line("std::span<const ::tessera::ui::assets::AssetEntry>(kAssetEntries, kAssetCount),");
    writer.line("std::as_bytes(std::span<const unsigned char>(kAssetData, kAssetBytes)));");
    writer.indent = "    ";
    writer.line("}");
    writer.indent = "  ";
    writer.line("} // namespace images");
    writer.indent = "  ";
    writer.line("} // namespace gen");
    writer.indent.clear();
    writer.line("} // namespace " + std::string(module_name));
    return writer.text;
}

bool add_image_file(std::string_view module_name, const ProjectIdentity& identity,
                    std::vector<tessera::compiler::codegen::GeneratedFile>& files,
                    Outcome& outcome) {
    std::vector<ImageAsset> images;
    if (!collect_project_images(identity, images, outcome)) {
        return false;
    }
    if (std::string header = emit_project_images_header(module_name, images); !header.empty()) {
        files.push_back({std::string(module_name) + "_images.hpp", std::move(header)});
    }
    return true;
}

} // namespace tessera::compiler::codegen::cli::internal
