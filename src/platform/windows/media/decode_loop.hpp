// SPDX-License-Identifier: MIT
//
// The decode thread of one session (issue #1303). It keeps the player's picture queue and audio
// buffer full and sleeps when they are; a paused, ended or hidden player takes nothing, so the
// thread then sleeps without a timer.

#pragma once

#include "mf_reader.hpp"
#include "mf_session.hpp"
#include "shared_pictures.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace tessera::platform::windows {

class MfByteStream;

class DecodeLoop {
public:
    DecodeLoop(const MfApi& api, MfSession& session);
    ~DecodeLoop();
    DecodeLoop(const DecodeLoop&) = delete;
    DecodeLoop& operator=(const DecodeLoop&) = delete;

    // Until the session is closed or has failed.
    void run();

private:
    // One of the two streams of the current epoch.
    struct Track {
        bool active = false;   // it has a decoder
        bool ended = false;    // the reader has no more samples
        bool reported = false; // the player was told so
        double from = 0.0;     // samples that end before this are not wanted
    };
    struct PendingAudio {
        std::vector<float> samples;
        std::size_t next_frame = 0;
        double pts = 0.0; // of `next_frame`

        [[nodiscard]] bool empty(std::uint32_t channels) const noexcept {
            return next_frame * channels >= samples.size();
        }
    };

    // Opening (decode_loop_open.cpp).
    [[nodiscard]] HRESULT open_reader(const MfReaderOptions& options);
    [[nodiscard]] HRESULT start_decoder();
    void stop_decoder();
    void announce();
    // False when the session is over.
    [[nodiscard]] bool recover(HRESULT failure);

    void begin_epoch(const MfSession::Seek& seek);
    // One round; `progress` is false when there is nothing to do but wait.
    [[nodiscard]] HRESULT step(bool& progress);
    void take_back_pictures();
    [[nodiscard]] bool deliver_picture();
    [[nodiscard]] bool deliver_audio();
    [[nodiscard]] bool report_ends();
    [[nodiscard]] HRESULT read_picture();
    [[nodiscard]] HRESULT store_picture(IMFSample& sample, double pts, double duration);
    [[nodiscard]] HRESULT read_audio();
    void retire_pictures();
    [[nodiscard]] std::optional<std::chrono::milliseconds> patience() const;

    const MfApi& api_;
    MfSession& session_;
    ui::media::MediaOutputs outputs_;
    Microsoft::WRL::ComPtr<MfByteStream> network_;
    std::unique_ptr<MfReader> reader_;
    ui::media::MediaInfo info_;
    std::shared_ptr<DecodeDevice> device_;
    std::uint64_t adapter_ = 0;

    std::unique_ptr<SharedPictures> pictures_;
    // Earlier pools whose textures the player still has.
    std::vector<std::unique_ptr<SharedPictures>> retired_;
    std::optional<ui::media::VideoFrame> picture_; // copied, not taken by the queue yet
    // The last picture before the seek target, for a seek to the very end.
    Microsoft::WRL::ComPtr<IMFSample> skipped_;
    double skipped_pts_ = 0.0;
    PendingAudio audio_;

    Track video_track_;
    Track audio_track_;
    ui::media::MediaEpoch epoch_ = 0;
    unsigned recoveries_ = 0;
    unsigned pictures_since_recovery_ = 0;
    bool picture_shown_ = false; // the epoch has delivered one
    bool priming_ = true;        // the pictures of a new epoch are not queued yet
    bool decoding_ = false;      // the decoders exist
    bool reposition_ = false;    // the reader is not at the epoch's position yet
    bool announced_ = false;
};

} // namespace tessera::platform::windows
