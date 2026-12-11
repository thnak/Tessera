// SPDX-License-Identifier: MIT
//
// The disk-cache entry of a network image (#1300, owner decision 2): the **encoded** bytes plus the
// HTTP validators needed to revalidate them, keyed by URL. The entry is the payload of a
// `CacheStore` file, so the storage envelope already carries a checksum and the atomic write; this
// codec only adds what the image loader needs on top: the full URL (a hash names the file, so a
// collision must be detectable), `ETag` and `Last-Modified`.
//
// Layout, all text before the body: `TIMG1\n`, then three fields each written as
// `<decimal length>\n<bytes>`, then the body to the end. A field that does not parse, a length past
// the end or an empty body makes the whole entry undecodable, which the loader treats as a corrupt
// entry (removed, then fetched again).

#pragma once

#include "tessera/appfw/net_types.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace tessera::appfw {

struct NetImageEntry {
    std::string url;
    std::string etag;
    std::string last_modified;
    std::string body;

    [[nodiscard]] bool operator==(const NetImageEntry&) const = default;
};

[[nodiscard]] std::string encode_net_image_entry(const NetImageEntry& entry);
[[nodiscard]] std::optional<NetImageEntry> decode_net_image_entry(std::string_view bytes);

// The cache file name for `url`: `img-` and the 16 hex digits of its FNV-1a 64-bit hash. A
// `CacheStore` name may not hold a separator, and a URL is not a file name on any platform.
[[nodiscard]] std::string net_image_cache_name(std::string_view url);

// RFC 9111 section 5.2: whether a `Cache-Control` field carries the `no-store` directive (any
// case, any position in the list). A response with it is never written to disk.
[[nodiscard]] bool cache_control_no_store(const NetHeaders& headers);

} // namespace tessera::appfw
