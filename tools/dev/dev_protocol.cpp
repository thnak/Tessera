// SPDX-License-Identifier: MIT

#include "dev_commands.hpp"
#include "dev_protocol.hpp"

#include <thread>
#include <utility>

namespace tessera::dev {
namespace {

namespace harness = tessera::harness;

bool retryable(harness::TransportErrorCode code) noexcept {
    return code == harness::TransportErrorCode::WouldBlock ||
           code == harness::TransportErrorCode::QueueFull;
}

} // namespace

bool DevOutbox::send(std::string line) {
    lines_.push_back(std::move(line));
    return flush();
}

bool DevOutbox::flush() {
    while (!gone_ && !lines_.empty()) {
        const auto written = transport_.write_line(lines_.front());
        if (!written) {
            gone_ = !retryable(written.error().code);
            break;
        }
        lines_.pop_front();
    }
    if (!gone_ && transport_.pending_write_bytes() > 0) {
        const auto flushed = transport_.flush_pending();
        gone_ = !flushed && !retryable(flushed.error().code);
    }
    return !gone_;
}

bool DevOutbox::drain(std::optional<std::chrono::milliseconds> stall) {
    auto moved = std::chrono::steady_clock::now();
    std::size_t lines = lines_.size();
    std::size_t bytes = transport_.pending_write_bytes();
    while (flush()) {
        if (idle()) {
            return true;
        }
        const auto now = std::chrono::steady_clock::now();
        if (lines != lines_.size() || bytes != transport_.pending_write_bytes()) {
            lines = lines_.size();
            bytes = transport_.pending_write_bytes();
            moved = now;
        } else if (stall && now - moved >= *stall) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return false;
}

bool DevWindowProtocol::step(DevSession& session, DevReloader& reloader, bool& changed) {
    if (!outbox_.flush()) {
        return false;
    }
    if (!held_.empty()) { // a screenshot's reply waits for its pixels
        const auto outcome = session.poll_screenshot();
        if (!outcome) {
            return true;
        }
        send(outcome->empty() ? std::move(held_) : failed_reply(held_request_, *outcome));
        held_.clear();
    }
    if (reloader.holding()) { // a reload's reply waits for its build
        auto reply = reloader.finish();
        if (!reply) {
            return true;
        }
        changed = true;
        send(std::move(reply->line));
        return true;
    }
    if (closed_ || !outbox_.idle()) {
        return true;
    }
    const auto line = transport_.read_line();
    if (!line) {
        const harness::TransportErrorCode code = line.error().code;
        // End of input leaves the window up: a developer may have no protocol client.
        closed_ = code == harness::TransportErrorCode::Closed ||
                  code == harness::TransportErrorCode::IoError;
        if (!closed_ && code != harness::TransportErrorCode::WouldBlock) {
            send(R"({"event":"error","message":"unreadable request line"})");
        }
        return true;
    }
    auto reply = reloader.submit(*line);
    if (!reply) {
        return true;
    }
    changed = true;
    if (session.screenshot_pending()) {
        held_ = std::move(reply->line);
        held_request_ = *line;
        return true;
    }
    send(std::move(reply->line));
    return !reply->close;
}

} // namespace tessera::dev
