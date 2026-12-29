// SPDX-License-Identifier: MIT

#include "tessera/appfw/update/manifest.hpp"
#include "tessera/appfw/update/signature.hpp"

#include <algorithm>
#include <cstddef>
#include <utility>

extern "C" {
#include "monocypher-ed25519.h"
}

namespace tessera::appfw::update {
namespace {

[[nodiscard]] std::unexpected<UpdateError> bad(std::string_view rule, std::string_view message) {
    return std::unexpected(
        UpdateError{UpdateErrorCode::BadSignature, std::string(rule), std::string(message)});
}

[[nodiscard]] int nibble(char c) noexcept {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    return (c >= 'a' && c <= 'f') ? c - 'a' + 10 : -1;
}

template<std::size_t N>
[[nodiscard]] bool from_hex(std::string_view text, std::array<std::uint8_t, N>& out) noexcept {
    if (text.size() != N * 2) {
        return false;
    }
    for (std::size_t i = 0; i < N; ++i) {
        const int high = nibble(text[i * 2]);
        const int low = nibble(text[i * 2 + 1]);
        if (high < 0 || low < 0) {
            return false;
        }
        out[i] = static_cast<std::uint8_t>(high * 16 + low);
    }
    return true;
}

} // namespace

std::string to_hex(std::span<const std::uint8_t> bytes) {
    constexpr std::string_view kDigits = "0123456789abcdef";
    std::string out;
    out.reserve(bytes.size() * 2);
    for (const std::uint8_t byte : bytes) {
        out.push_back(kDigits[byte >> 4U]);
        out.push_back(kDigits[byte & 0x0FU]);
    }
    return out;
}

std::expected<PublicKey, UpdateError> parse_public_key(std::string_view hex) {
    PublicKey key{};
    if (!from_hex(hex, key)) {
        return bad("signature.key", "a public key is 64 lowercase hex characters");
    }
    return key;
}

std::string signing_input(SignedKind kind, std::string_view document) {
    std::string input = kind == SignedKind::Manifest ? "tessera-update-manifest-v1\n"
                                                     : "tessera-update-rotation-v1\n";
    input += document;
    return input;
}

std::expected<void, UpdateError> verify_signature(SignedKind kind, const SignedDocument& document,
                                                  std::span<const PublicKey> keys) {
    std::string_view text = document.signature;
    if (text.ends_with('\n')) {
        text.remove_suffix(1);
    }
    Signature signature{};
    if (!from_hex(text, signature)) {
        return bad("signature.shape", "a signature is 128 lowercase hex characters");
    }
    const std::string input = signing_input(kind, document.document);
    const auto* message = reinterpret_cast<const std::uint8_t*>(input.data());
    const bool verified = std::ranges::any_of(keys, [&](const PublicKey& key) {
        return crypto_ed25519_check(signature.data(), key.data(), message, input.size()) == 0;
    });
    if (!verified) {
        return bad("signature.verify", "no trusted key signed this document");
    }
    return {};
}

std::expected<TrustedKeys, UpdateError> apply_rotation(const TrustedKeys& trusted,
                                                       const SignedDocument& rotation,
                                                       std::string_view app_id) {
    // Signature first: nothing in the document is read before a trusted key vouched for it.
    if (auto verified = verify_signature(SignedKind::Rotation, rotation, trusted.keys); !verified) {
        return std::unexpected(std::move(verified.error()));
    }
    const auto parsed = parse_rotation(rotation.document);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    if (parsed->id != app_id || parsed->sequence != trusted.sequence + 1) {
        return bad("rotation.sequence", "the rotation is for another app or out of order");
    }
    TrustedKeys next;
    next.sequence = parsed->sequence;
    for (const std::string& hex : parsed->keys) {
        const auto key = parse_public_key(hex);
        if (!key) {
            return std::unexpected(key.error());
        }
        next.keys.push_back(*key);
    }
    return next;
}

} // namespace tessera::appfw::update
