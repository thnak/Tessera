// SPDX-License-Identifier: MIT
//
// The Media Foundation `MediaProvider` (issue #1303): the UI-thread side. Every call only leaves a
// command for the session's decode thread.

#include "../../worker_set.hpp"
#include "decode_loop.hpp"
#include "mf_capabilities.hpp"
#include "mf_error.hpp"
#include "mf_session.hpp"
#include "tessera/ui/media/platform_media.hpp"

#include <map>
#include <string>
#include <utility>

namespace tessera::platform::windows {
namespace {

using ui::media::MediaError;
using ui::media::MediaErrorCode;
using ui::media::MediaHandle;

[[nodiscard]] MediaError unknown_handle() {
    return {MediaErrorCode::SourceNotFound, "unknown media handle"};
}

void run_session(const MfApi& api, MfSession& session) noexcept {
    MediaError error{MediaErrorCode::DecodeFailed, "the decode thread ran out of resources"};
    try {
        const ComApartment apartment;
        const MfRuntime runtime(api);
        if (SUCCEEDED(runtime.result())) {
            DecodeLoop loop(api, session);
            loop.run();
            return;
        }
        error = media_error(runtime.result(), "starting");
    } catch (...) {
        // Only an allocation throws here; the session reports it like any other failure.
    }
    // The player reads the one or the other, depending on how far the open came.
    session.publish_open(std::unexpected(error));
    session.fail(std::move(error));
}

class MediaFoundationProvider final : public ui::media::MediaProvider {
public:
    explicit MediaFoundationProvider(ui::media::PlatformMediaConfig config)
        : config_(std::move(config)) {}
    ~MediaFoundationProvider() override {
        for (const auto& [handle, session] : sessions_) {
            session->close();
        }
        workers_.join_all();
    }

    [[nodiscard]] ui::media::MediaAvailability availability() const override {
        if (media_foundation() == nullptr) {
            return {false, "Media Foundation is not installed (a Windows N edition needs the Media "
                           "Feature Pack)"};
        }
        return {};
    }
    void set_wake(std::function<void()> wake) override {
        wake_ = std::move(wake);
    }
    [[nodiscard]] ui::media::DecodeSupport
    can_decode(const ui::media::MediaSource& source) const override {
        return media_foundation_support(source);
    }

    [[nodiscard]] std::expected<ui::media::MediaOpenOutcome, MediaError>
    open(const ui::media::MediaSource& source, ui::media::PreloadMode mode,
         double /*now_seconds*/) override {
        const MfApi* const api = media_foundation();
        if (api == nullptr) {
            return std::unexpected(
                MediaError{MediaErrorCode::UnsupportedFormat, "Media Foundation is not installed"});
        }
        MfSessionConfig config;
        config.source = source;
        config.devices = devices_;
        config.wake = wake_;
        config.target = target();
        config.decoding = mode == ui::media::PreloadMode::Auto;
        if (is_network_source(source.src)) {
            config.bytes = config_.open_url ? config_.open_url(source.src) : nullptr;
            if (config.bytes == nullptr) {
                return std::unexpected(MediaError{MediaErrorCode::Network,
                                                  "no network client is configured for media"});
            }
        }
        auto session = std::make_shared<MfSession>(std::move(config));
        workers_.run([api, session] { run_session(*api, *session); });
        ui::media::MediaOpenOutcome outcome;
        outcome.handle = next_handle_++;
        outcome.pending = true;
        sessions_.emplace(outcome.handle, std::move(session));
        return outcome;
    }

    [[nodiscard]] std::optional<std::expected<ui::media::MediaOpenOutcome, MediaError>>
    poll_open(MediaHandle handle) override {
        MfSession* const session = find(handle);
        if (session == nullptr) {
            return std::unexpected(unknown_handle());
        }
        std::optional<MfSession::OpenResult> result = session->take_open_result();
        if (result && *result) {
            (*result)->handle = handle;
        } else if (result) {
            close(handle);
        }
        return result;
    }

    void attach_outputs(MediaHandle handle, const ui::media::MediaOutputs& outputs) override {
        if (MfSession* const session = find(handle)) {
            session->attach(outputs);
        }
    }
    [[nodiscard]] std::expected<void, MediaError> start_decoding(MediaHandle handle) override {
        MfSession* const session = find(handle);
        if (session == nullptr) {
            return std::unexpected(unknown_handle());
        }
        session->set_target(target());
        session->set_decoding(true);
        return {};
    }
    void trim_prefetch(MediaHandle handle) override {
        if (MfSession* const session = find(handle)) {
            session->set_decoding(false);
        }
    }
    void close(MediaHandle handle) override {
        const auto found = sessions_.find(handle);
        if (found != sessions_.end()) {
            found->second->close();
            sessions_.erase(found); // the thread keeps the session until it has ended
        }
    }
    [[nodiscard]] std::expected<void, MediaError>
    select_audio_track(MediaHandle /*handle*/, std::string_view /*track_id*/) override {
        return std::unexpected(MediaError{MediaErrorCode::UnsupportedFormat,
                                          "a progressive source has one audio track"});
    }
    [[nodiscard]] std::expected<void, MediaError> seek(MediaHandle handle, double position,
                                                       ui::media::MediaEpoch epoch) override {
        MfSession* const session = find(handle);
        if (session == nullptr) {
            return std::unexpected(unknown_handle());
        }
        session->seek(position, epoch);
        return {};
    }
    [[nodiscard]] ui::media::MediaSample sample(MediaHandle handle,
                                                double /*now_seconds*/) const override {
        MfSession* const session = find(handle);
        if (session == nullptr) {
            return {};
        }
        session->set_target(target()); // follows a window whose device was replaced
        return session->sample();
    }

private:
    [[nodiscard]] MfSession* find(MediaHandle handle) const {
        const auto found = sessions_.find(handle);
        return found != sessions_.end() ? found->second.get() : nullptr;
    }
    [[nodiscard]] PictureTarget target() const {
        return config_.texture_caps ? picture_target(config_.texture_caps()) : PictureTarget{};
    }

    ui::media::PlatformMediaConfig config_;
    std::function<void()> wake_;
    std::shared_ptr<DecodeDeviceCache> devices_ = std::make_shared<DecodeDeviceCache>();
    std::map<MediaHandle, std::shared_ptr<MfSession>> sessions_;
    MediaHandle next_handle_ = 1;
    WorkerSet workers_;
};

} // namespace
} // namespace tessera::platform::windows

namespace tessera::ui::media {

std::string_view platform_media_provider_id() noexcept {
    return "media-foundation";
}

std::unique_ptr<MediaProvider> create_platform_media_provider(PlatformMediaConfig config) {
    return std::make_unique<platform::windows::MediaFoundationProvider>(std::move(config));
}

} // namespace tessera::ui::media
