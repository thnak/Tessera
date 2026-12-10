// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/harness/json_value.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

// The app identity of `tessera.json` (docs/specs/app-identity-v1.md, ADR-127): the display name,
// icon, application id, publisher, description and categories an operating system, a store or a
// browser shows for the app. This header is the model and the validation; nothing here renders an
// image or touches a platform (app_identity_emit.hpp and identity_driver.hpp do).
//
// Every field is untrusted project input (docs/design/security.md section 2). The values reach
// XML, a Windows resource script, a .desktop file, a property list and C++ source, so each is
// validated here once and escaped by the emitter that writes it.
namespace tessera::identity {

enum class Severity : std::uint8_t { Error, Warning };

// A named, machine-readable finding. `code` is a stable `TESSERA_APP_*` spelling, `field` the
// dotted `tessera.json` path it is about (`app.id`), `message` says what to change.
struct Diagnostic {
    Severity severity = Severity::Error;
    std::string code;
    std::string field;
    std::string message;
};

[[nodiscard]] bool has_errors(const std::vector<Diagnostic>& diagnostics) noexcept;
// "error TESSERA_APP_ID_INVALID: app.id: ..." with no absolute path and no host separator.
[[nodiscard]] std::string format_diagnostic(const Diagnostic& diagnostic);

// The raster sizes any platform output needs; an `app.icon.raster` override must be one of them.
inline constexpr std::array<std::uint32_t, 14> kIconSizes{16,  24,  32,  48,  64,  72,  96,
                                                          128, 144, 180, 192, 256, 512, 1024};
[[nodiscard]] bool is_icon_size(std::uint32_t size) noexcept;

struct RasterOverride {
    std::uint32_t size = 0;
    std::string path; // project-relative POSIX path to a PNG of exactly size x size
};

struct IconSpec {
    // Project-relative POSIX path of the SVG master; empty when the framework default mark is used.
    std::string svg;
    std::vector<RasterOverride> raster; // ascending by size
    [[nodiscard]] bool is_default() const noexcept {
        return svg.empty();
    }
};

struct Version {
    std::uint32_t major = 0;
    std::uint32_t minor = 0;
    std::uint32_t patch = 0;
    std::string text; // as written, for the human-readable version strings
};

struct AppIdentity {
    std::string name; // app.name
    std::string ns;   // app.namespace
    Version version;  // app.version
    std::string display_name;
    std::string id;
    std::string publisher;               // empty: no publisher
    std::string description;             // empty: no description
    std::string window_title;            // window.title, which defaults to display_name
    std::vector<std::string> categories; // freedesktop main categories, document order
    IconSpec icon;
    bool display_name_defaulted = true;
    bool id_defaulted = true;
};

struct ParseResult {
    AppIdentity identity;
    std::vector<Diagnostic> diagnostics;
    [[nodiscard]] bool ok() const noexcept {
        return !has_errors(diagnostics);
    }
};

// --- rules (app_identity_rules.cpp) ------------------------------------------------------------

// `app.id`: two or more dot-separated lowercase segments, each `[a-z][a-z0-9_]*`, no Java keyword
// as a segment (Android derives a package from it), at most 155 characters. On false, `why` says
// which rule failed.
[[nodiscard]] bool is_valid_app_id(std::string_view id, std::string* why = nullptr);
// "hello-world" -> "Hello World": hyphens become spaces, each word is capitalised (ASCII).
[[nodiscard]] std::string default_display_name(std::string_view app_name);
// "com.example.<namespace>"; valid by construction for a valid `app.namespace`.
[[nodiscard]] std::string default_app_id(std::string_view ns);
// Code points in a UTF-8 string (the input is already valid UTF-8: the JSON parser checks it).
[[nodiscard]] std::size_t code_point_count(std::string_view text) noexcept;
[[nodiscard]] bool has_control_character(std::string_view text) noexcept;
[[nodiscard]] bool parse_semver(std::string_view text, Version& out);

// The closed category set (the freedesktop.org main categories) and what each maps to elsewhere.
struct CategoryInfo {
    std::string_view name;    // desktop-entry spelling, used in tessera.json
    std::string_view web;     // web app manifest `categories` token
    std::string_view android; // android:appCategory value, empty when none fits
    std::string_view macos;   // LSApplicationCategoryType
};
[[nodiscard]] const CategoryInfo* find_category(std::string_view name) noexcept;
[[nodiscard]] std::string category_names();

// The framework's default mark: a small geometric SVG (docs/guides/app-identity.md).
[[nodiscard]] std::string_view default_icon_svg() noexcept;

// --- reading (app_identity.cpp) ----------------------------------------------------------------

// Reads and validates the identity fields of a parsed `tessera.json` document, applies the
// defaults, and rejects any unknown member of `app`. File checks are separate (check_icon_files).
[[nodiscard]] ParseResult read_app_identity(const harness::JsonValue& root);

// Checks the icon files named by `identity.icon` under `root`: each exists, the SVG master is
// square, each raster override is a PNG of exactly its key size. Appends to `diagnostics`.
void check_icon_files(const AppIdentity& identity, const std::filesystem::path& root,
                      std::vector<Diagnostic>& diagnostics);

} // namespace tessera::identity
