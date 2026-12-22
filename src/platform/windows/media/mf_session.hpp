// SPDX-License-Identifier: MIT
//
// One open source of the Media Foundation provider (issue #1303): the state the UI thread and the
// decode thread share. The UI thread leaves commands here and never waits; the decode thread
// (`DecodeLoop`) takes them, and sleeps here when the player wants nothing.

#pragma once

#include "decode_device.hpp"
#include "tessera/ui/media/media_byte_source.hpp"
#include "tessera/ui/media/media_provider.hpp"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

namespace tessera::platform::windows {

struct MfSessionConfig {
    ui::media::MediaSource source;
    std::shared_ptr<ui::media::MediaByteSource> bytes; // null for a local file
    std::shared_ptr<DecodeDeviceCache> devices;
    std::function<void()> wake; // may be empty
    std::uint64_t adapter = 0;
    bool decoding = false; // an `Auto` open
};

class MfSession : public std::enable_shared_from_this<MfSession> {
public:
    using OpenResult = std::expected<ui::media::MediaOpenOutcome, ui::media::MediaError>;

    explicit MfSession(MfSessionConfig config);

    // --- UI thread -----------------------------------------------------------------------------
    void attach(const ui::media::MediaOutputs& outputs);
    void set_decoding(bool decoding);
    void seek(double position, ui::media::MediaEpoch epoch);
    void set_adapter(std::uint64_t luid);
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
        std::uint64_t adapter = 0;
        bool decoding = false;
        bool closed = false;
    };
    [[nodiscard]] Commands take_commands();
    [[nodiscard]] bool closed() const;
    // Until a command, a returned picture or room for sound; without `limit` for as long as it
    // takes.
    void wait(std::optional<std::chrono::milliseconds> limit);
    void publish_open(OpenResult result);
    void publish_buffered(double seconds);
    void fail(ui::media::MediaError error);

    [[nodiscard]] const MfSessionConfig& config() const noexcept {
        return config_;
    }

private:
    void notify();
    void wake_ui() const;

    const MfSessionConfig config_;
    mutable std::mutex mutex_;
    std::condition_variable signal_;
    Commands commands_;
    bool signalled_ = false;
    std::optional<OpenResult> open_result_;
    double duration_ = 0.0;
    double buffered_ = 0.0;
    std::optional<ui::media::MediaError> error_;
};

} // namespace tessera::platform::windows
