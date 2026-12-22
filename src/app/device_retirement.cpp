// SPDX-License-Identifier: MIT

#include "device_retirement.hpp"

#include <algorithm>
#include <utility>

namespace tessera::app::detail {

void RetiredDevices::retire(std::unique_ptr<tessera::rendering::rhi::Device> device,
                            std::unique_ptr<PipelineCacheService> service) {
    if (device != nullptr || service != nullptr) {
        parked_.push_back(Generation{std::move(device), std::move(service)});
    }
}

void RetiredDevices::poll(tessera::runtime::CompletionQueue& completions) noexcept {
    const auto done =
        std::stable_partition(parked_.begin(), parked_.end(), [](const Generation& generation) {
            return generation.service != nullptr && !generation.service->idle();
        });
    if (done == parked_.end()) {
        return;
    }
    for (auto generation = done; generation != parked_.end(); ++generation) {
        // Joins idle threads only, then delivers what they posted while the service lives.
        release_pipeline_cache_service(generation->service, generation->device, completions);
        generation->device.reset();
    }
    parked_.erase(done, parked_.end());
}

void RetiredDevices::finish(tessera::runtime::CompletionQueue& completions) noexcept {
    for (Generation& generation : parked_) {
        release_pipeline_cache_service(generation.service, generation.device, completions);
        generation.device.reset();
    }
    parked_.clear();
}

} // namespace tessera::app::detail
