// SPDX-License-Identifier: MIT

#pragma once

// tessera: extension

#include <cstdint>

namespace tessera::extension {

// Semantic version of the Extension API (ADR-082 section 5): the headers marked `extension`, the
// add-on manifest schema of docs/specs/add-on-manifest-v1.md and the compiler rules for
// `useService`, custom elements and shaders. Bump major for a breaking change, minor for an
// additive compatible one; a comment-only change moves neither. An add-on states the range it was
// built against in `requires.extensionApi`. Pre-1.0 the minor may break (versioning-v1 section 1).
// 0.1 (2026-11-29): the first declared surface (ADR-082 slice 5).
inline constexpr std::uint32_t kExtensionApiVersionMajor = 0;
inline constexpr std::uint32_t kExtensionApiVersionMinor = 1;
inline constexpr std::uint32_t kExtensionApiVersion =
    (kExtensionApiVersionMajor << 16) | kExtensionApiVersionMinor;

// The framework version an add-on's `requires.tessera` range is checked against. It is the version
// the compiler driver reports and the one `tessera new` records in a generated project.
inline constexpr std::uint32_t kFrameworkVersionMajor = 0;
inline constexpr std::uint32_t kFrameworkVersionMinor = 1;
inline constexpr std::uint32_t kFrameworkVersionPatch = 0;

} // namespace tessera::extension
