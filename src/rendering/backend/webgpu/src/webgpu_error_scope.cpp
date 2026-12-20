// SPDX-License-Identifier: MIT

// Built only by the wasm-webgpu preset (Emscripten); see webgpu_internal.hpp.

#include "webgpu_error_scope.hpp"

#include <iterator>
#include <string>
#include <utility>

namespace tessera::rendering::webgpu {
namespace {

constexpr WGPUErrorFilter kFilters[] = {WGPUErrorFilter_Validation, WGPUErrorFilter_OutOfMemory,
                                        WGPUErrorFilter_Internal};

struct PopState {
    std::shared_ptr<WebGpuContext> context;
    std::string operation;
};

GpuErrorKind to_kind(WGPUErrorType type) {
    switch (type) {
    case WGPUErrorType_Validation:
        return GpuErrorKind::Validation;
    case WGPUErrorType_OutOfMemory:
        return GpuErrorKind::OutOfMemory;
    case WGPUErrorType_Internal:
        return GpuErrorKind::Internal;
    default:
        return GpuErrorKind::Unknown;
    }
}

void on_pop(WGPUPopErrorScopeStatus status, WGPUErrorType type, WGPUStringView message,
            void* userdata, void*) {
    std::unique_ptr<PopState> state(static_cast<PopState*>(userdata));
    // NoError is the normal outcome; an Aborted/Error status (device gone) is the lost-device
    // path's to report, not a GPU error of this operation.
    if (status != WGPUPopErrorScopeStatus_Success || type == WGPUErrorType_NoError) {
        return;
    }
    const std::string_view text = message.data != nullptr
                                      ? std::string_view{message.data, message.length}
                                      : std::string_view{};
    state->context->errors.record(to_kind(type), state->operation, text);
}

} // namespace

ErrorScopeGuard::ErrorScopeGuard(std::shared_ptr<WebGpuContext> context,
                                 const char* operation) noexcept
    : context_(std::move(context)),
      operation_(operation) {
    for (const WGPUErrorFilter filter : kFilters) {
        wgpuDevicePushErrorScope(context_->device, filter);
    }
}

ErrorScopeGuard::~ErrorScopeGuard() {
    // Pop in reverse push order; each pop reports the first error its scope saw.
    for (std::size_t i = std::size(kFilters); i > 0; --i) {
        WGPUPopErrorScopeCallbackInfo info = WGPU_POP_ERROR_SCOPE_CALLBACK_INFO_INIT;
        info.mode = WGPUCallbackMode_AllowSpontaneous;
        info.callback = on_pop;
        info.userdata1 = new PopState{context_, operation_};
        wgpuDevicePopErrorScope(context_->device, info);
    }
}

} // namespace tessera::rendering::webgpu
