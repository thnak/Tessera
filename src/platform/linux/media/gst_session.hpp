// SPDX-License-Identifier: MIT
//
// One open source of the GStreamer provider (issue #1303): the state the UI thread, the decode
// thread and GStreamer's streaming threads share. The UI thread leaves commands here and never
// waits; the decode thread (`DecodeLoop`) takes them and sleeps here until something happens.

#pragma once

#include "tessera/ui/media/media_byte_source.hpp"
#include "tessera/ui/media/media_provider.hpp"

#include <chrono>
#include <condition_variable>
#include <expected>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>

namespace tessera::platform::gstreamer {

struct SessionConfig {
    ui::media::MediaSource source;
    std::shared_ptr<ui::media::MediaByteSource> bytes; // null for a local file
    std::function<void()> wake;                        // may be empty
    bool decoding = false;                             // an `Auto` open
};

class Session : public std::enable_shared_from_this<Session> {
public:
    using OpenResult = std::expected<ui::media::MediaOpenOutcome, ui::media::MediaError>;

    explicit Session(SessionConfig config);

    // --- UI thread -----------------------------------------------------------------------------
    void attach(const ui::media::MediaOutputs& outputs);
    void set_decoding(bool decoding);
    void seek(double position, ui::media::MediaEpoch epoch);
    void close();
    [[nodiscard]] std::optional<OpenResult> take_open_result();
    [[nodiscard]] ui::media::MediaSample sample() const;

    // --- decode thread -------------------------------------------------------------------------
    struct Seek {
        double position = 0.0;
        ui::media::MediaEpoch epoch = 0;
    };
    struct Commands {
        ui::media::MediaOutputs outputs; // empty until attached
        std::optional<Seek> seek;
        bool decoding = false;
        bool closed = false;
    };
    [[nodiscard]] Commands take_commands();
    [[nodiscard]] bool closed() const;
    // Until a `poke` or a command since the last `take_commands`; without `limit` for as long as
    // it takes.
    void wait(std::optional<std::chrono::milliseconds> limit);
    void publish_open(OpenResult result);
    void publish_buffered(double seconds);
    void fail(ui::media::MediaError error);

    // Any thread: something the decode thread waits for happened.
    void poke();

    [[nodiscard]] const SessionConfig& config() const noexcept {
        return config_;
    }

private:
    void wake_ui() const;

    const SessionConfig config_;
    mutable std::mutex mutex_;
    std::condition_variable signal_;
    Commands commands_;
    bool signalled_ = false;
    std::optional<OpenResult> open_result_;
    double duration_ = 0.0;
    double buffered_ = 0.0;
    std::optional<ui::media::MediaError> error_;
};

} // namespace tessera::platform::gstreamer
