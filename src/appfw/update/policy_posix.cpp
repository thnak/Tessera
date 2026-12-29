// SPDX-License-Identifier: MIT

#include "tessera/appfw/update/manifest.hpp"
#include "tessera/appfw/update/policy.hpp"

#include <string>

namespace tessera::appfw::update {

EnterprisePolicy system_policy(hal::FileSystem& files, std::string_view app_id) {
    if (!valid_token(app_id)) {
        return {};
    }
    return read_policy_file(files, "/etc/tessera/" + std::string(app_id) + "/update-policy.json");
}

} // namespace tessera::appfw::update
