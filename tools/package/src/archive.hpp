// SPDX-License-Identifier: MIT

#pragma once

#include "common.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Deterministic archive writers: the bytes are a function of the tree and `mtime` alone. Entries
// are written in path order, owned by uid/gid 0.
namespace tessera::packaging {

[[nodiscard]] std::uint32_t crc32(std::string_view bytes) noexcept;
[[nodiscard]] std::string base64(std::string_view bytes);

// A POSIX ustar archive; directories are implied by the file paths and written explicitly.
[[nodiscard]] Result<std::string> write_tar(Tree tree, std::int64_t mtime);
[[nodiscard]] Result<std::string> gzip(std::string_view bytes);

enum class Compression : std::uint8_t { Stored, Deflate };
// A ZIP whose entries and whole size stay under 4 GiB. Names are written as given. `zip64_end`
// adds the ZIP64 end records, which MSIX readers require.
[[nodiscard]] Result<std::string> write_zip(Tree tree, std::int64_t mtime, Compression compression,
                                            bool zip64_end = false);

} // namespace tessera::packaging
