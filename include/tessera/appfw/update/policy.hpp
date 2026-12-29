// SPDX-License-Identifier: MIT
//
// Enterprise policy (issue #1862): an administrator turns updates off, pins the channel or points
// at an internal source. Linux: /etc/tessera/<app id>/update-policy.json. Windows:
// HKLM\SOFTWARE\Policies\Tessera\<app id>. A policy that exists and cannot be understood turns
// updates off. Policy never changes which keys are trusted.
#pragma once

#include "tessera/hal/filesystem.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace tessera::appfw::update {

struct EnterprisePolicy {
    bool disabled = false;
    std::string channel; // pinned when not empty
    std::string source;  // replaces the app's location when not empty
    std::optional<bool> auto_apply;
    std::string error; // why `disabled` was forced
};

// {"policyVersion":1,"disableUpdates":true,"channel":"stable","source":"…","autoApply":false}
[[nodiscard]] EnterprisePolicy parse_policy(std::string_view json);
// `path` empty: no file, so no policy.
[[nodiscard]] EnterprisePolicy read_policy_file(hal::FileSystem& files, std::string_view path);
// The platform's policy location for this app.
[[nodiscard]] EnterprisePolicy system_policy(hal::FileSystem& files, std::string_view app_id);

} // namespace tessera::appfw::update
