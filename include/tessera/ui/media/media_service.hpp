// SPDX-License-Identifier: MIT
//
// `MediaService` (docs/design/media-and-export.md section 6.1, issue #1301): the one media object
// an app creates. It owns the provider registry and the resource governor and answers
// `can_decode` from them, and it is itself the `MediaProvider` every `MediaPlayer` talks to: it
// opens a source with the best provider and falls back to the next one when that provider turns
// out not to support the stream.
//
// UI thread only, except the wake it hands to the providers.

#pragma once

#include "tessera/ui/media/media_governor.hpp"
#include "tessera/ui/media/media_registry.hpp"

#include <cstddef>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::hal {
class AudioOutput;
} // namespace tessera::hal

namespace tessera::ui::media {

struct MediaServiceConfig {
    // Borrowed; null plays every source without sound, on the pacer clock.
    hal::AudioOutput* audio = nullptr;
    diagnostics::Logger* logger = nullptr;
};

class MediaService final : public MediaProvider {
public:
    explicit MediaService(MediaServiceConfig config = {});
    ~MediaService() override;

    [[nodiscard]] std::expected<void, MediaRegistryError>
    add_provider(std::string id, std::unique_ptr<MediaProvider> provider);

    // `canPlayType`: `mime` is `video/mp4`, `codecs` the comma-separated list or empty. A type
    // without codecs is at most `Maybe` when the provider cannot tell.
    [[nodiscard]] DecodeSupport can_decode(std::string_view mime, std::string_view codecs) const;
    [[nodiscard]] MediaCapabilityState capability(std::string_view provider_id) const {
        return registry_.state(provider_id, governor_);
    }

    [[nodiscard]] const MediaProviderRegistry& registry() const noexcept {
        return registry_;
    }
    [[nodiscard]] MediaResourceGovernor& governor() noexcept {
        return governor_;
    }
    [[nodiscard]] hal::AudioOutput* audio() const noexcept {
        return config_.audio;
    }
    [[nodiscard]] diagnostics::Logger* logger() const noexcept {
        return config_.logger;
    }
    // The provider that serves an open handle, for diagnostics; empty for an unknown handle.
    [[nodiscard]] std::string_view provider_of(MediaHandle handle) const noexcept;

    // The host's wake: called from any thread, asks the UI thread for a tick. Null clears it, and
    // no call is in progress or follows once this returns. Clear it before what it wakes dies.
    void set_host_wake(std::function<void()> wake);

    // --- MediaProvider (what MediaPlayer calls) ------------------------------------------------
    [[nodiscard]] DecodeSupport can_decode(const MediaSource& source) const override;
    [[nodiscard]] std::expected<MediaOpenOutcome, MediaError>
    open(const MediaSource& source, PreloadMode mode, double now_seconds) override;
    [[nodiscard]] std::optional<std::expected<MediaOpenOutcome, MediaError>>
    poll_open(MediaHandle handle) override;
    void attach_outputs(MediaHandle handle, const MediaOutputs& outputs) override;
    [[nodiscard]] std::expected<void, MediaError> start_decoding(MediaHandle handle) override;
    void trim_prefetch(MediaHandle handle) override;
    void close(MediaHandle handle) override;
    [[nodiscard]] std::expected<void, MediaError>
    select_audio_track(MediaHandle handle, std::string_view track_id) override;
    [[nodiscard]] std::expected<void, MediaError> seek(MediaHandle handle, double position,
                                                       MediaEpoch epoch) override;
    [[nodiscard]] MediaSample sample(MediaHandle handle, double now_seconds) const override;

private:
    struct WakeSlot;
    struct Session {
        MediaHandle handle = 0;
        MediaHandle inner = 0;
        std::size_t provider = 0;
        // The providers still to try, best first, while the open is pending.
        std::vector<std::size_t> remaining;
        MediaSource source;
        PreloadMode mode = PreloadMode::Metadata;
        double opened_at = 0.0;
        MediaOutputs outputs;
    };

    // Opens `session.source` with the next provider of `remaining` that accepts it.
    [[nodiscard]] std::expected<MediaOpenOutcome, MediaError> open_next(Session& session,
                                                                        MediaError last_error);
    [[nodiscard]] Session* find(MediaHandle handle) noexcept;
    [[nodiscard]] const Session* find(MediaHandle handle) const noexcept;
    void erase(MediaHandle handle);

    MediaServiceConfig config_;
    // Declared before the registry: a provider may wake until its destructor returns.
    std::shared_ptr<WakeSlot> wake_;
    MediaResourceGovernor governor_;
    MediaProviderRegistry registry_;
    std::vector<Session> sessions_;
    MediaHandle next_handle_ = 1;
};

} // namespace tessera::ui::media
