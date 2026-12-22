// SPDX-License-Identifier: MIT
//
// Opening half of `DecodeLoop`: the reader over a file or the network, the decoders, what the
// player is told about the source, and starting over after the device was lost.

#include "decode_loop.hpp"
#include "mf_byte_stream.hpp"
#include "mf_error.hpp"

#include <algorithm>
#include <chrono>
#include <mferror.h>
#include <string>
#include <utility>

namespace tessera::platform::windows {
namespace {

using Microsoft::WRL::ComPtr;

// A device that is lost again and again is not coming back.
constexpr unsigned kMaxRecoveries = 3;

[[nodiscard]] std::wstring wide(const std::string& text) {
    const int size = static_cast<int>(text.size());
    const int length =
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), size, nullptr, 0);
    std::wstring out(static_cast<std::size_t>(std::max(0, length)), L'\0');
    (void)MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), size, out.data(), length);
    return out;
}

} // namespace

HRESULT DecodeLoop::open_reader(const MfReaderOptions& options) {
    // A reader closes the stream it was given, so each one gets its own.
    reader_.reset();
    ComPtr<IMFByteStream> stream;
    if (session_.config().bytes != nullptr) {
        auto opened = MfByteStream::open(api_, session_.config().bytes);
        if (!opened) {
            return opened.error();
        }
        network_ = std::move(*opened);
        stream = network_;
        if (network_->error()) {
            return E_FAIL; // `recover` reports the network's own error
        }
    } else {
        const std::wstring path = wide(session_.config().source.src);
        if (path.empty()) {
            return HRESULT_FROM_WIN32(ERROR_INVALID_NAME);
        }
        if (const HRESULT result =
                api_.create_file(MF_ACCESSMODE_READ, MF_OPENMODE_FAIL_IF_NOT_EXIST,
                                 MF_FILEFLAGS_NONE, path.c_str(), &stream);
            FAILED(result)) {
            return result;
        }
    }
    std::expected<std::unique_ptr<MfReader>, HRESULT> opened =
        MfReader::open(api_, *stream.Get(), options);
    if (!opened) {
        return opened.error();
    }
    reader_ = std::move(*opened);
    if (!announced_) {
        info_ = reader_->info();
    }
    return S_OK;
}

HRESULT DecodeLoop::start_decoder() {
    const bool wants_video = outputs_.video != nullptr;
    if (wants_video && (!announced_ || info_.width > 0)) {
        std::expected<std::shared_ptr<DecodeDevice>, HRESULT> device =
            session_.config().devices->get(api_, target_.adapter);
        if (!device) {
            return device.error();
        }
        device_ = std::move(*device);
    }
    // A decoder that can write neither P010 for this renderer nor NV12 gets the video processor
    // behind it; it is not the default, because it costs a second pass on the GPU.
    HRESULT video = S_OK;
    for (const bool processing : {false, true}) {
        if (const HRESULT result =
                open_reader({device_ != nullptr ? device_->manager() : nullptr, processing});
            FAILED(result)) {
            return result;
        }
        if (!wants_video || !reader_->has_video()) {
            break;
        }
        video = reader_->start_video(target_.deep);
        video_track_.active = SUCCEEDED(video);
        if (video_track_.active || is_device_loss(video)) {
            break;
        }
    }
    if (FAILED(video)) {
        return video;
    }
    HRESULT audio = S_OK;
    if (reader_->has_audio() && info_.audio) {
        audio = reader_->start_audio();
        audio_track_.active = SUCCEEDED(audio);
    }
    if (!video_track_.active && !audio_track_.active) {
        return FAILED(audio) ? audio : HRESULT{MF_E_UNSUPPORTED_FORMAT};
    }
    if (!audio_track_.active && !announced_) {
        info_.audio.reset(); // the picture plays without the sound this machine cannot decode
    }
    decoding_ = true;
    reposition_ = video_track_.from > 0.0 || audio_track_.from > 0.0;
    // The other stream has nothing to wait for.
    video_track_.ended = !video_track_.active;
    audio_track_.ended = !audio_track_.active;
    video_track_.reported = audio_track_.reported = false;
    return S_OK;
}

void DecodeLoop::stop_decoder() {
    if (picture_ && pictures_ != nullptr) {
        pictures_->take_back({picture_->pool, picture_->slot, picture_->ready_value});
    }
    picture_.reset();
    skipped_.Reset();
    audio_ = {};
    reader_.reset();
    retire_pictures();
    device_.reset();
    video_track_.active = false;
    audio_track_.active = false;
    decoding_ = false;
}

void DecodeLoop::announce() {
    if (std::exchange(announced_, true)) {
        return;
    }
    ui::media::MediaOpenOutcome outcome;
    outcome.info = info_;
    outcome.metadata_fetched = true;
    outcome.decoder_created = decoding_;
    outcome.first_frame_decoded = picture_shown_;
    outcome.media_segment_fetched = decoding_;
    outcome.network_activity = session_.config().bytes != nullptr;
    session_.publish_open(std::move(outcome));
}

bool DecodeLoop::recover(HRESULT failure) {
    if (session_.closed()) {
        return false; // the read was cancelled by the close
    }
    const bool lost = is_device_loss(failure) || (device_ != nullptr && device_->removed());
    if (lost && recoveries_ < kMaxRecoveries) {
        // Decode again from the first picture and the first sound the player does not have yet.
        ++recoveries_;
        pictures_since_recovery_ = 0;
        stop_decoder();
        // A driver that restarts needs a moment before it takes a new device.
        session_.wait(std::chrono::milliseconds(50 * recoveries_));
        return true;
    }
    ui::media::MediaError error = media_error(lost ? DXGI_ERROR_DEVICE_REMOVED : failure,
                                              announced_ ? "decoding" : "opening the source");
    if (network_ != nullptr && network_->error()) {
        error = *network_->error();
    }
    stop_decoder();
    if (announced_) {
        session_.fail(std::move(error));
    } else {
        session_.publish_open(std::unexpected(std::move(error)));
    }
    return false;
}

} // namespace tessera::platform::windows
