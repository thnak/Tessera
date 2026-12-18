// SPDX-License-Identifier: MIT

// The name-based behavior attach (docs/specs/behavior-hooks-v1.md section 8): the preview session
// and tests resolve a behavior from its IR registry name. Split from `instance.cpp` so a generated
// component, which attaches named factories (issue #1559), does not pull the registry -- and
// through it every behavior implementation -- into its binary.

#include "tessera/ui/behavior/instance.hpp"
#include "tessera/ui/behavior/registry.hpp"

namespace tessera::ui::behavior {

bool Instance::attach(std::string_view behavior, const Targets& targets, const Services& services,
                      const ArgsView& args) {
    if (!targets.all_attached() || targets.nodes.empty()) {
        return false;
    }
    detach();
    behavior_ = create_behavior(behavior);
    if (!behavior_) {
        return false;
    }
    behavior_->attach(targets, services, args);
    args_hash_ = hash_args(args.values);
    has_hash_ = true;
    return true;
}

bool Instance::attach_untargeted(std::string_view behavior, const Services& services,
                                 const ArgsView& args) {
    detach();
    behavior_ = create_behavior(behavior);
    if (!behavior_) {
        return false;
    }
    behavior_->attach(Targets{}, services, args);
    args_hash_ = hash_args(args.values);
    has_hash_ = true;
    return true;
}

} // namespace tessera::ui::behavior
