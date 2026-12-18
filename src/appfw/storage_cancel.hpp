// SPDX-License-Identifier: MIT
//
// Private bridge from `runtime::CancellationToken` to `hal::FileCancellation` (issue #1859,
// ADR-147 decision 2). The HAL file-system library stays a leaf (no runtime dependency), so the
// storage module supplies this adapter per worker operation; it is only ever constructed on the
// I/O worker, never on the UI thread.

#pragma once

#include "tessera/hal/filesystem.hpp"
#include "tessera/runtime/async.hpp"

#include <optional>

namespace tessera::appfw::detail {

class TokenFileCancellation final : public hal::FileCancellation {
public:
    explicit TokenFileCancellation(const runtime::CancellationToken& token) noexcept
        : token_(token) {}
    ~TokenFileCancellation() override {
        clear_cancel_callback();
    }

    TokenFileCancellation(const TokenFileCancellation&) = delete;
    TokenFileCancellation& operator=(const TokenFileCancellation&) = delete;

    [[nodiscard]] bool cancelled() const noexcept override {
        return token_.cancelled();
    }

    // Registers a runtime cancellation callback so an OS primitive can interrupt a blocked call.
    // `noexcept` because HAL's interface is noexcept; a refused registration simply leaves the
    // chunk-boundary `cancelled()` checks as the fallback.
    [[nodiscard]] bool set_cancel_callback(void* context,
                                           void (*callback)(void*)) noexcept override;
    void clear_cancel_callback() noexcept override;

private:
    const runtime::CancellationToken& token_;
    std::optional<runtime::CancellationRegistration> registration_;
};

} // namespace tessera::appfw::detail
