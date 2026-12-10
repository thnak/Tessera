// SPDX-License-Identifier: MIT

#pragma once

#include "app_identity.hpp"

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

// The platform files generated from an AppIdentity (docs/specs/app-identity-v1.md section 6). Every
// function here is a pure function of its inputs: no clock, no host path, no filesystem, no random
// id, LF line endings and UTF-8 text, so two runs write the same bytes and a golden can pin them.
// Rendering the SVG master to pixels is not here (identity_driver.hpp); the emitters take the PNGs
// as input, so the text of every file is testable without a rasterizer.
namespace tessera::identity {

enum class Platform : std::uint8_t { Windows, Linux, Web, Android, MacOS, Cpp };

inline constexpr std::array<Platform, 6> kAllPlatforms{Platform::Windows, Platform::Linux,
                                                       Platform::Web,     Platform::Android,
                                                       Platform::MacOS,   Platform::Cpp};

[[nodiscard]] std::string_view to_string(Platform platform) noexcept;
[[nodiscard]] bool platform_from_string(std::string_view name, Platform& out) noexcept;

struct OutFile {
    std::string path; // relative to the output directory, POSIX separators
    std::string bytes;
};

// What the emitters read of the icon. `png` maps a pixel size to the PNG bytes of that size, and
// holds only what could be produced (an override file, or a rendered size).
struct IconSet {
    std::map<std::uint32_t, std::string> png;
    std::string svg; // the SVG master text, empty when unavailable
};

// The PNG sizes a platform's icon files need (see required_sizes in emit_common.cpp).
[[nodiscard]] std::vector<std::uint32_t> required_sizes(Platform platform);
// The union over `platforms`, ascending: what the driver has to render or copy.
[[nodiscard]] std::vector<std::uint32_t> required_sizes(const std::vector<Platform>& platforms);

// Dispatches to the platform emitter. A missing icon size is reported once as a warning
// (`TESSERA_APP_ICON_NO_RASTER`) and the icon files are left out; the text files are still
// written, without the lines that name a missing file.
[[nodiscard]] std::vector<OutFile> emit_platform(Platform platform, const AppIdentity& identity,
                                                 const IconSet& icons,
                                                 std::vector<Diagnostic>& diagnostics);

// --- building blocks, public so the tests can read the containers back --------------------------

// ICO with PNG-compressed entries (Windows Vista and later), in the order given. Sizes of 256 and
// more are stored as 0 in the directory byte, as the format requires. Empty when a size is missing.
[[nodiscard]] std::string build_ico(const IconSet& icons, const std::vector<std::uint32_t>& sizes);
// ICNS with the PNG chunk types (`icp4`..`ic14`) a Mac reads; empty when a size is missing.
[[nodiscard]] std::string build_icns(const IconSet& icons);

[[nodiscard]] std::string xml_escape(std::string_view text);
// A Windows resource script string body: quotes are doubled, backslashes doubled.
[[nodiscard]] std::string rc_escape(std::string_view text);
[[nodiscard]] std::string json_escape(std::string_view text);
[[nodiscard]] std::string cpp_escape(std::string_view text);
// A .desktop value: backslash and the control characters are escaped per the specification.
[[nodiscard]] std::string desktop_escape(std::string_view text);
// The first `max_code_points` code points of `text`, never splitting a UTF-8 sequence.
[[nodiscard]] std::string truncate_code_points(std::string_view text, std::size_t max_code_points);

[[nodiscard]] std::vector<OutFile> emit_windows(const AppIdentity&, const IconSet&,
                                                std::vector<Diagnostic>&);
[[nodiscard]] std::vector<OutFile> emit_linux(const AppIdentity&, const IconSet&,
                                              std::vector<Diagnostic>&);
[[nodiscard]] std::vector<OutFile> emit_web(const AppIdentity&, const IconSet&,
                                            std::vector<Diagnostic>&);
[[nodiscard]] std::vector<OutFile> emit_android(const AppIdentity&, const IconSet&,
                                                std::vector<Diagnostic>&);
[[nodiscard]] std::vector<OutFile> emit_macos(const AppIdentity&, const IconSet&,
                                              std::vector<Diagnostic>&);
[[nodiscard]] std::vector<OutFile> emit_cpp(const AppIdentity&);

} // namespace tessera::identity
