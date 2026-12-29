// SPDX-License-Identifier: MIT

#include "json_fields.hpp"
#include "tessera/appfw/update/manifest.hpp"
#include "tessera/appfw/update/policy.hpp"

#include <utility>

namespace tessera::appfw::update {
namespace {

[[nodiscard]] EnterprisePolicy unreadable(std::string why) {
    EnterprisePolicy policy;
    policy.disabled = true;
    policy.error = std::move(why);
    return policy;
}

} // namespace

EnterprisePolicy parse_policy(std::string_view json) {
    const auto document = harness::parse_json(json, 4);
    if (!document) {
        return unreadable("the policy is not strict JSON");
    }
    JsonFields fields(*document);
    EnterprisePolicy policy;
    const std::uint64_t format = fields.number("policyVersion");
    policy.disabled = fields.flag("disableUpdates", false);
    policy.channel = fields.optional_text("channel");
    policy.source = fields.optional_text("source");
    if (const auto* value = fields.raw("autoApply", false); value != nullptr) {
        policy.auto_apply = value->as_bool();
        if (!policy.auto_apply) {
            return unreadable("autoApply is not a boolean");
        }
    }
    if (!fields.complete() || format != 1 ||
        (!policy.channel.empty() && !valid_token(policy.channel))) {
        return unreadable("the policy has an unknown, missing or malformed field");
    }
    return policy;
}

EnterprisePolicy read_policy_file(hal::FileSystem& files, std::string_view path) {
    if (path.empty()) {
        return {};
    }
    const auto bytes = files.read(path, 64 * 1024);
    if (bytes) {
        return parse_policy(*bytes);
    }
    if (bytes.error().code == hal::FileErrorCode::NotFound) {
        return {};
    }
    return unreadable("the policy file cannot be read");
}

} // namespace tessera::appfw::update
