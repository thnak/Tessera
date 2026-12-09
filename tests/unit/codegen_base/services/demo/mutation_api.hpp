// SPDX-License-Identifier: MIT
//
// A `MutationProvider` service for the `useMutation` fixture (ADR-115, issue #1525): a component
// that declares `useService<demo::MutationApi>()` and `useMutation(api.saveItem, ...)` hands this
// service the canonical argument key of each call and gets one completion back. The fake records
// the calls and lets the test complete them, so ordering is deterministic.

#pragma once

#include "tessera/appfw/service_id.hpp"
#include "tessera/ui/pending/mutation_cell.hpp"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace demo {

class MutationApi {
public:
    static constexpr tessera::appfw::ServiceId kServiceId =
        tessera::appfw::service_id("demo.mutation-api");
    virtual ~MutationApi() = default;
    virtual void mutate(std::string_view method, std::string_view args,
                        tessera::ui::pending::MutationDone done) = 0;
    virtual void invalidate(std::string_view method) = 0;
};

class FakeMutationApi final : public MutationApi {
public:
    void mutate(std::string_view method, std::string_view args,
                tessera::ui::pending::MutationDone done) override {
        calls.emplace_back(std::string(method), std::string(args));
        pending_done_ = std::move(done);
    }
    void invalidate(std::string_view method) override {
        invalidated.emplace_back(method);
    }
    // Completes the call in flight, as the network would.
    void complete(bool ok, std::string_view error = {}) {
        if (pending_done_) {
            tessera::ui::pending::MutationDone done = std::move(pending_done_);
            pending_done_ = nullptr;
            done(ok, error);
        }
    }

    std::vector<std::pair<std::string, std::string>> calls;
    std::vector<std::string> invalidated;

private:
    tessera::ui::pending::MutationDone pending_done_;
};

} // namespace demo
