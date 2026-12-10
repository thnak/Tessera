// SPDX-License-Identifier: MIT

#include "identity_driver.hpp"

#include "icon_render.hpp"
#include "tessera/harness/json_parse.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace tessera::identity {
namespace {

namespace fs = std::filesystem;

std::optional<std::string> read_binary(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

void add_error(std::vector<Diagnostic>& out, std::string code, std::string field,
               std::string message) {
    out.push_back(Diagnostic{Severity::Error, std::move(code), std::move(field),
                             std::move(message)});
}

std::optional<harness::JsonValue> read_config(const fs::path& root,
                                              std::vector<Diagnostic>& diagnostics) {
    const std::optional<std::string> text = read_binary(root / "tessera.json");
    if (!text) {
        add_error(diagnostics, "TESSERA_APP_CONFIG_MISSING", "tessera.json",
                  "no tessera.json under the project root");
        return std::nullopt;
    }
    std::expected<harness::JsonValue, harness::JsonParseError> parsed =
        harness::parse_json(*text);
    if (!parsed) {
        add_error(diagnostics, "TESSERA_APP_CONFIG_INVALID", "tessera.json",
                  "is not valid JSON (error at byte " + std::to_string(parsed.error().offset) + ")");
        return std::nullopt;
    }
    return std::move(*parsed);
}

} // namespace

ParseResult check_project(const fs::path& project_root) {
    ParseResult result;
    const std::optional<harness::JsonValue> config = read_config(project_root, result.diagnostics);
    if (!config) {
        return result;
    }
    result = read_app_identity(*config);
    check_icon_files(result.identity, project_root, result.diagnostics);
    return result;
}

GenerateResult generate_identity(const GenerateOptions& options) {
    GenerateResult result;
    ParseResult parsed = check_project(options.project_root);
    result.diagnostics = std::move(parsed.diagnostics);
    if (has_errors(result.diagnostics)) {
        return result;
    }
    const AppIdentity& identity = parsed.identity;

    const std::vector<Platform> every(kAllPlatforms.begin(), kAllPlatforms.end());
    const std::vector<Platform>& platforms = options.platforms.empty() ? every : options.platforms;

    IconSet icons;
    if (identity.icon.is_default()) {
        icons.svg = std::string(default_icon_svg());
    } else if (std::optional<std::string> svg = read_binary(options.project_root /
                                                            fs::path(identity.icon.svg))) {
        icons.svg = std::move(*svg);
    }
    for (const RasterOverride& entry : identity.icon.raster) {
        if (std::optional<std::string> bytes =
                read_binary(options.project_root / fs::path(entry.path))) {
            icons.png.emplace(entry.size, std::move(*bytes));
        }
    }
    for (const std::uint32_t size : required_sizes(platforms)) {
        if (icons.png.find(size) != icons.png.end() || !render_available()) {
            continue;
        }
        std::expected<std::string, std::string> png = render_svg_png(icons.svg, size);
        if (!png) {
            add_error(result.diagnostics, "TESSERA_APP_ICON_DECODE", "app.icon", png.error());
            return result;
        }
        icons.png.emplace(size, std::move(*png));
    }

    for (const Platform platform : platforms) {
        std::vector<OutFile> files = emit_platform(platform, identity, icons, result.diagnostics);
        for (OutFile& file : files) {
            result.files.push_back(std::move(file));
        }
    }
    if (has_errors(result.diagnostics)) {
        result.files.clear();
        return result;
    }

    for (const OutFile& file : result.files) {
        const fs::path target = options.out_dir / fs::path(file.path);
        if (options.check_only) {
            const std::optional<std::string> existing = read_binary(target);
            if (!existing || *existing != file.bytes) {
                result.stale.push_back(file.path);
            }
            continue;
        }
        std::error_code error;
        fs::create_directories(target.parent_path(), error);
        std::ofstream out(target, std::ios::binary | std::ios::trunc);
        out.write(file.bytes.data(), static_cast<std::streamsize>(file.bytes.size()));
        if (error || !out) {
            add_error(result.diagnostics, "TESSERA_APP_IDENTITY_WRITE", "tessera.json",
                      "cannot write " + file.path);
            return result;
        }
    }
    if (!result.stale.empty()) {
        add_error(result.diagnostics, "TESSERA_APP_IDENTITY_STALE", "tessera.json",
                  std::to_string(result.stale.size()) +
                      " generated identity file(s) are missing or out of date; run tessera_identity "
                      "emit");
    }
    return result;
}

} // namespace tessera::identity
