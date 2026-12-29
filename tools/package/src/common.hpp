// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

// Shared types of the packager (`tessera package`, docs/specs/packaging-v1.md).
namespace tessera::packaging {

// The error is a sentence for the user; it names what to change.
template<class T> using Result = std::expected<T, std::string>;

inline constexpr std::uint32_t kModeFile = 0644;
inline constexpr std::uint32_t kModeExecutable = 0755;

// One file of an in-memory tree. `path` is relative, with POSIX separators.
struct Entry {
    std::string path;
    std::string data;
    std::uint32_t mode = kModeFile;
};
using Tree = std::vector<Entry>;

[[nodiscard]] Result<std::string> read_file(const std::filesystem::path& path);
[[nodiscard]] Result<void> write_file(const std::filesystem::path& path, std::string_view bytes,
                                      std::uint32_t mode = kModeFile);
// Writes every entry below `root`.
[[nodiscard]] Result<void> write_tree(const std::filesystem::path& root, const Tree& tree);
// Appends `tree` to `out` with `prefix/` before each path.
void append_under(Tree& out, std::string_view prefix, const Tree& tree);
// A path as a host command-line argument (quoted).
[[nodiscard]] std::string quote_argument(const std::filesystem::path& path);
// Runs a shell command; false when it could not start or exited non-zero.
[[nodiscard]] bool run_command(const std::string& command);
// The first PATH entry holding `name`, or empty.
[[nodiscard]] std::filesystem::path find_program(std::string_view name);
[[nodiscard]] std::string environment(const char* name);

} // namespace tessera::packaging
