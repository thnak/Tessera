// SPDX-License-Identifier: MIT

#include "tessera/appfw/live_fake.hpp"

namespace tessera::appfw {

bool FakeLiveTransport::connect(const LiveEndpoint& endpoint, LiveTransportSink& sink) {
    ++connects_;
    if (refuse_ > 0) {
        --refuse_;
        return false;
    }
    endpoint_ = endpoint;
    sink_ = &sink;
    open_ = false;
    return true;
}

bool FakeLiveTransport::send(std::string_view text) {
    if (!is_open()) {
        return false;
    }
    sent_.emplace_back(text);
    return true;
}

void FakeLiveTransport::close() {
    if (sink_ != nullptr) {
        ++closes_;
    }
    sink_ = nullptr;
    open_ = false;
}

bool FakeLiveTransport::open() {
    if (!connecting()) {
        return false;
    }
    open_ = true;
    sink_->on_open();
    return true;
}

bool FakeLiveTransport::frame(std::string_view text) {
    if (!is_open()) {
        return false;
    }
    sink_->on_frame(text);
    return true;
}

bool FakeLiveTransport::drop(bool clean, std::string_view reason) {
    if (sink_ == nullptr) {
        return false;
    }
    LiveTransportSink* sink = sink_;
    sink_ = nullptr;
    open_ = false;
    sink->on_closed(clean, reason);
    return true;
}

} // namespace tessera::appfw
