// SPDX-License-Identifier: MIT

#include "config_keys.hpp"

#include <array>
#include <string_view>

namespace tessera::runtime::internal {

namespace {

constexpr std::array<std::string_view, 53> kKnownKeys = {
    "fixedTimestepHz",
    "maxFps",
    "vsync",
    "dynamicRefreshRate",
    "preferredRefreshRate",
    "framePacing",
    "latencyFrames",
    "allowTearing",
    "maxFrameDeltaMs",
    "maxUpdatesPerFrame",
    "renderScale",
    "renderOnDemand",
    "powerPolicy",
    "adaptiveQuality",
    "minRenderScale",
    "frameBudgetMs",
    "pauseWhenOccluded",
    "pauseWhenUnfocused",
    "backgroundMaxFps",
    "resizeMode",
    "resizeDebounceMs",
    "swapchainRecreateDelayMs",
    "maxPendingResizes",
    "layoutObservationMaxRounds",
    "asyncWorkerThreads",
    "asyncIoThreads",
    "asyncQueueCapacity",
    "asyncMainThreadBudgetMs",
    "asyncTraceTasks",
    "dirtyRendering",
    "damageRects",
    "cullDraws",
    "maxDamageRects",
    "fullRedrawThreshold",
    "layerCacheBudgetMb",
    "drawListCacheBudgetMb",
    "viewTransitionMaxMb",
    "gpuFramesInFlight",
    "glassMaxBlurRadius",
    "glassMaxBlurTargets",
    "glassMaxBackdropArea",
    "offscreenMaxMb",
    "offscreenIdleSeconds",
    "layerPromotion",
    "diagnosticsOverlay",
    "frameTarget",
    "animationInterpolation",
    "interpolationEpsilonPx",
    "deterministic",
    "presenceExitTimeoutMs",
    "presenceMaxExiting",
    "layoutAnimationMaxNodes",
    "viewTransitionMaxSharedElements",
};

} // namespace

bool is_known_runtime_config_key(std::string_view key) noexcept {
    for (const std::string_view known : kKnownKeys) {
        if (known == key) {
            return true;
        }
    }
    return false;
}

} // namespace tessera::runtime::internal
