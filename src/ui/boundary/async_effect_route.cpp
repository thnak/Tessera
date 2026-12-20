// SPDX-License-Identifier: MIT

// See async_effect_route.hpp.

#include "tessera/ui/boundary/async_effect_route.hpp"

#include <string>
#include <utility>

namespace tessera::ui::boundary {
namespace {

// Stable report code for the failure source; the effect id and text follow in the message.
constexpr std::string_view kCode = "async_effect";

} // namespace

AsyncEffectFailureRoute::AsyncEffectFailureRoute(BoundaryTable& table, BoundaryId owner,
                                                 double now_seconds) noexcept
    : table_(table),
      owner_(owner),
      now_seconds_(now_seconds) {}

void AsyncEffectFailureRoute::sink(void* context, std::string_view effect,
                                   std::string_view message) noexcept {
    if (context == nullptr) {
        return;
    }
    static_cast<AsyncEffectFailureRoute*>(context)->report(effect, message);
}

void AsyncEffectFailureRoute::report(std::string_view effect, std::string_view message) noexcept {
    try {
        // Keep the failing effect beside its text; cap both here as well as in `report_async`, so
        // an unexpectedly long id or message cannot drive a large allocation first.
        const std::string_view effect_text = effect.substr(0, kMaxCodeBytes);
        const std::string_view message_text = message.substr(0, kMaxMessageBytes);
        std::string text;
        text.reserve(effect_text.size() + 2 + message_text.size());
        text.append(effect_text);
        text.append(": ");
        text.append(message_text);
        Error error;
        error.code = std::string(kCode);
        error.message = std::move(text);
        // The live generation keeps a report from an effect that is still mounted catching; a
        // removed boundary is dropped by `report_async` rather than resurrecting a dead subtree.
        const BoundaryState* state = table_.state(owner_);
        const std::uint64_t generation = state != nullptr ? state->generation : 0;
        (void)table_.report_async(owner_, generation, std::move(error), now_seconds_);
    } catch (...) {
        // `report_failure` is `noexcept` and runs inside the frame loop: an allocation failure in
        // the route must not become an exception on the UI thread.
    }
}

} // namespace tessera::ui::boundary
