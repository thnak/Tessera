// SPDX-License-Identifier: MIT

#include "tessera/appfw/update/engine.hpp"

namespace tessera::appfw::update {

void apply_policy(const EnterprisePolicy& policy, EngineConfig& config, SourceConfig& source) {
    config.install.enabled = config.install.enabled && !policy.disabled;
    if (!policy.channel.empty()) {
        // The administrator's choice is the consent a move to a less stable channel needs.
        config.target_channel = policy.channel;
        config.channel_consent = true;
    }
    if (!policy.source.empty()) {
        source.location = policy.source;
        source.from_policy = true;
    }
    if (policy.auto_apply) {
        config.auto_apply = *policy.auto_apply;
    }
}

} // namespace tessera::appfw::update
