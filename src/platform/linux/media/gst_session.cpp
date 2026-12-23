// SPDX-License-Identifier: MIT

#include "gst_session.hpp"

#include <utility>

namespace tessera::platform::gstreamer {

Session::Session(SessionConfig config)
    : config_(std::move(config)) {
    commands_.decoding = config_.decoding;
}

void Session::attach(const ui::media::MediaOutputs& outputs) {
    // The outputs may outlive the session for a moment and the other way round.
    const auto notify_session = [weak = weak_from_this()] {
        if (const std::shared_ptr<Session> session = weak.lock()) {
            session->poke();
        }
    };
    if (outputs.video != nullptr) {
        outputs.video->set_producer_notify(notify_session);
    }
    if (outputs.audio != nullptr) {
        outputs.audio->set_producer_notify(notify_session);
    }
    {
        const std::lock_guard lock(mutex_);
        commands_.outputs = outputs;
    }
    poke();
}

void Session::set_decoding(bool decoding) {
    {
        const std::lock_guard lock(mutex_);
        commands_.decoding = decoding;
    }
    poke();
}

void Session::seek(double position, ui::media::MediaEpoch epoch) {
    {
        const std::lock_guard lock(mutex_);
        commands_.seek = Seek{position, epoch}; // replaces one that was not started yet
    }
    poke();
}

void Session::close() {
    {
        const std::lock_guard lock(mutex_);
        commands_.closed = true;
    }
    if (config_.bytes != nullptr) {
        config_.bytes->cancel(); // ends a read a streaming thread is blocked in
    }
    poke();
}

std::optional<Session::OpenResult> Session::take_open_result() {
    const std::lock_guard lock(mutex_);
    return std::exchange(open_result_, std::nullopt);
}

ui::media::MediaSample Session::sample() const {
    const std::lock_guard lock(mutex_);
    ui::media::MediaSample sample;
    sample.buffered = buffered_;
    sample.window_end = duration_;
    sample.error = error_;
    return sample;
}

Session::Commands Session::take_commands() {
    const std::lock_guard lock(mutex_);
    signalled_ = false;
    Commands taken = commands_;
    commands_.seek.reset();
    return taken;
}

bool Session::closed() const {
    const std::lock_guard lock(mutex_);
    return commands_.closed;
}

void Session::wait(std::optional<std::chrono::milliseconds> limit) {
    std::unique_lock lock(mutex_);
    const auto signalled = [this] { return signalled_; };
    if (limit) {
        (void)signal_.wait_for(lock, *limit, signalled);
    } else {
        signal_.wait(lock, signalled);
    }
}

void Session::publish_open(OpenResult result) {
    {
        const std::lock_guard lock(mutex_);
        if (result) {
            duration_ = result->info.duration;
            if (config_.bytes == nullptr) {
                buffered_ = duration_; // a file is all there
            }
        }
        open_result_ = std::move(result);
    }
    wake_ui();
}

void Session::publish_buffered(double seconds) {
    if (config_.bytes != nullptr) {
        const std::lock_guard lock(mutex_);
        buffered_ = seconds;
    }
}

void Session::fail(ui::media::MediaError error) {
    {
        const std::lock_guard lock(mutex_);
        error_ = std::move(error);
    }
    wake_ui();
}

void Session::poke() {
    {
        const std::lock_guard lock(mutex_);
        signalled_ = true;
    }
    signal_.notify_one();
}

void Session::wake_ui() const {
    if (config_.wake) {
        config_.wake();
    }
}

} // namespace tessera::platform::gstreamer
