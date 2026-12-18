// SPDX-License-Identifier: MIT
//
// The atomic-replace sequence (ADR-050 AF7, issue #179). This is the whole point of the module, so
// it is one small file with one job: given a target path and the complete new bytes, either the
// target ends up with those bytes or it keeps exactly what it had.
//
// Sequence, in order:
//
//   1. make sure the target's parent directory exists
//   2. write the *complete* payload to `<target>.<generation>.tmp` in the target's own directory
//   3. flush the temp file                    <- the bytes are on disk before anything is visible
//   4. atomically replace the target          <- the only step a reader can observe
//   5. `Durable` only: flush the directory    <- the new directory entry is durable
//
// Steps 2 and 3 never touch the target, and step 4 is the only step that makes anything visible.
// Cancellation is checked between whole steps: a token that fires after step 2 removes the temp
// file and leaves the target alone, which is why there is no "partially written target" state to
// recover from.

#include "storage_cancel.hpp"
#include "storage_paths.hpp"
#include "tessera/appfw/storage.hpp"

#include <string>

namespace tessera::appfw {
namespace {

[[nodiscard]] StorageError io_error(std::string_view step, const hal::FileError& error) {
    StorageErrorCode code = StorageErrorCode::Io;
    if (error.code == hal::FileErrorCode::Cancelled) {
        return StorageError{StorageErrorCode::Cancelled, "cancelled", 0};
    }
    if (error.code == hal::FileErrorCode::AccessDenied) {
        code = StorageErrorCode::AccessDenied;
    } else if (error.code == hal::FileErrorCode::TooLarge) {
        code = StorageErrorCode::TooLarge;
    } else if (error.code == hal::FileErrorCode::Unsupported) {
        code = StorageErrorCode::Unsupported;
    }
    return StorageError{code, step, error.native};
}

} // namespace

std::string temp_path_for(std::string_view target, std::uint64_t generation) {
    std::string path(target);
    path.push_back('.');
    // Fixed-width hex: deterministic, sortable, and no character a shell or a filesystem treats
    // specially (the target itself may be any legal path).
    constexpr char kHex[] = "0123456789abcdef";
    for (int shift = 60; shift >= 0; shift -= 4) {
        path.push_back(kHex[(generation >> static_cast<unsigned>(shift)) & 0xFu]);
    }
    path += ".tmp";
    return path;
}

bool is_reserved_device_name(std::string_view name) noexcept {
    // Windows device names, matched case-insensitively and without their extension: `NUL` and
    // `NUL.txt` are both the null device, so a write to `con` or `nul` is accepted by the OS and
    // discarded -- the caller sees success and the data is gone.
    constexpr std::string_view kDevices[] = {
        "con",  "prn",  "aux",  "nul",  "com1", "com2", "com3", "com4", "com5", "com6", "com7",
        "com8", "com9", "lpt1", "lpt2", "lpt3", "lpt4", "lpt5", "lpt6", "lpt7", "lpt8", "lpt9"};
    // Compare the stem (everything before the first dot) so `nul.txt` is caught too.
    const std::size_t dot = name.find('.');
    const std::string_view stem = dot == std::string_view::npos ? name : name.substr(0, dot);
    for (const std::string_view device : kDevices) {
        if (stem.size() != device.size()) {
            continue;
        }
        bool same = true;
        for (std::size_t index = 0; index < stem.size(); ++index) {
            const char lowered = (stem[index] >= 'A' && stem[index] <= 'Z')
                                     ? static_cast<char>(stem[index] - 'A' + 'a')
                                     : stem[index];
            if (lowered != device[index]) {
                same = false;
                break;
            }
        }
        if (same) {
            return true;
        }
    }
    return false;
}

bool is_valid_entry_name(std::string_view name) noexcept {
    if (name.empty() || name.size() > 128) {
        return false;
    }
    if (name == "." || name == "..") {
        return false;
    }
    // No separator of either platform's convention, no drive prefix, no absolute path: the sandbox
    // rule of docs/design/services/storage.md section 4 ("no absolute/traversal paths from
    // untrusted input").
    for (const char character : name) {
        if (character == '/' || character == '\\' || character == ':') {
            return false;
        }
    }
    for (std::size_t index = 0; index + 1 < name.size(); ++index) {
        if (name[index] == '.' && name[index + 1] == '.') {
            return false;
        }
    }

    // Identity, not just traversal (security review finding S5). A name that a filesystem silently
    // normalises can address a *different* entry than it appears to, which turns a write into a
    // silent overwrite of unrelated data. Rejecting is the only safe answer: normalising would make
    // two spellings alias, which is the bug.
    //
    // 1. Trailing dot or space: NTFS and Win32 strip both, so `trail.` and `trail` are one file.
    const char last = name.back();
    if (last == '.' || last == ' ') {
        return false;
    }
    // 2. Control characters are not legal in a filename on either platform.
    for (const char character : name) {
        if (static_cast<unsigned char>(character) < 0x20U) {
            return false;
        }
    }
    // 3. A device name is accepted and discarded by the OS, so the write silently goes nowhere.
    if (is_reserved_device_name(name)) {
        return false;
    }
    return true;
}

std::expected<void, StorageError> atomic_replace(hal::FileSystem& files, std::string_view target,
                                                 std::string_view data, hal::Durability durability,
                                                 const runtime::CancellationToken& token,
                                                 std::uint64_t generation,
                                                 AtomicWriteTrace* trace) {
    if (target.empty()) {
        return std::unexpected(StorageError{StorageErrorCode::InvalidName, "validate"});
    }
    if (token.cancelled()) {
        return std::unexpected(StorageError{StorageErrorCode::Cancelled, "cancelled"});
    }
    detail::TokenFileCancellation cancellation(token);

    const std::string parent = detail::parent_path(target);
    if (!parent.empty()) {
        if (auto created = files.create_directory(parent); !created) {
            return std::unexpected(io_error("create-directory", created.error()));
        }
    }

    const std::string temp = temp_path_for(target, generation);
    // The temp name is deterministic (`<target>.<generation>.tmp`), so a pre-planted symlink there
    // could redirect the payload. `write_no_follow` opens without following a link (issue #1484);
    // a link where the temp should be is a refusal, never a write through it. The generation
    // counter makes a collision with a *previous* run's temp rare, and the replace consumes it.
    if (auto written = files.write_no_follow(temp, data, &cancellation); !written) {
        // A failed write can still have created a partial temp file, so cleanup runs on this path
        // too: "no temp file behind" covers failures, not only cancellation.
        if (files.exists(temp) && files.remove(temp)) {
            if (trace != nullptr) {
                trace->temp_removed = true;
            }
        }
        return std::unexpected(io_error("write-temp", written.error()));
    }
    if (trace != nullptr) {
        trace->temp_written = true;
    }

    if (auto flushed = files.flush(temp, &cancellation); !flushed) {
        if (files.exists(temp) && files.remove(temp)) {
            if (trace != nullptr) {
                trace->temp_removed = true;
            }
        }
        return std::unexpected(io_error("flush-temp", flushed.error()));
    }
    if (trace != nullptr) {
        trace->temp_flushed = true;
    }

    // The cancellation point that matters: the temp file is complete and the target is untouched,
    // so abandoning here is exactly the "no partial write" case.
    if (token.cancelled()) {
        if (files.exists(temp) && files.remove(temp)) {
            if (trace != nullptr) {
                trace->temp_removed = true;
            }
        }
        return std::unexpected(StorageError{StorageErrorCode::Cancelled, "cancelled"});
    }

    if (auto replaced = files.replace(temp, target); !replaced) {
        if (files.exists(temp) && files.remove(temp)) {
            if (trace != nullptr) {
                trace->temp_removed = true;
            }
        }
        return std::unexpected(io_error("replace", replaced.error()));
    }
    if (trace != nullptr) {
        trace->replaced = true;
    }

    if (durability == hal::Durability::Durable) {
        const std::string_view directory =
            parent.empty() ? std::string_view(".") : std::string_view(parent);
        if (auto flushed = files.flush_directory(directory, &cancellation); !flushed) {
            // The rename already happened, so the new content is visible; only its durability is
            // unconfirmed. Reporting the failure is correct: the caller asked for `Durable`.
            return std::unexpected(io_error("flush-dir", flushed.error()));
        }
        if (trace != nullptr) {
            trace->directory_flushed = true;
        }
    }
    return {};
}

} // namespace tessera::appfw
