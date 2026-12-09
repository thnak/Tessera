// SPDX-License-Identifier: MIT

// The string forms of the by-name controls of the animation runtime (ADR-120 slice 3). The symbol
// overloads in runtime.cpp are the real implementation; these resolve a dynamic name once with
// `find` (never `intern`: a name no animation was started with has no symbol, so it matches
// nothing and allocates nothing) and delegate.

#include "tessera/ui/animation/runtime.hpp"

namespace tessera::ui::animation {

std::size_t AnimationRuntime::pause_target_name(std::uint64_t target, std::string_view name) {
    return pause_target_name(target, style::symbols().find(name));
}

std::size_t AnimationRuntime::resume_target_name(std::uint64_t target, std::string_view name) {
    return resume_target_name(target, style::symbols().find(name));
}

std::size_t AnimationRuntime::stop_target_name(std::uint64_t target, std::string_view name) {
    return stop_target_name(target, style::symbols().find(name));
}

bool AnimationRuntime::restart_target_name(std::uint64_t target, std::string_view name) {
    return restart_target_name(target, style::symbols().find(name));
}

std::size_t AnimationRuntime::stop_target_property(std::uint64_t target,
                                                   std::string_view property) {
    return stop_target_property(target, style::symbols().find(property));
}

AnimationNameState AnimationRuntime::target_name_state(std::uint64_t target,
                                                       std::string_view name) const {
    return target_name_state(target, style::symbols().find(name));
}

} // namespace tessera::ui::animation
