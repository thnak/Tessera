// SPDX-License-Identifier: MIT
//
// Ed25519 over the exact bytes of a document, with a per-kind prefix so a signature made for one
// kind is not a signature for another. Trust comes from the keys pinned in the app and the signed
// rotation chain that starts at them; the transport never takes part.
#pragma once

#include "tessera/appfw/update/error.hpp"

#include <array>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::appfw::update {

using PublicKey = std::array<std::uint8_t, 32>;
using Signature = std::array<std::uint8_t, 64>;

enum class SignedKind : std::uint8_t { Manifest, Rotation };

struct SignedDocument {
    std::string document;
    std::string signature; // 128 hex characters, optionally followed by one newline
};

struct TrustedKeys {
    std::vector<PublicKey> keys;
    std::uint64_t sequence = 0; // of the last applied rotation
};

[[nodiscard]] std::string to_hex(std::span<const std::uint8_t> bytes);
[[nodiscard]] std::expected<PublicKey, UpdateError> parse_public_key(std::string_view hex);
// The bytes that are signed: the kind's prefix, then the document.
[[nodiscard]] std::string signing_input(SignedKind kind, std::string_view document);
// Success only when one of `keys` signed `document` as `kind`.
[[nodiscard]] std::expected<void, UpdateError>
verify_signature(SignedKind kind, const SignedDocument& document, std::span<const PublicKey> keys);
// Applies one rotation: signed by a currently trusted key, for this app, sequence exactly next.
[[nodiscard]] std::expected<TrustedKeys, UpdateError>
apply_rotation(const TrustedKeys& trusted, const SignedDocument& rotation, std::string_view app_id);

} // namespace tessera::appfw::update
