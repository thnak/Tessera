// SPDX-License-Identifier: MIT
//
// `FakeLiveTransport`: the in-process double for `LiveTransport` (ADR-112). It lives in the module
// for the reason `FakeNet` does: it fakes the module's seam, so an app's own test and the contract
// suite share one definition of "what the connection did". Nothing here is time- or thread-aware;
// the test calls `open`, `frame` and `drop` itself, so ordering is exact.
#pragma once

#include "tessera/appfw/live_transport.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::appfw {

class FakeLiveTransport final : public LiveTransport {
public:
    bool connect(const LiveEndpoint& endpoint, LiveTransportSink& sink) override;
    bool send(std::string_view text) override;
    void close() override;

    // The next `n` connect calls return false (refused before anything started).
    void refuse_next(std::size_t n) noexcept {
        refuse_ = n;
    }

    // Peer side. Each is a no-op returning false when no connection is pending/open.
    bool open();
    bool frame(std::string_view text);
    bool drop(bool clean = false, std::string_view reason = "reset");

    [[nodiscard]] bool connecting() const noexcept {
        return sink_ != nullptr && !open_;
    }
    [[nodiscard]] bool is_open() const noexcept {
        return sink_ != nullptr && open_;
    }
    [[nodiscard]] std::size_t connects() const noexcept {
        return connects_;
    }
    [[nodiscard]] std::size_t closes() const noexcept {
        return closes_;
    }
    [[nodiscard]] const std::vector<std::string>& sent() const noexcept {
        return sent_;
    }
    [[nodiscard]] const LiveEndpoint& last_endpoint() const noexcept {
        return endpoint_;
    }

private:
    LiveTransportSink* sink_ = nullptr;
    bool open_ = false;
    std::size_t refuse_ = 0;
    std::size_t connects_ = 0;
    std::size_t closes_ = 0;
    std::vector<std::string> sent_;
    LiveEndpoint endpoint_;
};

} // namespace tessera::appfw
