// SPDX-License-Identifier: MIT

#include "tessera/hal/environment_registry.hpp"

namespace tessera::hal {

std::shared_ptr<EnvironmentRegistry> create_native_environment_registry() {
    return nullptr;
}

} // namespace tessera::hal
