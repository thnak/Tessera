// SPDX-License-Identifier: MIT

// The ADR-149 Phase 0 switch, scoped to one generate() call like the inline-style resolver: when
// active, the node walk may emit a fully static subtree as a `ComponentTemplateNode` table instead
// of straight-line construction. Off by default, so every existing golden keeps its bytes.
#pragma once

namespace tessera::compiler::codegen::internal {

inline bool& data_driven_template_flag() noexcept {
    thread_local bool enabled = false;
    return enabled;
}

[[nodiscard]] inline bool data_driven_template_enabled() noexcept {
    return data_driven_template_flag();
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
