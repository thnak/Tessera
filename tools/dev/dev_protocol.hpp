// SPDX-License-Identifier: MIT

#pragma once

#include "dev_reloader.hpp"
#include "dev_session.hpp"
#include "tessera/harness/stdio_transport.hpp"

#include <chrono>
#include <deque>
#include <memory>
#include <optional>
#include <string>

// The session's side of the line protocol: lines out in order however slowly the peer reads, and,
// for a window, requests in without ever waiting on either.
namespace tessera::dev {

// Lines waiting for the peer. A line is never dropped for want of room in the transport: it stays
// here until the transport takes it. Each must fit `kMaxLineBytes` (dev_commands.hpp sees to it).
class DevOutbox {
public:
    explicit DevOutbox(tessera::harness::StdioTransport& transport)
        : transport_(transport) {}

    // Queues the line and writes what the peer takes now. False when the stream is gone.
    bool send(std::string line);
    // Writes what the peer takes now, without waiting. False when the stream is gone.
    bool flush();
    // True when the peer has taken everything.
    [[nodiscard]] bool idle() const noexcept {
        return lines_.empty() && transport_.pending_write_bytes() == 0;
    }
    // Waits until the peer has taken everything. With `stall`, gives up once nothing has moved for
    // that long. False when it gave up or the stream is gone.
    bool drain(std::optional<std::chrono::milliseconds> stall = std::nullopt);

private:
    tessera::harness::StdioTransport& transport_;
    std::deque<std::string> lines_;
    bool gone_ = false;
};

// The protocol of a live window: at most one request per `step`, and none while an earlier reply is
// still on its way, so a peer that does not read holds its own requests back.
class DevWindowProtocol {
public:
    explicit DevWindowProtocol(std::unique_ptr<tessera::harness::StdioStream> stream)
        : transport_(std::move(stream)),
          outbox_(transport_) {}

    void send(std::string line) {
        (void)outbox_.send(std::move(line)); // a gone stream ends the next step
    }
    // False when the session should end.
    bool step(DevSession& session, DevReloader& reloader, bool& changed);
    // True while a reply is still on its way.
    [[nodiscard]] bool sending() const noexcept {
        return !outbox_.idle();
    }
    // Teardown: hands the rest to a peer that is still reading.
    void finish(std::chrono::milliseconds stall) {
        (void)outbox_.drain(stall);
    }

private:
    tessera::harness::StdioTransport transport_;
    DevOutbox outbox_;
    std::string held_;
    std::string held_request_;
    bool closed_ = false;
};

} // namespace tessera::dev
