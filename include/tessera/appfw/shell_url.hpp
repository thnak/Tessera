// SPDX-License-Identifier: MIT
//
// The refusal floor for "open this URL in the system handler" (docs/specs/platform-shell-v1.md
// section 8; issues #1040, #1123).
//
// Every back end that claims `ShellCapability::OpenUrl` runs this before it hands a string to a
// launcher (`xdg-open`, `window.open`, `ShellExecuteW`), so the floor is one rule and not one copy
// per platform. It is *not* the scheme policy: which schemes an app opens is `LinkRouter`'s allow
// list. The floor only refuses what no policy could make safe:
//
//   * not valid UTF-8, or containing a C0/C1 control character (a launcher may treat it as a
//     separator or a terminal escape);
//   * no RFC 3986 scheme, or a one-letter scheme (`C:\...` is a drive path, not a URL);
//   * the `file:` scheme, which would open a local path with the user's privileges.
//
// It never touches the network or the file system.

#pragma once

#include <cstdint>
#include <string_view>

namespace tessera::appfw {

enum class UrlRejection : std::uint8_t {
    None = 0,
    Empty,
    InvalidUtf8,
    ControlCharacter,
    NoScheme,   // missing, malformed, or shorter than two characters
    FileScheme, // `file:` is never handed to a launcher
};

[[nodiscard]] constexpr std::string_view url_rejection_name(UrlRejection rejection) noexcept {
    switch (rejection) {
    case UrlRejection::None:
        return "none";
    case UrlRejection::Empty:
        return "empty";
    case UrlRejection::InvalidUtf8:
        return "invalid-utf8";
    case UrlRejection::ControlCharacter:
        return "control-character";
    case UrlRejection::NoScheme:
        return "no-scheme";
    case UrlRejection::FileScheme:
        return "file-scheme";
    }
    return "none";
}

// `UrlRejection::None` when a back end may hand `url` to its launcher.
[[nodiscard]] UrlRejection check_open_url(std::string_view url) noexcept;

} // namespace tessera::appfw
