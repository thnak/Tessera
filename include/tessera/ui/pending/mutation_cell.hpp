// SPDX-License-Identifier: MIT
//
// `MutationCell`: the generated component's half of a `useMutation` (ADR-115, issue #1525,
// docs/specs/query-v1.md section 3). One cell per mutation holds only what the component must
// guard itself, whether a call is in flight; the pending/error values the view reads are ordinary
// generated state cells, so every binding, effect dependency and dirty bit works as for any state.
//
// The cell talks to a service through two optional members, in the way `ResourceProvider` does:
//
//   void mutate(std::string_view method, std::string_view args, MutationDone done);
//   void invalidate(std::string_view method);
//
// `args` is the canonical `ResourceKey` encoding of the call's arguments (one field per manifest
// parameter), `done` is called exactly once, on the UI thread, possibly before `mutate` returns.
// `tessera::appfw::MutationPort` implements both over `QueryClient`/`Mutation`.
//
// A late completion after `reset()` or after the cell is destroyed is dropped: the callback the
// service holds only reaches the component through a shared flag the cell closes.
#pragma once

#include <concepts>
#include <functional>
#include <memory>
#include <string_view>
#include <utility>

namespace tessera::ui::pending {

// `ok` is true for a success; `error` is the failure code otherwise (a view valid for the call).
using MutationDone = std::function<void(bool ok, std::string_view error)>;

template<typename Service>
concept MutationProvider =
    requires(Service& service, std::string_view method, std::string_view args, MutationDone done) {
        { service.mutate(method, args, std::move(done)) } -> std::same_as<void>;
    };

template<typename Service>
concept InvalidatingProvider = requires(Service& service, std::string_view method) {
    { service.invalidate(method) } -> std::same_as<void>;
};

// Marks the queries `method` reads as stale on a service that supports it; a no-op otherwise, so
// a component keeps compiling against a service that has no query layer.
template<typename Service> void provided_invalidate(Service& service, std::string_view method) {
    if constexpr (InvalidatingProvider<Service>) {
        service.invalidate(method);
    } else {
        (void)service;
        (void)method;
    }
}

class MutationCell {
public:
    MutationCell() = default;
    ~MutationCell() {
        close();
    }
    MutationCell(const MutationCell&) = delete;
    MutationCell& operator=(const MutationCell&) = delete;
    MutationCell(MutationCell&&) noexcept = default;
    MutationCell& operator=(MutationCell&& other) noexcept {
        if (this != &other) {
            close();
            core_ = std::move(other.core_);
        }
        return *this;
    }

    [[nodiscard]] bool in_flight() const noexcept {
        return core_ != nullptr && core_->in_flight;
    }

    // Starts one call. Refused (nothing runs) while another is in flight, so a double click never
    // sends a non-idempotent request twice. `finish(ok, error)` runs once when the service
    // completes; a service without `mutate` completes at once with `mutation_unavailable`.
    template<typename Service, typename Finish>
    void start(Service& service, std::string_view method, std::string_view args, Finish finish) {
        if (core_ == nullptr) {
            core_ = std::make_shared<Core>();
        }
        if (core_->in_flight) {
            return;
        }
        core_->in_flight = true;
        MutationDone done = [core = core_,
                             finish = std::move(finish)](bool ok, std::string_view error) mutable {
            if (!core->open || !core->in_flight) {
                return; // abandoned by reset()/destruction, or completed twice
            }
            core->in_flight = false;
            finish(ok, error);
        };
        if constexpr (MutationProvider<Service>) {
            service.mutate(method, args, std::move(done));
        } else {
            (void)method;
            (void)args;
            done(false, "mutation_unavailable");
        }
    }

    // Abandons a call in flight: its completion is dropped and the cell is idle again.
    void reset() {
        close();
        core_ = std::make_shared<Core>();
    }

private:
    struct Core {
        bool open = true;
        bool in_flight = false;
    };

    void close() noexcept {
        if (core_ != nullptr) {
            core_->open = false;
        }
    }

    std::shared_ptr<Core> core_;
};

} // namespace tessera::ui::pending
