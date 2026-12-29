// SPDX-License-Identifier: MIT

#include "tessera/appfw/net_client.hpp"
#include "tessera/appfw/update/source.hpp"
#include "tessera/runtime/manual_io_executor.hpp"
#include "tessera/runtime/timer_queue.hpp"

#include <chrono>
#include <optional>
#include <thread>
#include <utility>

namespace tessera::appfw::update {

BlockingHttp blocking_http(TransportFactory transport, runtime::Clock& clock) {
    return [transport = std::move(transport),
            &clock](NetRequest request, runtime::CancellationToken token) -> NetResult {
        // Everything is private to this call and this thread: no UI queue is involved.
        runtime::CompletionQueue completions(8);
        runtime::TimerQueue timers(8);
        runtime::ManualIoExecutor executor(4);
        const std::unique_ptr<NetTransport> back_end = transport(completions);
        NetClientConfig config;
        config.max_in_flight = 1;
        config.max_records = 1;
        std::optional<NetResult> answer;
        NetClient client(config, *back_end, executor, completions, timers, clock);
        const auto ticket =
            client.submit(std::move(request), std::move(token),
                          [&answer](NetResult result) { answer = std::move(result); });
        if (!ticket) {
            return std::unexpected(ticket.error());
        }
        while (!answer) {
            const std::size_t did = executor.run(8) + executor.run_completions(8) +
                                    completions.run(8) + timers.fire_due(clock.now_seconds());
            client.tick();
            if (did == 0 && !answer) {
                // A transfer is in flight on the back end's own thread; this is a worker.
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
        }
        return std::move(*answer);
    };
}

} // namespace tessera::appfw::update
