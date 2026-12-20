// SPDX-License-Identifier: MIT

#pragma once

#include "genui_instance.hpp"
#include "tessera/compiler/services/manifest_types.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::genui_spike {

// A service the host implements and registers with the broker (ADR-122 decision 5). Values cross as
// the evaluator's plain `Value` (numbers, strings, booleans, lists, records): nothing here holds a
// pointer into the sandbox, and nothing the sandbox holds reaches the service.
class HostService {
public:
    virtual ~HostService() = default;
    // The current value of observable `member`; nothing for a member the service does not have.
    [[nodiscard]] virtual std::optional<eval::Value> read(std::string_view member) const = 0;
    // Bumps whenever `read(member)` would answer differently; the broker publishes on a change.
    [[nodiscard]] virtual std::uint64_t version(std::string_view member) const = 0;
    // A method call from a handler. The result is the service's own business; the sandbox sees only
    // what the service publishes through an observable (the evaluator's sink returns nothing).
    virtual std::expected<eval::Value, std::string> call(std::string_view method,
                                                         const std::vector<eval::Value>& args) = 0;
};

// What a sandbox may reach: the granted methods per manifest service id. A method not listed is
// refused at call time even though the front end already rejected it (defense in depth).
struct Grant {
    std::map<std::string, std::set<std::string>> methods;
    // Calls one frame may make through `on_call`; the counter resets in `sync`.
    std::size_t max_calls_per_frame = 8;
};

struct CallRecord {
    std::string instance;
    std::string service; // the manifest id
    std::string method;
    std::vector<eval::Value> args;
    bool allowed = false;
    std::string refusal; // why it was refused, empty when allowed
    // The named denial (ADR-140 section 6, issue #1801): GENUI_SERVICE_UNREGISTERED,
    // GENUI_SERVICE_DENIED or GENUI_SERVICE_BUDGET; empty when the call was allowed.
    std::string refusal_code;
    std::optional<eval::Value> result;
    std::string error; // the service's error text when the call failed
};

// The capability broker of one sandbox instance: the evaluator's `callService` sink and the
// frame-boundary publisher of observables. The prototype's whole channel is this class.
class ServiceBroker final : public ServiceChannel {
public:
    ServiceBroker(std::string instance_id, Grant grant)
        : instance_(std::move(instance_id)),
          grant_(std::move(grant)) {}

    // Registers the implementation of manifest service `registry_id` (`demo.orders`).
    void register_service(std::string registry_id, HostService& service);

    void on_call(Instance& instance, const std::string& target, const std::string& method,
                 const std::vector<eval::Value>& args) override;
    // The awaited form (ServiceChannel::request): the same checks, budget and log; the host
    // service's result, or the refusal or error text, comes back to the effect that awaited it.
    [[nodiscard]] std::expected<eval::Value, std::string>
    request(Instance& instance, const std::string& target, const std::string& method,
            const std::vector<eval::Value>& args) override;
    // Publishes every observable of the instance's component whose service version moved since the
    // last sync (all of them on the first), and resets the per-frame call budget.
    void sync(Instance& instance) override;

    [[nodiscard]] const std::vector<CallRecord>& log() const noexcept {
        return log_;
    }
    [[nodiscard]] std::size_t published() const noexcept {
        return published_;
    }

private:
    std::expected<eval::Value, std::string> invoke(Instance& instance, const std::string& target,
                                                   const std::string& method,
                                                   const std::vector<eval::Value>& args);
    [[nodiscard]] HostService* service_for(const compiler::ir::Component& component,
                                           const std::string& svc_id,
                                           std::string& registry_id) const;

    std::string instance_;
    Grant grant_;
    std::map<std::string, HostService*> services_;
    std::map<std::string, std::uint64_t> seen_; // observable id -> version last published
    std::vector<CallRecord> log_;
    std::size_t calls_this_frame_ = 0;
    std::size_t published_ = 0;
};

} // namespace tessera::genui_spike
