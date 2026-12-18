// SPDX-License-Identifier: MIT

#include "dynamic_features.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace tessera::compiler::lowering::internal {

void collect_dynamic_features(LoweredModule& module, std::span<const ModuleSource> sources) {
    for (const ModuleSource& source : sources) {
        if (source.module != nullptr) {
            module.dynamic_features.insert(module.dynamic_features.end(),
                                           source.module->dynamic_features.begin(),
                                           source.module->dynamic_features.end());
        }
        if (source.analysis != nullptr) {
            module.dynamic_features.insert(module.dynamic_features.end(),
                                           source.analysis->dynamic_features.begin(),
                                           source.analysis->dynamic_features.end());
        }
    }
    std::sort(module.dynamic_features.begin(), module.dynamic_features.end());
    module.dynamic_features.erase(
        std::unique(module.dynamic_features.begin(), module.dynamic_features.end()),
        module.dynamic_features.end());
}

} // namespace tessera::compiler::lowering::internal
