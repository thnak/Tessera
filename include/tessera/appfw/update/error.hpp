// SPDX-License-Identifier: MIT
//
// The updater's failures (docs/specs/updates-and-distribution-v1.md section 6.4). A failure is a
// value: nothing in the updater throws across its boundary.
#pragma once

#include <cstdint>
#include <string>

namespace tessera::appfw::update {

enum class UpdateErrorCode : std::uint8_t {
    BadManifest,  // a document does not have the strict shape, or names another app/channel
    BadSignature, // no trusted key signed it
    BadPath,      // a path that could leave the slot, or a source location that is not allowed
    NotFound,     // the source is reachable and does not have the document
    Unavailable,  // the source is not reachable: offline is a normal condition
    Io,           // a local read/write failed (disk full, permission)
    Cancelled,
    Busy,         // another process holds the lock
    HashMismatch, // the bytes are not the bytes the signed manifest names
    TooLarge,
    Disabled,     // policy or configuration turned the updater off
    Refused,      // a rule says no; `rule` names it
    StateCorrupt, // state.json cannot be read
};

struct UpdateError {
    UpdateErrorCode code = UpdateErrorCode::Io;
    // Stable identifier for logs and tests ("manifest.field", "update.unsaved-work").
    std::string rule;
    std::string message;
};

} // namespace tessera::appfw::update
