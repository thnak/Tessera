// SPDX-License-Identifier: MIT
//
// Where releases come from: an HTTPS static host, a network share, a local folder or a USB drive.
// A source only moves bytes and decides nothing: every byte is checked against a signature or a
// signed digest afterwards. Reads block, so the engine runs on the background I/O lane.
#pragma once

#include "tessera/appfw/net_transport.hpp"
#include "tessera/appfw/net_types.hpp"
#include "tessera/appfw/update/error.hpp"
#include "tessera/hal/filesystem.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/clock.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::appfw::update {

class UpdateSource {
public:
    UpdateSource() = default;
    virtual ~UpdateSource() = default;
    UpdateSource(const UpdateSource&) = delete;
    UpdateSource& operator=(const UpdateSource&) = delete;

    // Up to `max_bytes` of `relative` from `offset`; a short answer is the end of the document.
    // `NotFound`: the source is there and the document is not. `Unavailable`: offline.
    [[nodiscard]] virtual std::expected<std::string, UpdateError>
    read(std::string_view relative, std::uint64_t offset, std::size_t max_bytes,
         const runtime::CancellationToken& token) = 0;
};

// One request, answered on the calling thread.
using BlockingHttp = std::function<NetResult(NetRequest, runtime::CancellationToken)>;
using TransportFactory = std::function<std::unique_ptr<NetTransport>(runtime::CompletionQueue&)>;

// Runs a private `NetClient` (an `HttpService`) over `transport` and pumps it until the request
// ends. `clock` must outlive the returned function. Never call it on the UI thread.
[[nodiscard]] BlockingHttp blocking_http(TransportFactory transport, runtime::Clock& clock);

struct SourceConfig {
    // "https://host/path", "\\\\server\\share\\path", "/mnt/usb/updates", "D:\\updates" or
    // "file:///…".
    std::string location;
    // From the channel file; empty allows any https host.
    std::vector<std::string> allowed_hosts;
    // An administrator's source is not held to the app's host list.
    bool from_policy = false;
};

// Refuses cleartext http, relative paths and hosts outside the list. `http` is needed for an
// https location only.
[[nodiscard]] std::expected<std::unique_ptr<UpdateSource>, UpdateError>
make_source(const SourceConfig& config, hal::FileSystem& files, BlockingHttp http = {});

} // namespace tessera::appfw::update
