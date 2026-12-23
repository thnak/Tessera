// SPDX-License-Identifier: MIT
//
// The GStreamer `MediaProvider` (issue #1303): the UI-thread side. Every call only leaves a
// command for the session's decode thread.

#include "../../worker_set.hpp"
#include "gst_decode_loop.hpp"
#include "gst_runtime.hpp"
#include "tessera/ui/media/platform_media.hpp"

#include <map>
#include <string>
#include <utility>

namespace tessera::platform::gstreamer {
namespace {

using ui::media::DecodeSupport;
using ui::media::MediaError;
using ui::media::MediaErrorCode;
using ui::media::MediaHandle;

[[nodiscard]] MediaError unknown_handle() {
    return {MediaErrorCode::SourceNotFound, "unknown media handle"};
}

[[nodiscard]] MediaError not_installed() {
    return {MediaErrorCode::UnsupportedFormat,
            "GStreamer is not installed (libgstreamer-1.0.so.0, libgstapp-1.0.so.0 and the base "
            "plugins)"};
}

void run_session(Session& session) noexcept {
    MediaError error{MediaErrorCode::DecodeFailed, "the decode thread ran out of resources"};
    try {
        if (const GstApi* const api = initialized_gst()) {
            DecodeLoop loop(*api, session);
            loop.run();
            return;
        }
        error = not_installed();
    } catch (...) {
        // Only an allocation throws here; the session reports it like any other failure.
    }
    // The player reads the one or the other, depending on how far the open came.
    session.publish_open(std::unexpected(error));
    session.fail(std::move(error));
}

class GStreamerProvider final : public ui::media::MediaProvider {
public:
    explicit GStreamerProvider(ui::media::PlatformMediaConfig config)
        : config_(std::move(config)) {
        if (gst_api() != nullptr) {
            workers_.run([] { (void)initialized_gst(); });
        }
    }
    ~GStreamerProvider() override {
        for (const auto& [handle, session] : sessions_) {
            session->close();
        }
        workers_.join_all();
    }

    [[nodiscard]] ui::media::MediaAvailability availability() const override {
        if (gst_api() == nullptr) {
            return {false, not_installed().message};
        }
        return {};
    }
    void set_wake(std::function<void()> wake) override {
        wake_ = std::move(wake);
    }
    [[nodiscard]] DecodeSupport can_decode(const ui::media::MediaSource& source) const override {
        if (gst_api() == nullptr) {
            return DecodeSupport::No;
        }
        if (const std::optional<FormatMask> formats = installed_formats()) {
            return gstreamer_support(source, *formats);
        }
        // Still scanning the plugins: nothing is ruled out, and opening tells.
        const FormatMask every = format_bit(Format::Count) - 1;
        return std::min(gstreamer_support(source, every), DecodeSupport::Maybe);
    }
    [[nodiscard]] bool decode_answers_final() const override {
        return gst_api() == nullptr || installed_formats().has_value();
    }

    [[nodiscard]] std::expected<ui::media::MediaOpenOutcome, MediaError>
    open(const ui::media::MediaSource& source, ui::media::PreloadMode mode,
         double /*now_seconds*/) override {
        if (gst_api() == nullptr) {
            return std::unexpected(not_installed());
        }
        SessionConfig config;
        config.source = source;
        config.wake = wake_;
        config.decoding = mode == ui::media::PreloadMode::Auto;
        if (is_network_source(source.src)) {
            config.bytes = config_.open_url ? config_.open_url(source.src) : nullptr;
            if (config.bytes == nullptr) {
                return std::unexpected(MediaError{MediaErrorCode::Network,
                                                  "no network client is configured for media"});
            }
        }
        auto session = std::make_shared<Session>(std::move(config));
        workers_.run([session] { run_session(*session); });
        ui::media::MediaOpenOutcome outcome;
        outcome.handle = next_handle_++;
        outcome.pending = true;
        sessions_.emplace(outcome.handle, std::move(session));
        return outcome;
    }

    [[nodiscard]] std::optional<std::expected<ui::media::MediaOpenOutcome, MediaError>>
    poll_open(MediaHandle handle) override {
        Session* const session = find(handle);
        if (session == nullptr) {
            return std::unexpected(unknown_handle());
        }
        std::optional<Session::OpenResult> result = session->take_open_result();
        if (result && *result) {
            (*result)->handle = handle;
        } else if (result) {
            close(handle);
        }
        return result;
    }

    void attach_outputs(MediaHandle handle, const ui::media::MediaOutputs& outputs) override {
        if (Session* const session = find(handle)) {
            session->attach(outputs);
        }
    }
    [[nodiscard]] std::expected<void, MediaError> start_decoding(MediaHandle handle) override {
        Session* const session = find(handle);
        if (session == nullptr) {
            return std::unexpected(unknown_handle());
        }
        session->set_decoding(true);
        return {};
    }
    void trim_prefetch(MediaHandle handle) override {
        if (Session* const session = find(handle)) {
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
        Session* const session = find(handle);
        if (session == nullptr) {
            return std::unexpected(unknown_handle());
        }
        session->seek(position, epoch);
        return {};
    }
    [[nodiscard]] ui::media::MediaSample sample(MediaHandle handle,
                                                double /*now_seconds*/) const override {
        const Session* const session = find(handle);
        return session != nullptr ? session->sample() : ui::media::MediaSample{};
    }

private:
    [[nodiscard]] Session* find(MediaHandle handle) const {
        const auto found = sessions_.find(handle);
        return found != sessions_.end() ? found->second.get() : nullptr;
    }

    ui::media::PlatformMediaConfig config_;
    std::function<void()> wake_;
    std::map<MediaHandle, std::shared_ptr<Session>> sessions_;
    MediaHandle next_handle_ = 1;
    WorkerSet workers_;
};

} // namespace
} // namespace tessera::platform::gstreamer

namespace tessera::ui::media {

std::string_view platform_media_provider_id() noexcept {
    return "gstreamer";
}

std::unique_ptr<MediaProvider> create_platform_media_provider(PlatformMediaConfig config) {
    return std::make_unique<platform::gstreamer::GStreamerProvider>(std::move(config));
}

} // namespace tessera::ui::media
