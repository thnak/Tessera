// SPDX-License-Identifier: MIT

#include "storage_cancel.hpp"

#include <utility>

namespace tessera::appfw::detail {

bool TokenFileCancellation::set_cancel_callback(void* context, void (*callback)(void*)) noexcept {
    if (registration_.has_value() || context == nullptr || callback == nullptr ||
        token_.cancelled()) {
        return false;
    }
    try {
        runtime::CancellationRegistration registration =
            token_.on_cancel([context, callback] { callback(context); });
        if (!registration.active()) {
            return false;
        }
        registration_.emplace(std::move(registration));
        return true;
    } catch (...) {
        return false;
    }
}

void TokenFileCancellation::clear_cancel_callback() noexcept {
    if (registration_.has_value()) {
        // Unregisters and waits for a callback already running, so the caller's context can be
        // destroyed immediately after this returns.
        registration_.reset();
    }
}

} // namespace tessera::appfw::detail
