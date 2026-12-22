// SPDX-License-Identifier: MIT
//
// The block cache of a progressive media source (http_media_source.cpp): which parts of the file
// are here, which are on their way, and which to drop. Not thread-safe; the source locks.

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::appfw {

struct HttpContentRange {
    std::uint64_t first = 0;
    std::uint64_t last = 0;
    std::uint64_t total = 0;
};

// `bytes 0-1023/4096`. Empty for anything else, an unknown total (`*`) included.
[[nodiscard]] std::optional<HttpContentRange> parse_content_range(std::string_view value);

class HttpMediaBlocks {
public:
    HttpMediaBlocks(std::size_t block_bytes, std::size_t max_blocks)
        : block_bytes_(block_bytes),
          max_blocks_(max_blocks) {}

    // Marks a block as requested; false when it is here or on its way.
    [[nodiscard]] bool reserve(std::uint64_t block);
    void store(std::uint64_t block, std::string bytes);
    // The server sent the whole file.
    void set_whole(std::string bytes);
    [[nodiscard]] bool whole() const noexcept {
        return whole_.has_value();
    }
    // The bytes of [first, end), or empty while a part is missing.
    [[nodiscard]] std::optional<std::string> copy(std::uint64_t first, std::uint64_t end);

    [[nodiscard]] std::uint32_t failures(std::uint64_t block) const;
    void note_failure(std::uint64_t block);

    // Drops the least recently read blocks over the limit, except those `keep` names.
    void trim(const std::function<bool(std::uint64_t)>& keep);
    void clear();
    [[nodiscard]] std::size_t stored() const noexcept;

private:
    struct Block {
        std::optional<std::string> bytes; // empty while it is on its way
        std::uint64_t used = 0;
        std::uint32_t failures = 0;
    };
    std::size_t block_bytes_;
    std::size_t max_blocks_;
    std::map<std::uint64_t, Block> blocks_;
    std::optional<std::string> whole_;
    std::uint64_t uses_ = 0;
};

} // namespace tessera::appfw
