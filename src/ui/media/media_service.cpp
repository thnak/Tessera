// SPDX-License-Identifier: MIT

#include "tessera/ui/media/media_service.hpp"

#include <algorithm>
#include <mutex>
#include <utility>

namespace tessera::ui::media {

struct MediaService::WakeSlot {
    std::mutex mutex;
    std::function<void()> wake;

    void call() {
        // Called under the lock on purpose: `set_host_wake(nullptr)` then waits for a call in
        // progress, so the host may be destroyed right after it. The wake only signals a loop.
        const std::lock_guard lock(mutex);
        if (wake) {
            wake();
        }
    }
};

namespace {

[[nodiscard]] MediaError unknown_handle() {
    return MediaError{MediaErrorCode::SourceNotFound, "unknown media handle"};
}

// The next provider may do better only when this one cannot handle the stream. A missing file or a
// refused permission is the same for every provider.
[[nodiscard]] bool try_next_provider(const MediaError& error) noexcept {
    return error.code == MediaErrorCode::UnsupportedFormat ||
           error.code == MediaErrorCode::DecodeFailed;
}

} // namespace

MediaService::MediaService(MediaServiceConfig config)
    : config_(config),
      wake_(std::make_shared<WakeSlot>()),
      registry_(config.logger) {}

MediaService::~MediaService() = default;

std::expected<void, MediaRegistryError>
MediaService::add_provider(std::string id, std::unique_ptr<MediaProvider> provider) {
    MediaProvider* const added = provider.get();
    std::expected<void, MediaRegistryError> result =
        registry_.add(std::move(id), std::move(provider));
    if (result) {
        added->set_wake([slot = wake_] { slot->call(); });
    }
    return result;
}

void MediaService::set_host_wake(std::function<void()> wake) {
    const std::lock_guard lock(wake_->mutex);
    wake_->wake = std::move(wake);
}

DecodeSupport MediaService::can_decode(std::string_view mime, std::string_view codecs) const {
    MediaSource source;
    source.type = std::string(mime);
    if (!codecs.empty()) {
        source.type += "; codecs=\"";
        source.type += codecs;
        source.type += '"';
    }
    return registry_.can_decode(source);
}

DecodeSupport MediaService::can_decode(const MediaSource& source) const {
    return registry_.can_decode(source);
}

std::expected<MediaOpenOutcome, MediaError> MediaService::open_next(Session& session,
                                                                    MediaError last_error) {
    while (!session.remaining.empty()) {
        session.provider = session.remaining.front();
        session.remaining.erase(session.remaining.begin());
        MediaProvider& provider = registry_.provider(session.provider);
        std::expected<MediaOpenOutcome, MediaError> opened =
            provider.open(session.source, session.mode, session.opened_at);
        if (opened) {
            session.inner = opened->handle;
            opened->handle = session.handle;
            if (session.outputs.audio != nullptr) {
                provider.attach_outputs(session.inner, session.outputs);
            }
            return opened;
        }
        last_error = opened.error();
        if (!try_next_provider(last_error)) {
            break;
        }
    }
    return std::unexpected(std::move(last_error));
}

std::expected<MediaOpenOutcome, MediaError>
MediaService::open(const MediaSource& source, PreloadMode mode, double now_seconds) {
    Session session;
    session.handle = next_handle_++;
    session.remaining = registry_.candidates(source);
    session.source = source;
    session.mode = mode;
    session.opened_at = now_seconds;
    std::expected<MediaOpenOutcome, MediaError> opened = open_next(
        session, MediaError{MediaErrorCode::UnsupportedFormat, "no media provider for the source"});
    if (opened) {
        sessions_.push_back(std::move(session));
    }
    return opened;
}

std::optional<std::expected<MediaOpenOutcome, MediaError>>
MediaService::poll_open(MediaHandle handle) {
    Session* const session = find(handle);
    if (session == nullptr) {
        return std::unexpected(unknown_handle());
    }
    std::optional<std::expected<MediaOpenOutcome, MediaError>> result =
        registry_.provider(session->provider).poll_open(session->inner);
    if (!result) {
        return std::nullopt;
    }
    if (!*result && try_next_provider(result->error())) {
        result = open_next(*session, result->error());
        if (*result && (*result)->pending) {
            return std::nullopt;
        }
    }
    if (!*result) {
        erase(handle);
        return result;
    }
    (*result)->handle = handle;
    return result;
}

void MediaService::attach_outputs(MediaHandle handle, const MediaOutputs& outputs) {
    if (Session* const session = find(handle)) {
        // Kept, so a fallback to another provider while the open is pending gets them too.
        session->outputs = outputs;
        registry_.provider(session->provider).attach_outputs(session->inner, outputs);
    }
}

std::expected<void, MediaError> MediaService::start_decoding(MediaHandle handle) {
    Session* const session = find(handle);
    return session != nullptr ? registry_.provider(session->provider).start_decoding(session->inner)
                              : std::unexpected(unknown_handle());
}

void MediaService::trim_prefetch(MediaHandle handle) {
    if (Session* const session = find(handle)) {
        registry_.provider(session->provider).trim_prefetch(session->inner);
    }
}

void MediaService::close(MediaHandle handle) {
    if (Session* const session = find(handle)) {
        registry_.provider(session->provider).close(session->inner);
        erase(handle);
    }
}

std::expected<void, MediaError> MediaService::select_audio_track(MediaHandle handle,
                                                                 std::string_view track_id) {
    Session* const session = find(handle);
    return session != nullptr
               ? registry_.provider(session->provider).select_audio_track(session->inner, track_id)
               : std::unexpected(unknown_handle());
}

std::expected<void, MediaError> MediaService::seek(MediaHandle handle, double position,
                                                   MediaEpoch epoch) {
    Session* const session = find(handle);
    return session != nullptr
               ? registry_.provider(session->provider).seek(session->inner, position, epoch)
               : std::unexpected(unknown_handle());
}

MediaSample MediaService::sample(MediaHandle handle, double now_seconds) const {
    const Session* const session = find(handle);
    if (session == nullptr) {
        return {};
    }
    return registry_.provider(session->provider).sample(session->inner, now_seconds);
}

std::string_view MediaService::provider_of(MediaHandle handle) const noexcept {
    const Session* const session = find(handle);
    return session != nullptr ? std::string_view(registry_.id(session->provider))
                              : std::string_view{};
}

MediaService::Session* MediaService::find(MediaHandle handle) noexcept {
    return const_cast<Session*>(std::as_const(*this).find(handle));
}

const MediaService::Session* MediaService::find(MediaHandle handle) const noexcept {
    const auto found =
        std::find_if(sessions_.begin(), sessions_.end(),
                     [handle](const Session& session) { return session.handle == handle; });
    return found != sessions_.end() ? &*found : nullptr;
}

void MediaService::erase(MediaHandle handle) {
    std::erase_if(sessions_, [handle](const Session& session) { return session.handle == handle; });
}

} // namespace tessera::ui::media
