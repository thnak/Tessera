// SPDX-License-Identifier: MIT

#pragma once

// Built only by the wasm-webgpu preset (Emscripten); see webgpu_internal.hpp.

#include "webgpu_internal.hpp"

namespace tessera::rendering::webgpu {

// Pushes Validation, OutOfMemory and Internal error scopes on the device for its lifetime and pops
// them on destruction. Each pop resolves later (WebGPU is asynchronous) and records into the
// context's GpuErrorLog; the callback holds a shared reference to the context, so it is safe even
// if the device is destroyed first. Never blocks and never throws, so it is safe on the UI thread.
//
// Scopes are a per-device stack: guards must nest (RAII on one thread does), and none may be held
// across a point where another guard opens and outlives it.
class ErrorScopeGuard {
public:
    ErrorScopeGuard(std::shared_ptr<WebGpuContext> context, const char* operation) noexcept;
    ~ErrorScopeGuard();
    ErrorScopeGuard(const ErrorScopeGuard&) = delete;
    ErrorScopeGuard& operator=(const ErrorScopeGuard&) = delete;

private:
    std::shared_ptr<WebGpuContext> context_;
    const char* operation_;
};

} // namespace tessera::rendering::webgpu
