// SPDX-License-Identifier: MIT
//
// The media capability registry (ADR-138 section 2, issue #1301): which providers this build has,
// which of them the platform and the hardware can run, and which one takes a source.
//
// It is the sibling of the platform capability registry (ADR-119), not a part of it. UI thread
// only.

#pragma once

#include "tessera/ui/media/media_provider.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::diagnostics {
class Logger;
} // namespace tessera::diagnostics

namespace tessera::ui::media {

class MediaResourceGovernor;

// The states are ordered: each one implies the ones before it.
enum class MediaCapabilityState : std::uint8_t {
    Absent,    // no provider of that id in this build
    Installed, // registered, but the platform or the hardware cannot run it
    Available, // it can run, but the resources to do it now are taken
    Usable,    // it can run now
};

enum class MediaRegistryError : std::uint8_t { InvalidId, DuplicateId, MissingProvider, Full };

// `video/mp4; codecs="avc1.42E01E, mp4a.40.2"` split into its lower-case MIME type and the codec
// list as written. Views into `type` would not survive lower-casing, so both are copies.
struct MediaTypeParts {
    std::string mime;
    std::string codecs;
};
[[nodiscard]] MediaTypeParts parse_media_type(std::string_view type);

class MediaProviderRegistry {
public:
    static constexpr std::size_t kMaxProviders = 16;

    explicit MediaProviderRegistry(diagnostics::Logger* logger = nullptr)
        : logger_(logger) {}

    // Registration order is the preference order between providers that answer the same. `id` names
    // the provider in diagnostics ("media-foundation"). An unavailable provider stays installed and
    // is reported once (`TESSERA_MEDIA_PROVIDER_UNAVAILABLE`).
    [[nodiscard]] std::expected<void, MediaRegistryError>
    add(std::string id, std::unique_ptr<MediaProvider> provider);

    [[nodiscard]] std::size_t size() const noexcept {
        return entries_.size();
    }
    // `Usable` when the governor would grant a decoder now.
    [[nodiscard]] MediaCapabilityState state(std::string_view id,
                                             const MediaResourceGovernor& governor) const;

    // The best answer of every available provider; `No` when none is. The answer for a declared
    // type is cached for the registry's lifetime; a source without one is asked every time, because
    // its answer depends on the path.
    [[nodiscard]] DecodeSupport can_decode(const MediaSource& source) const;

    // The available providers that may take `source`, best answer first, then registration order.
    [[nodiscard]] std::vector<std::size_t> candidates(const MediaSource& source) const;
    [[nodiscard]] MediaProvider& provider(std::size_t index) {
        return *entries_[index].provider;
    }
    [[nodiscard]] const MediaProvider& provider(std::size_t index) const {
        return *entries_[index].provider;
    }
    [[nodiscard]] const std::string& id(std::size_t index) const {
        return entries_[index].id;
    }

private:
    struct Entry {
        std::string id;
        std::unique_ptr<MediaProvider> provider;
        bool available = false;
    };
    struct CachedAnswer {
        std::string type;
        DecodeSupport support = DecodeSupport::No;
    };
    static constexpr std::size_t kMaxCachedAnswers = 64;

    diagnostics::Logger* logger_;
    std::vector<Entry> entries_;
    mutable std::vector<CachedAnswer> cache_;
};

} // namespace tessera::ui::media
