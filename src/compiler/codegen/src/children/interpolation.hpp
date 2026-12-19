// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"
#include "events/emit_controlled.hpp"
#include "expr/value_ops.hpp"
#include "plan/emit_dynamic.hpp"

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Text interpolation and the generated update path (docs/design/compiler.md section 11). The value
// typing/hash helpers live in value_ops.hpp so the keyed-list item content pass shares them.
namespace tessera::compiler::codegen::internal {

// Emits the per-file `format_value` helpers into the generated .cpp (anonymous namespace).
void emit_format_helpers(CppWriter& writer);

// Emits `<Name>::apply_state()`: the instance props first, then the form controller's Field
// refresh, then the dynamic child-set groups, then interpolated text and metadata, then the
// controlled-editor sync. `has_props` emits the `apply_props()` call that refreshes the declared
// props of the owned component instances.
[[nodiscard]] bool emit_apply_state(CppWriter& writer, const ir::Component& component,
                                    std::span<const ir::RecordType> records,
                                    const std::vector<DynamicText>& text_entries,
                                    const std::vector<DynamicMetadata>& metadata_entries,
                                    const std::vector<ControlledInput>& controlled_inputs,
                                    const DynamicPlan& plan, const FormPlan& forms, bool has_props,
                                    bool has_custom_elements, std::string& error,
                                    std::span<const ComponentInstance> instances = {});

} // namespace tessera::compiler::codegen::internal
