// SPDX-License-Identifier: MIT
//
// The HTTP client the sample plays `https` sources through. An app that already owns a `NetClient`
// passes that one to `appfw::http_media_sources` instead.
#pragma once

#include "tessera/app/window_device.hpp"
#include "tessera/appfw/http_media_source.hpp"
#include "tessera/runtime/async.hpp"

#if defined(TESSERA_NET_HAS_WINHTTP)
#include "tessera/appfw/net_client.hpp"
#include "tessera/appfw/net_winhttp.hpp"
#include "tessera/runtime/worker_io_executor.hpp"
#endif

namespace media_sample {

// Answers arrive on `completions`, which the window's loop drains. Declare it before the media.
class NetworkMedia {
public:
#if defined(TESSERA_NET_HAS_WINHTTP)
    NetworkMedia(tessera::app::WindowDevice& group, tessera::runtime::CompletionQueue& completions)
        : completions_(completions),
          executor_(completions),
          transport_(completions),
          client_({}, transport_, executor_, completions, *group.loop().timer_queue(),
                  *group.loop().stage_clock()) {}
    [[nodiscard]] tessera::ui::media::MediaByteSourceFactory sources() {
        return tessera::appfw::http_media_sources(client_, completions_);
    }

private:
    tessera::runtime::CompletionQueue& completions_;
    tessera::runtime::WorkerIoExecutor executor_;
    tessera::appfw::WinHttpTransport transport_;
    tessera::appfw::NetClient client_;
#else
    NetworkMedia(tessera::app::WindowDevice&, tessera::runtime::CompletionQueue&) {}
    [[nodiscard]] tessera::ui::media::MediaByteSourceFactory sources() {
        return nullptr;
    }
#endif
};

} // namespace media_sample
