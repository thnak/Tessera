// SPDX-License-Identifier: MIT

#include "http_media_blocks.hpp"

#include <algorithm>
#include <charconv>
#include <utility>

namespace tessera::appfw {
namespace {

// Reads digits up to `end` and moves past it; false when something else is there.
[[nodiscard]] bool take_number(std::string_view& text, char end, std::uint64_t& number) {
    const char* const last = text.data() + text.size();
    const auto [stop, error] = std::from_chars(text.data(), last, number);
    if (error != std::errc{} || (end == '\0' ? stop != last : stop == last || *stop != end)) {
        return false;
    }
    text.remove_prefix(static_cast<std::size_t>(stop - text.data()) + (end == '\0' ? 0 : 1));
    return true;
}

} // namespace

std::optional<HttpContentRange> parse_content_range(std::string_view value) {
    constexpr std::string_view kUnit = "bytes ";
    if (!value.starts_with(kUnit)) {
        return std::nullopt;
    }
    value.remove_prefix(kUnit.size());
    HttpContentRange range;
    if (!take_number(value, '-', range.first) || !take_number(value, '/', range.last) ||
        !take_number(value, '\0', range.total) || range.first > range.last ||
        range.last >= range.total) {
        return std::nullopt;
    }
    return range;
}

bool HttpMediaBlocks::reserve(std::uint64_t block) {
    return !whole_ && blocks_.try_emplace(block).second;
}

void HttpMediaBlocks::store(std::uint64_t block, std::string bytes) {
    Block& stored = blocks_[block];
    stored.bytes = std::move(bytes);
    stored.used = ++uses_;
    stored.failures = 0;
}

void HttpMediaBlocks::set_whole(std::string bytes) {
    blocks_.clear();
    whole_ = std::move(bytes);
}

std::optional<std::string> HttpMediaBlocks::copy(std::uint64_t first, std::uint64_t end) {
    if (first >= end) {
        return std::string{};
    }
    if (whole_) {
        return whole_->substr(static_cast<std::size_t>(first),
                              static_cast<std::size_t>(end - first));
    }
    const std::uint64_t from = first / block_bytes_;
    const std::uint64_t to = (end - 1) / block_bytes_;
    for (std::uint64_t block = from; block <= to; ++block) {
        const auto found = blocks_.find(block);
        if (found == blocks_.end() || !found->second.bytes) {
            return std::nullopt;
        }
    }
    std::string out;
    out.reserve(static_cast<std::size_t>(end - first));
    for (std::uint64_t block = from; block <= to; ++block) {
        Block& stored = blocks_.at(block);
        stored.used = ++uses_;
        const std::uint64_t start = block * block_bytes_;
        const auto skip = static_cast<std::size_t>(std::max(first, start) - start);
        out.append(*stored.bytes, skip, static_cast<std::size_t>(end - start) - skip);
    }
    return out;
}

std::uint32_t HttpMediaBlocks::failures(std::uint64_t block) const {
    const auto found = blocks_.find(block);
    return found != blocks_.end() ? found->second.failures : 0;
}

void HttpMediaBlocks::note_failure(std::uint64_t block) {
    ++blocks_[block].failures;
}

void HttpMediaBlocks::trim(const std::function<bool(std::uint64_t)>& keep) {
    while (stored() > max_blocks_) {
        auto oldest = blocks_.end();
        for (auto it = blocks_.begin(); it != blocks_.end(); ++it) {
            if (it->second.bytes && !keep(it->first) &&
                (oldest == blocks_.end() || it->second.used < oldest->second.used)) {
                oldest = it;
            }
        }
        if (oldest == blocks_.end()) {
            return;
        }
        blocks_.erase(oldest);
    }
}

void HttpMediaBlocks::clear() {
    blocks_.clear();
    whole_.reset();
}

std::size_t HttpMediaBlocks::stored() const noexcept {
    return static_cast<std::size_t>(
        std::count_if(blocks_.begin(), blocks_.end(),
                      [](const auto& entry) { return entry.second.bytes.has_value(); }));
}

} // namespace tessera::appfw
