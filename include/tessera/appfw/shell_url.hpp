// SPDX-License-Identifier: MIT
//
// The refusal floor for "open this URL in the system handler" (docs/specs/platform-shell-v1.md
// section 8; issues #1040, #1123, #1483).
//
// Every back end that claims `ShellCapability::OpenUrl` runs this before it hands a string to a
// launcher (`xdg-open`, `window.open`, `ShellExecuteW`), so the floor is one rule and not one copy
// per platform. It is a **scheme allow list**, not a denylist: a `javascript:`, `data:`,
// `vbscript:`, `ms-msdt:`, `shell:` or any other scheme is refused by default, so a scheme nobody
// thought of cannot slip through. `LinkRouter`'s `external_schemes` is a narrower caller policy on
// top of this floor (an app may open fewer schemes, never more). The floor refuses:
//
//   * not valid UTF-8, or containing a C0/C1 control character (a launcher may treat it as a
//     separator or a terminal escape);
//   * no RFC 3986 scheme, or a one-letter scheme (`C:\...` is a drive path, not a URL);
//   * any scheme not in `kOpenUrlSchemes`: `http:`, `https:`, `mailto:` and `tel:`; the `file:`
//     scheme has its own `FileScheme` refusal because some platforms intend to open it (the floor
//     keeps refusing it here; a back end that means it would have to opt in explicitly).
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
    NoScheme,         // missing, malformed, or shorter than two characters
    FileScheme,       // `file:` is never handed to a launcher
    SchemeNotAllowed, // a valid scheme outside the allow list (`javascript:`, `data:`, ...)
};

// The schemes a back end may hand to the OS. `https:`/`http:` are web, `mailto:`/`tel:` are the
// two non-web handlers a document legitimately links to; everything else is refused.
inline constexpr std::string_view kOpenUrlSchemes[] = {"https", "http", "mailto", "tel"};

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
    case UrlRejection::SchemeNotAllowed:
        return "scheme-not-allowed";
    }
    return "none";
}

// `UrlRejection::None` when a back end may hand `url` to its launcher.
[[nodiscard]] UrlRejection check_open_url(std::string_view url) noexcept;

} // namespace tessera::appfw
