// SPDX-License-Identifier: MIT

#include "tessera/appfw/update/install.hpp"
#include "tessera/appfw/update/slot_files.hpp"
#include "tessera/harness/json_parse.hpp"
#include "tessera/ui/automation/sha256.hpp"

#include <set>
#include <utility>

namespace tessera::appfw::update {
namespace {

constexpr std::size_t kHashChunk = std::size_t{1} << 20;
constexpr std::size_t kWalkDepth = kMaxPathDepth + 1;

[[nodiscard]] std::expected<void, UpdateError>
wipe(hal::FileSystem& files, const std::string& directory, std::size_t depth) {
    const auto entries = files.list(directory);
    if (!entries) {
        if (entries.error().code == hal::FileErrorCode::NotFound) {
            return {};
        }
        return std::unexpected(file_error(entries.error(), "slot.wipe"));
    }
    for (const hal::DirEntry& entry : *entries) {
        const std::string child = join_path(directory, entry.name);
        // Remove first: that takes files, empty directories and links (never following them).
        // Only a directory with content is left to walk.
        if (files.remove(child)) {
            continue;
        }
        if (entry.is_file || depth >= kWalkDepth) {
            return std::unexpected(
                UpdateError{UpdateErrorCode::Io, "slot.wipe", "cannot empty the slot"});
        }
        if (auto inner = wipe(files, child, depth + 1); !inner) {
            return inner;
        }
        // Gone already is fine: a store without real directories drops one with its last file.
        if (auto removed = files.remove(child);
            !removed && removed.error().code != hal::FileErrorCode::NotFound) {
            return std::unexpected(file_error(removed.error(), "slot.wipe"));
        }
    }
    return {};
}

// True when every file under `directory` is in `expected` (paths relative to the slot).
[[nodiscard]] bool only_expected(hal::FileSystem& files, const std::string& directory,
                                 const std::string& prefix, const std::set<std::string>& expected,
                                 std::size_t depth) {
    const auto entries = files.list(directory);
    if (!entries) {
        return false;
    }
    for (const hal::DirEntry& entry : *entries) {
        const std::string name = prefix + entry.name;
        if (entry.is_file) {
            if (!expected.contains(name)) {
                return false;
            }
        } else if (depth >= kWalkDepth || !only_expected(files, join_path(directory, entry.name),
                                                         name + "/", expected, depth + 1)) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] std::unexpected<UpdateError> mismatch(std::string message) {
    return std::unexpected(
        UpdateError{UpdateErrorCode::HashMismatch, "slot.verify", std::move(message)});
}

} // namespace

std::string join_path(std::string_view directory, std::string_view name) {
    std::string path(directory);
    if (!path.empty() && path.back() != '/' && path.back() != '\\') {
        path.push_back('/');
    }
    path += name;
    return path;
}

std::string slot_path(std::string_view root, Slot slot) {
    return join_path(join_path(root, "slots"), slot_name(slot));
}

UpdateError file_error(const hal::FileError& error, std::string_view rule) {
    UpdateErrorCode code = UpdateErrorCode::Io;
    if (error.code == hal::FileErrorCode::Cancelled) {
        code = UpdateErrorCode::Cancelled;
    } else if (error.code == hal::FileErrorCode::NotFound) {
        code = UpdateErrorCode::NotFound;
    }
    return UpdateError{code, std::string(rule),
                       "file operation failed at " + std::string(error.step)};
}

std::expected<std::string, UpdateError> hash_file(hal::FileSystem& files, std::string_view path,
                                                  const runtime::CancellationToken& token) {
    ui::automation::Sha256Hasher hasher;
    std::uint64_t offset = 0;
    for (;;) {
        if (token.cancelled()) {
            return std::unexpected(
                UpdateError{UpdateErrorCode::Cancelled, "update.cancelled", "cancelled"});
        }
        const auto chunk = files.read_at(path, offset, kHashChunk);
        if (!chunk) {
            return std::unexpected(file_error(chunk.error(), "slot.read"));
        }
        if (chunk->empty()) {
            break;
        }
        hasher.update(*chunk);
        offset += chunk->size();
    }
    return ui::automation::to_hex(hasher.finish());
}

std::expected<Manifest, UpdateError> verify_slot(hal::FileSystem& files, std::string_view slot_dir,
                                                 std::span<const PublicKey> keys) {
    auto document = files.read(join_path(slot_dir, kSlotManifest), kMaxManifestBytes);
    auto signature = files.read(join_path(slot_dir, kSlotSignature), 256);
    if (!document || !signature) {
        return mismatch("the slot has no signed manifest");
    }
    const SignedDocument signed_manifest{std::move(*document), std::move(*signature)};
    if (auto verified = verify_signature(SignedKind::Manifest, signed_manifest, keys); !verified) {
        return std::unexpected(std::move(verified.error()));
    }
    auto manifest = parse_manifest(signed_manifest.document);
    if (!manifest) {
        return manifest;
    }
    std::set<std::string> expected{std::string(kSlotManifest), std::string(kSlotSignature),
                                   std::string(kSlotStaging)};
    for (const ManifestFile& file : manifest->files) {
        expected.insert(file.path);
        const std::string path = join_path(slot_dir, file.path);
        const auto size = files.size(path);
        if (!size || *size != file.size) {
            return mismatch("a file is missing or has another size");
        }
        const auto digest = hash_file(files, path, {});
        if (!digest || *digest != file.sha256) {
            return mismatch("a file does not have the signed digest");
        }
    }
    if (!only_expected(files, std::string(slot_dir), {}, expected, 0)) {
        return mismatch("the slot holds a file the manifest does not name");
    }
    // What the launcher reads must say what was signed.
    const auto payload = files.read(join_path(slot_dir, "payload.json"), kMaxManifestBytes);
    const auto json = harness::parse_json(payload ? *payload : std::string(), 8);
    const auto says = [&json](std::string_view key, const std::string& value) {
        const auto* member = json ? json->find(key) : nullptr;
        return member != nullptr && member->as_string() == value;
    };
    if (!says("version", manifest->version) || !says("executable", manifest->executable)) {
        return mismatch("payload.json disagrees with the signed manifest");
    }
    return manifest;
}

std::expected<void, UpdateError> wipe_slot(hal::FileSystem& files, std::string_view slot_dir) {
    for (const std::string_view marker : {kSlotManifest, kSlotSignature}) {
        const std::string path = join_path(slot_dir, marker);
        if (const auto removed = files.remove(path);
            !removed && removed.error().code != hal::FileErrorCode::NotFound) {
            return std::unexpected(file_error(removed.error(), "slot.wipe"));
        }
    }
    return wipe(files, std::string(slot_dir), 0);
}

} // namespace tessera::appfw::update
