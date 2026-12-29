// SPDX-License-Identifier: MIT
//
// One slot's files: verifying a staged slot against its signed manifest, and emptying a slot.
#pragma once

#include "tessera/appfw/update/error.hpp"
#include "tessera/appfw/update/manifest.hpp"
#include "tessera/appfw/update/signature.hpp"
#include "tessera/hal/filesystem.hpp"
#include "tessera/runtime/async.hpp"

#include <expected>
#include <span>
#include <string>
#include <string_view>

namespace tessera::appfw::update {

// The signed manifest a staged slot carries, and the digest of a download in progress. The
// updater's own names: a manifest path cannot begin with ".tessera".
inline constexpr std::string_view kSlotManifest = ".tessera-slot";
inline constexpr std::string_view kSlotSignature = ".tessera-slot.sig";
inline constexpr std::string_view kSlotStaging = ".tessera-staging";

[[nodiscard]] std::expected<std::string, UpdateError>
hash_file(hal::FileSystem& files, std::string_view path, const runtime::CancellationToken& token);

// Signature, then manifest, then every file's size and SHA-256, and no file the manifest does not
// name.
[[nodiscard]] std::expected<Manifest, UpdateError>
verify_slot(hal::FileSystem& files, std::string_view slot_dir, std::span<const PublicKey> keys);

// Removes everything under `slot_dir`, the slot's manifest first. A link is removed, not followed.
[[nodiscard]] std::expected<void, UpdateError> wipe_slot(hal::FileSystem& files,
                                                         std::string_view slot_dir);

[[nodiscard]] UpdateError file_error(const hal::FileError& error, std::string_view rule);

} // namespace tessera::appfw::update
