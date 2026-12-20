// SPDX-License-Identifier: MIT

#include "genui_service.hpp"
#include "genui_trust.hpp"

#include <utility>

namespace tessera::genui_spike {

void ServiceBroker::register_service(std::string registry_id, HostService& service) {
    services_[std::move(registry_id)] = &service;
}

HostService* ServiceBroker::service_for(const compiler::ir::Component& component,
                                        const std::string& svc_id, std::string& registry_id) const {
    for (const compiler::ir::Service& declared : component.services) {
        if (declared.id != svc_id) {
            continue;
        }
        registry_id = declared.registry_id;
        const auto found = services_.find(registry_id);
        return found == services_.end() ? nullptr : found->second;
    }
    return nullptr;
}

void ServiceBroker::on_call(Instance& instance, const std::string& target,
                            const std::string& method, const std::vector<eval::Value>& args) {
    (void)invoke(instance, target, method, args);
}

std::expected<eval::Value, std::string>
ServiceBroker::request(Instance& instance, const std::string& target, const std::string& method,
                       const std::vector<eval::Value>& args) {
    return invoke(instance, target, method, args);
}

std::expected<eval::Value, std::string>
ServiceBroker::invoke(Instance& instance, const std::string& target, const std::string& method,
                      const std::vector<eval::Value>& args) {
    CallRecord record;
    record.instance = instance_;
    record.method = method;
    record.args = args;
    HostService* service = service_for(instance.component(), target, record.service);
    const auto granted = grant_.methods.find(record.service);
    // ADR-140 section 6: the unit's fixed profile decides how the call is authorized, so a host
    // cannot widen a unit by constructing the broker differently. Untrusted requires a per-method
    // grant (BrokerGrants); trusted uses the app's services by manifest type (ManifestDirect), so
    // the front end's type check is the authorization and the grant carries only the frame budget.
    const ServiceAccess access = policy_for(instance.unit()->profile).services;
    if (service == nullptr) {
        record.refusal_code = "GENUI_SERVICE_UNREGISTERED";
        record.refusal = "no service is registered for " + target;
    } else if (access == ServiceAccess::BrokerGrants &&
               (granted == grant_.methods.end() || !granted->second.contains(method))) {
        record.refusal_code = "GENUI_SERVICE_DENIED";
        record.refusal = "method " + method + " is not granted";
    } else if (++calls_this_frame_ > grant_.max_calls_per_frame) {
        record.refusal_code = "GENUI_SERVICE_BUDGET";
        record.refusal = "the per-frame call budget is spent";
    } else {
        record.allowed = true;
        auto result = service->call(method, args);
        if (result) {
            record.result = *result;
        } else {
            record.error = result.error();
        }
        log_.push_back(std::move(record));
        return result;
    }
    std::string refusal = record.refusal;
    log_.push_back(std::move(record));
    return std::unexpected(std::move(refusal));
}

void ServiceBroker::sync(Instance& instance) {
    calls_this_frame_ = 0;
    for (const compiler::ir::Observable& observable : instance.component().observables) {
        std::string registry_id;
        HostService* service = service_for(instance.component(), observable.service, registry_id);
        if (service == nullptr) {
            continue;
        }
        const std::uint64_t version = service->version(observable.member);
        const auto seen = seen_.find(observable.id);
        if (seen != seen_.end() && seen->second == version) {
            continue;
        }
        seen_[observable.id] = version;
        if (auto value = service->read(observable.member)) {
            if (instance.publish(observable.id, std::move(*value))) {
                ++published_;
            }
        }
    }
}

} // namespace tessera::genui_spike
