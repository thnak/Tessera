// SPDX-License-Identifier: MIT

// ADR-149 decision item 2 (issue #1893, behind `CodegenOptions::data_driven_template`): the
// component core as a non-template class.
//
// <Name>.g.hpp declares `gen::<Name>BaseCore` (state, props, member declarations), the slot table
// `gen::<Name>BaseSlots` and the thin CRTP layer `gen::<Name>Base<Self>` over them. <Name>.g.cpp
// defines the core's members once and holds the build-time names.
//
// The developer class still derives from `gen::<Name>Base<Self>` (ADR-040): the base fills the slot
// table with one function per `bind::` id, and the core calls the developer's members through it.

#pragma once

#include "core/codegen_internal.hpp"

#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {

// Builds both files from the legacy header/source texts, like `emit_generated_base`.
[[nodiscard]] bool emit_generated_core(const ir::Component& component,
                                       const std::vector<const ir::Binding*>& bindings,
                                       const std::string& legacy_header,
                                       const std::string& legacy_source, GeneratedFile& header,
                                       GeneratedFile& source, std::string& error,
                                       LineMapMarkers* markers = nullptr);

} // namespace tessera::compiler::codegen::internal
