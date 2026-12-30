// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Files dragged in from the operating system (docs/specs/drag-and-drop-v1.md section 9). A window
// backend collects them into a `FileList`, which travels beside the fixed-size `InputEvent` in the
// `InputQueue`. Everything here treats the list as untrusted input: the count and the bytes of
// each path are bounded, and only absolute paths without control characters are kept. Nothing
// touches the file system: no `stat`, no open (ADR-021).
namespace tessera::ui {

// The most files one drop delivers; the rest are counted in `FileList::rejected`.
inline constexpr std::size_t kMaxDropFiles = 16;
// The longest path kept, the same bound as the shell module's dialogs.
inline constexpr std::size_t kMaxDropPathBytes = 4096;
// The most bytes of a `text/uri-list` payload a backend reads. A longer one rejects the drop.
inline constexpr std::size_t kMaxUriListBytes = 64 * 1024;

struct FileList {
    std::vector<std::string> paths; // UTF-8, at most kMaxDropFiles
    std::uint32_t rejected = 0;     // offered files that were not kept

    [[nodiscard]] bool empty() const {
        return paths.empty() && rejected == 0;
    }
};

// Appends `path` when it is absolute (POSIX, drive letter or UNC), non-empty, within
// kMaxDropPathBytes, free of control characters and the list has room; counts it as rejected
// otherwise.
void add_dropped_path(FileList& list, std::string_view path);

// Reads a `text/uri-list` (RFC 2483) payload: one URI per line, `#` lines ignored. A `file:` URI
// with an empty or `localhost` host is percent-decoded into a path; any other URI, a bad escape or
// an over-long payload counts as rejected.
[[nodiscard]] FileList parse_uri_list(std::string_view text);

// The extensions of a comma-separated `accept` list ("png, .JPG" gives ".png" and ".jpg"), lower
// case. A MIME type has no extension to compare, so it is skipped.
[[nodiscard]] std::vector<std::string> accept_extensions(std::string_view accept);

// Moves the paths whose extension `accept` does not list (ASCII case ignored) into `rejected`. A
// list with no extension keeps every file.
void filter_by_accept(FileList& list, std::string_view accept);

// The last component of a path, after `/` or `\`.
[[nodiscard]] std::string_view dropped_file_name(std::string_view path);

} // namespace tessera::ui
