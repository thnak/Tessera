// SPDX-License-Identifier: MIT
//
// Destroys a replaced device generation without waiting for it (ADR-145). After a device loss the
// old device's pipeline cache worker may still write the blob or sit inside `create_pipeline`, and
// both use the old device. Joining it on the UI thread froze the app for up to the executor's whole
// shutdown deadline, so the pair is parked here and freed from the loop once the worker is done.
//
// Private to `src/app`; UI thread only.

#pragma once

#include "pipeline_cache_service.hpp"
#include "tessera/rendering/rhi/device.hpp"

#include <memory>
#include <vector>

namespace tessera::runtime {
class CompletionQueue;
} // namespace tessera::runtime

namespace tessera::app::detail {

class RetiredDevices {
public:
    // Takes a generation whose service had its `shutdown()` called and whose other users are gone.
    // Either may be null. Never waits and frees nothing: the caller creates the new device first.
    void retire(std::unique_ptr<tessera::rendering::rhi::Device> device,
                std::unique_ptr<PipelineCacheService> service);

    // Frees every generation whose worker is idle. Never waits for a running task, and is
    // allocation-free with nothing parked. The worker's completion wakes the loop that calls it.
    void poll(tessera::runtime::CompletionQueue& completions) noexcept;

    // Teardown: waits (bounded) for what is left, then frees it like
    // `release_pipeline_cache_service`.
    void finish(tessera::runtime::CompletionQueue& completions) noexcept;

    [[nodiscard]] bool pending() const noexcept {
        return !parked_.empty();
    }

private:
    struct Generation {
        // The service borrows the device, so it is declared after it and destroyed first.
        std::unique_ptr<tessera::rendering::rhi::Device> device;
        std::unique_ptr<PipelineCacheService> service;
    };
    std::vector<Generation> parked_;
};

} // namespace tessera::app::detail
