// SPDX-License-Identifier: MIT
//
// The signed release manifest and the signed key rotation
// (docs/specs/updates-and-distribution-v1.md section 6.4). Both are strict: an unknown or missing
// field rejects the document. Parse them only after their signature verified.
#pragma once

#include "tessera/appfw/update/error.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::appfw::update {

inline constexpr std::size_t kMaxManifestBytes = 4 * 1024 * 1024;
inline constexpr std::size_t kMaxManifestFiles = 10000;
inline constexpr std::uint64_t kMaxPayloadBytes = std::uint64_t{4} << 30;
inline constexpr std::size_t kMaxPathBytes = 240;
inline constexpr std::size_t kMaxPathDepth = 16;
inline constexpr std::size_t kMaxTrustedKeys = 8;

struct ManifestFile {
    std::string path; // relative, '/'-separated; passes valid_release_path
    std::uint64_t size = 0;
    std::string sha256; // 64 lowercase hex
    bool executable = false;
};

struct Manifest {
    std::string id;
    std::string channel;
    std::string version;
    std::string platform;
    std::string executable;     // one of `files`
    std::string min_os;         // optional, dotted numbers
    std::string notes_url;      // optional, shown to the user, never fetched
    bool security = false;      // priority release
    std::string downgrade_from; // optional: the one installed version this may downgrade
    std::vector<ManifestFile> files;
};

struct KeyRotation {
    std::string id;
    std::uint64_t sequence = 0;
    std::vector<std::string> keys; // hex public keys that replace the trusted set
};

// True for a path that stays inside a slot on every supported file system: printable ASCII, no
// '\\' or drive/stream ':', no empty, "." or ".." component, no Windows device name, no component
// ending in '.' or ' ', no ".part" suffix and no ".tessera" prefix (the updater's own names).
[[nodiscard]] bool valid_release_path(std::string_view path) noexcept;
// Lowercase letter first, then letters, digits, '-', '_', '.'; at most 64. App ids, channels and
// platforms become path components, so they pass this first.
[[nodiscard]] bool valid_token(std::string_view text) noexcept;

[[nodiscard]] std::expected<Manifest, UpdateError> parse_manifest(std::string_view bytes);
[[nodiscard]] std::expected<KeyRotation, UpdateError> parse_rotation(std::string_view bytes);
// The canonical bytes the publisher signs.
[[nodiscard]] std::expected<std::string, UpdateError> encode_manifest(const Manifest& manifest);
[[nodiscard]] std::expected<std::string, UpdateError> encode_rotation(const KeyRotation& rotation);

} // namespace tessera::appfw::update
