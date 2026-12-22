// SPDX-License-Identifier: MIT

// The ADR-149 switch, scoped to one generate() call like the inline-style resolver: when
// active, the component's bodies leave the header for a non-template core compiled once in
// `<Name>.g.cpp` (emit_core.hpp), and the node walk may emit a fully static subtree as a
// `ComponentTemplateNode` table instead of straight-line construction. Off by default, so every
// existing golden keeps its bytes.
#pragma once

#include <string>
#include <string_view>

namespace tessera::compiler::codegen::internal {

inline bool& data_driven_template_flag() noexcept {
    thread_local bool enabled = false;
    return enabled;
}

[[nodiscard]] inline bool data_driven_template_enabled() noexcept {
    return data_driven_template_flag();
}

// The class that owns the generated bodies and state of `name`: the CRTP base (its injected name,
// ADR-040), or the non-template core (ADR-149) when the switch is active. The core's spelling keeps
// the `Base` part because components share the `gen` namespace's lookup: a component `MapCore`
// beside `Map` must not collide with it.
[[nodiscard]] inline std::string generated_owner_class(std::string_view name) {
    return std::string(name) + (data_driven_template_enabled() ? "BaseCore" : "Base");
}

class DataDrivenTemplateScope {
public:
    explicit DataDrivenTemplateScope(bool enabled) noexcept
        : previous_(data_driven_template_flag()) {
        data_driven_template_flag() = enabled;
    }
    ~DataDrivenTemplateScope() {
        data_driven_template_flag() = previous_;
    }
    DataDrivenTemplateScope(const DataDrivenTemplateScope&) = delete;
    DataDrivenTemplateScope& operator=(const DataDrivenTemplateScope&) = delete;

private:
    bool previous_;
};

} // namespace tessera::compiler::codegen::internal
