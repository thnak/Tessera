// SPDX-License-Identifier: MIT

#include "tessera/appfw/query_mutation_port.hpp"

#include <utility>

namespace tessera::appfw {

std::expected<void, runtime::DataError> MutationPort::add(std::string method, RequestBuilder build,
                                                          MutationSpec spec) {
    if (method.empty() || !build) {
        return std::unexpected(
            runtime::DataError{"invalid_mutation", "a mutation needs a method and a builder"});
    }
    auto entry = std::make_unique<Entry>();
    Entry* const raw = entry.get();
    // The caller's own callbacks still run; the port's completion follows them.
    spec.on_success = [raw, inner = std::move(spec.on_success)](const NetResponse& response) {
        if (inner) {
            inner(response);
        }
        if (Done done = std::exchange(raw->done, nullptr)) {
            done(true, {});
        }
    };
    spec.on_error = [raw, inner = std::move(spec.on_error)](const runtime::DataError& error) {
        if (inner) {
            inner(error);
        }
        if (Done done = std::exchange(raw->done, nullptr)) {
            done(false, error.code);
        }
    };
    auto made = client_->make_mutation(std::move(spec));
    if (!made.has_value()) {
        return std::unexpected(std::move(made.error()));
    }
    entry->method = std::move(method);
    entry->build = std::move(build);
    entry->mutation = std::move(*made);
    entries_.push_back(std::move(entry));
    return {};
}

void MutationPort::set_invalidation(std::string method, QueryMatcher matcher) {
    invalidations_.push_back(Invalidation{std::move(method), std::move(matcher)});
}

void MutationPort::mutate(std::string_view method, std::string_view args, Done done) {
    for (const auto& entry : entries_) {
        if (entry->method != method) {
            continue;
        }
        if (entry->mutation.state().pending() || entry->done) {
            done(false, "busy");
            return;
        }
        auto request = entry->build(args);
        if (!request.has_value()) {
            done(false, "invalid_arguments");
            return;
        }
        entry->done = std::move(done);
        if (!entry->mutation.mutate(std::move(*request))) {
            // Refused by the service: no callback ran, the state carries the reason.
            Done refused = std::exchange(entry->done, nullptr);
            const auto& error = entry->mutation.state().error;
            refused(false, error.has_value() ? std::string_view(error->code)
                                             : std::string_view("refused"));
        }
        return;
    }
    done(false, "unknown_mutation");
}

void MutationPort::invalidate(std::string_view method) {
    for (const Invalidation& invalidation : invalidations_) {
        if (invalidation.method == method) {
            (void)client_->invalidate(invalidation.matcher);
        }
    }
}

} // namespace tessera::appfw
