# SPDX-License-Identifier: MIT

# Tier 2 lowering (docs/design/jsx-ir-lowering.md section 9). It reads the AST and the analysis
# result and builds the IR, so its core links the front end, the analysis pass, the shared schema
# table and the IR, and nothing else from the project.
#
# Issue #70 splits the library component registry out of the core so the build can generate it from
# `packages/tessera-ui/{Field,Form}.tsx` without a target cycle: the generator links the core, the generated
# translation unit links the generator, and the public `tessera_lowering` combines both.
set(_tessera_lowering_core_sources
    src/binding_lowering.cpp
    src/effect_lowering.cpp
    src/timer_lowering.cpp
    src/view_transition_lowering.cpp
    src/call_lowering.cpp
    src/stdlib_lowering.cpp
    src/stdlib_lowering_namespaces.cpp
    src/call_function_lowering.cpp
    src/dynamic_call_lowering.cpp
    src/dynamic_component_lowering.cpp
    src/dynamic_features.cpp
    src/method_lowering.cpp
    src/component_lowering.cpp
    src/library_attribute_lowering.cpp
    src/form_prevent_default.cpp
    src/component_names.cpp
    src/control_lowering.cpp
    src/callback_forward.cpp
    src/callback_param_inference.cpp
    src/callback_placeholder.cpp
    src/css_module_class_name.cpp
    src/event_lowering.cpp
    src/node_custom_element.cpp
    src/custom_element_records.cpp
    src/expression_lowering.cpp
    src/helper_boundary.cpp
    src/function_lowering.cpp
    src/jsx_expression_lowering.cpp
    src/handler_actions.cpp
    src/context_handler_lowering.cpp
    src/handler_chain.cpp
    src/handler_fetch.cpp
    src/handler_join.cpp
    src/handler_task.cpp
    src/handler_animated.cpp
    src/handler_captures.cpp
    src/handler_captures.cpp
    src/handler_control.cpp
    src/handler_branch.cpp
    src/narrowing.cpp
    src/narrowing_expr.cpp
    src/handler_service.cpp
    src/handler_setter.cpp
    src/handler_preview.cpp
    src/handler_loop.cpp
    src/hook_lowering.cpp
    src/hook_lowering_support.cpp
    src/hook_lookups.cpp
    src/hook_type.cpp
    src/index_lowering.cpp
    src/literal_lowering.cpp
    src/iteration_lowering.cpp
    src/map_lowering.cpp
    src/module_css.cpp
    src/module_lowering.cpp
    src/module_lowering_api.cpp
    src/component_shadowing.cpp
    src/library_inclusion.cpp
    src/library_resolution.cpp
    src/node_alias_attributes.cpp
    src/node_attribute_checks.cpp
    src/node_attributes.cpp
    src/node_overlay.cpp
    src/node_stage.cpp
    src/node_flow_figure.cpp
    src/node_image_sources.cpp
    src/node_lottie.cpp
    src/node_media.cpp
    src/node_markdown.cpp
    src/node_media_props.cpp
    src/node_children.cpp
    src/node_native_field.cpp
    src/windowing.cpp
    src/optimize_stage.cpp
    src/node_children_items.cpp
    src/node_lowering.cpp
    src/node_provider_handler.cpp
    src/presence_lowering.cpp
    src/shared_element_lowering.cpp
    src/observable_lowering.cpp
    src/project_path.cpp
    src/prop_records.cpp
    src/prop_type_lowering.cpp
    src/record_lowering.cpp
    src/record_prop_lowering.cpp
    src/slot_lowering.cpp
    src/spread_lowering.cpp
    src/record_cost.cpp
    src/numeric_warnings.cpp
    src/record_types.cpp
    src/reference_lowering.cpp
    src/reducer_lowering.cpp
    src/resource_lowering.cpp
    src/mutation_lowering.cpp
    src/schema_bridge.cpp
    src/source_span.cpp
    src/store_lowering.cpp
    src/style_lowering.cpp
    src/template_lowering.cpp
    src/type_alias_table.cpp)

add_library(tessera_lowering_core STATIC ${_tessera_lowering_core_sources})

target_include_directories(tessera_lowering_core
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src)

target_link_libraries(tessera_lowering_core PUBLIC
    tessera_jsx_frontend
    tessera_ir
    tessera_react_rules
    tessera_schema
    tessera_css_module
    tessera_stage_catalog)
target_compile_features(tessera_lowering_core PUBLIC cxx_std_23)

# Layering rule of docs/design/jsx-ir-lowering.md section 6: lowering is the only layer that sees
# the AST, the analysis, the shared schema and the IR. Keep the core dependency list closed.
# `tessera_css_module` (issue #463) is allowed because its scan is scene-free: it links only
# `tessera_css_tokenizer`, never the scene graph or the cascade, so the layering rule holds.
get_target_property(_tessera_lowering_core_links tessera_lowering_core LINK_LIBRARIES)
if (NOT _tessera_lowering_core_links STREQUAL
    "tessera_jsx_frontend;tessera_ir;tessera_react_rules;tessera_schema;tessera_css_module;tessera_stage_catalog")
    message(FATAL_ERROR
        "tessera_lowering_core must link exactly tessera_jsx_frontend, tessera_ir, "
        "tessera_react_rules, tessera_schema, tessera_css_module and tessera_stage_catalog, found: "
        "${_tessera_lowering_core_links}")
endif ()

# The build-time bootstrap registry: the generator lowers the library TSX before the generated
# registry exists, so its executable links this empty registry instead of the data it produces.
add_library(tessera_lowering_bootstrap STATIC src/library_components_bootstrap.cpp)
target_include_directories(tessera_lowering_bootstrap
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(tessera_lowering_bootstrap PUBLIC tessera_ir)
target_compile_features(tessera_lowering_bootstrap PUBLIC cxx_std_23)

# The TSX sources are the single source of truth (issue #70): regenerate the IR translation unit
# whenever either file changes. Host builds compile the freshly generated unit and verify that the
# committed copy (which cross-compiling builds consume, because they cannot execute the generator)
# is current. Stale committed data fails the host build rather than silently shipping to mobile.
set(_tessera_library_tsx_dir ${PROJECT_SOURCE_DIR}/packages/tessera-ui)
# ADR-133: Field composes the multi-root FieldLabel and FieldStatus, so they ship beside it.
# ADR-140 section 4 (issue #1800): the registry also carries every linked component the interpreted
# tier's compiled-component allow list needs. The list is the components the genui-spike fixtures
# and the sample dashboards import; a component absent from it is refused by the untrusted profile,
# never lowered from its package source.
set(_tessera_library_tsx
    ${_tessera_library_tsx_dir}/Field.tsx ${_tessera_library_tsx_dir}/Form.tsx
    ${_tessera_library_tsx_dir}/FieldLabel.tsx ${_tessera_library_tsx_dir}/FieldStatus.tsx
    ${_tessera_library_tsx_dir}/FieldArray.tsx ${_tessera_library_tsx_dir}/FieldArrayRow.tsx
    ${_tessera_library_tsx_dir}/Avatar.tsx ${_tessera_library_tsx_dir}/Badge.tsx
    ${_tessera_library_tsx_dir}/Button.tsx ${_tessera_library_tsx_dir}/Card.tsx
    ${_tessera_library_tsx_dir}/Checkbox.tsx ${_tessera_library_tsx_dir}/Chip.tsx
    ${_tessera_library_tsx_dir}/Divider.tsx ${_tessera_library_tsx_dir}/EmptyState.tsx
    ${_tessera_library_tsx_dir}/Heading.tsx ${_tessera_library_tsx_dir}/Icon.tsx
    ${_tessera_library_tsx_dir}/Label.tsx ${_tessera_library_tsx_dir}/List.tsx
    ${_tessera_library_tsx_dir}/ListItem.tsx ${_tessera_library_tsx_dir}/Meter.tsx
    ${_tessera_library_tsx_dir}/ProgressBar.tsx ${_tessera_library_tsx_dir}/Section.tsx
    ${_tessera_library_tsx_dir}/Spinner.tsx ${_tessera_library_tsx_dir}/Stack.tsx
    ${_tessera_library_tsx_dir}/Stat.tsx ${_tessera_library_tsx_dir}/Switch.tsx
    ${_tessera_library_tsx_dir}/Tab.tsx ${_tessera_library_tsx_dir}/Table.tsx
    ${_tessera_library_tsx_dir}/TableCell.tsx ${_tessera_library_tsx_dir}/TableHeadCell.tsx
    ${_tessera_library_tsx_dir}/TableRow.tsx ${_tessera_library_tsx_dir}/TabPanel.tsx
    ${_tessera_library_tsx_dir}/Tabs.tsx ${_tessera_library_tsx_dir}/primitives/Progress.tsx
    ${_tessera_library_tsx_dir}/icons/IconGlyph.tsx)
# The generator resolves relative imports by project-relative path, so the command line passes the
# sources that way (the project root is the working directory). The absolute list above is only for
# CMake's dependency tracking.
set(_tessera_library_tsx_rel
    packages/tessera-ui/Field.tsx packages/tessera-ui/Form.tsx
    packages/tessera-ui/FieldLabel.tsx packages/tessera-ui/FieldStatus.tsx
    packages/tessera-ui/FieldArray.tsx packages/tessera-ui/FieldArrayRow.tsx
    packages/tessera-ui/Avatar.tsx packages/tessera-ui/Badge.tsx
    packages/tessera-ui/Button.tsx packages/tessera-ui/Card.tsx
    packages/tessera-ui/Checkbox.tsx packages/tessera-ui/Chip.tsx
    packages/tessera-ui/Divider.tsx packages/tessera-ui/EmptyState.tsx
    packages/tessera-ui/Heading.tsx packages/tessera-ui/Icon.tsx
    packages/tessera-ui/Label.tsx packages/tessera-ui/List.tsx
    packages/tessera-ui/ListItem.tsx packages/tessera-ui/Meter.tsx
    packages/tessera-ui/ProgressBar.tsx packages/tessera-ui/Section.tsx
    packages/tessera-ui/Spinner.tsx packages/tessera-ui/Stack.tsx
    packages/tessera-ui/Stat.tsx packages/tessera-ui/Switch.tsx
    packages/tessera-ui/Tab.tsx packages/tessera-ui/Table.tsx
    packages/tessera-ui/TableCell.tsx packages/tessera-ui/TableHeadCell.tsx
    packages/tessera-ui/TableRow.tsx packages/tessera-ui/TabPanel.tsx
    packages/tessera-ui/Tabs.tsx packages/tessera-ui/primitives/Progress.tsx
    packages/tessera-ui/icons/IconGlyph.tsx)
set(_tessera_library_manifest ${_tessera_library_tsx_dir}/tessera-package.json)
file(READ ${_tessera_library_manifest} _tessera_library_manifest_json)
string(JSON _tessera_library_package GET "${_tessera_library_manifest_json}" name)
string(JSON _tessera_library_version GET "${_tessera_library_manifest_json}" version)
set(_tessera_library_committed_cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/generated/library_components_generated.cpp)

if (NOT CMAKE_CROSSCOMPILING)
    # The generator executable: the ordinary codegen CLI sources plus the C++ IR writer, linked
    # against the lowering core only. It is deliberately not `tessera_lowering` (which owns the
    # generated data) so the generated source can depend on the generator without a build cycle.
    # `tessera_style` comes with the CLI: it compiles CSS into the blobs codegen embeds (issue #81),
    # and this executable links the same driver sources as `tessera_codegen_cli`.
    add_executable(tessera_library_ir_gen
        ${PROJECT_SOURCE_DIR}/tools/codegen/main.cpp)

    target_link_libraries(tessera_library_ir_gen PRIVATE tessera_codegen_driver tessera_codegen_project)
    target_include_directories(tessera_library_ir_gen PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
    target_link_libraries(tessera_library_ir_gen PRIVATE
        tessera_codegen
        tessera_harness
        tessera_services_manifest
        tessera_ir_ids
        tessera_lowering_core
        tessera_lowering_bootstrap
        tessera_css_module
        tessera_image)

    set(_tessera_library_generated_dir ${CMAKE_CURRENT_BINARY_DIR}/generated)
    set(_tessera_library_generated_cpp
        ${_tessera_library_generated_dir}/library_components_generated.cpp)
    add_custom_command(
        OUTPUT ${_tessera_library_generated_cpp}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_library_generated_dir}
        COMMAND $<TARGET_FILE:tessera_library_ir_gen>
                --emit-library-cpp ${_tessera_library_generated_cpp}
                --library-package ${_tessera_library_package}
                --library-package-version ${_tessera_library_version}
                ${_tessera_library_tsx_rel}
        DEPENDS
            tessera_library_ir_gen
            ${_tessera_library_tsx}
            ${_tessera_library_manifest}
            ${CMAKE_CURRENT_SOURCE_DIR}/src/library_components_generated.hpp
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
        COMMENT "Generating the compiled-component registry IR from packages/tessera-ui"
        VERBATIM)
else ()
    # A cross build cannot execute the host generator; it consumes the committed copy that the host
    # build verifies. There is no hand-built fallback.
    set(_tessera_library_generated_cpp ${_tessera_library_committed_cpp})
endif ()

# The public contract (`library_components.cpp`) plus the generated IR data. The contract object
# and the generated object live in one archive, so the contract's calls resolve inside it.
add_library(tessera_library_components STATIC
    src/library_components.cpp
    ${_tessera_library_generated_cpp})
target_include_directories(tessera_library_components
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(tessera_library_components PUBLIC tessera_ir)
target_compile_features(tessera_library_components PUBLIC cxx_std_23)

# Host builds compare the committed copy with the generated one: the mobile lanes compile the
# committed file, so it must never be stale.
if (NOT CMAKE_CROSSCOMPILING)
    add_custom_target(tessera_library_components_check
        COMMAND ${CMAKE_COMMAND} -E compare_files
                ${_tessera_library_committed_cpp} ${_tessera_library_generated_cpp}
        DEPENDS ${_tessera_library_generated_cpp} ${_tessera_library_committed_cpp}
        COMMENT "Checking committed compiled-component registry IR against packages/tessera-ui"
        VERBATIM)
    add_dependencies(tessera_library_components tessera_library_components_check)
endif ()

# The public lowering target: core pipeline + generated library component registry.
add_library(tessera_lowering INTERFACE)
# `tessera_services_manifest` rides along because every consumer that lowers a project from memory
# (the diagnostics driver, the scene walk, the MCP adapter) also reads the staged
# `ui/services.json` before it analyses (docs/specs/services-manifest-v1.md). It is not part of the
# core's closed list above: the core takes the plain data, never the JSON reader.
# The core calls the registry's contract, and other libraries (the codegen project and driver) link
# the core too, so CMake places the core after the registry on a link line and GNU ld, which
# resolves archives in order, leaves those calls undefined. A rescan group makes the order
# irrelevant; it lists the core's own closed dependency list so those archives stay behind it.
# Only GNU ld on Linux needs it (MSVC, Emscripten and the Apple linker reject or do not need the
# feature), so the other platforms keep the plain list.
if (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT EMSCRIPTEN)
    target_link_libraries(tessera_lowering INTERFACE
        "$<LINK_GROUP:RESCAN,tessera_lowering_core,tessera_library_components,tessera_jsx_frontend,tessera_ir,tessera_react_rules,tessera_schema,tessera_css_module,tessera_css_tokenizer,tessera_stage_catalog>"
        tessera_services_manifest)
else ()
    target_link_libraries(tessera_lowering INTERFACE
        tessera_lowering_core
        tessera_library_components
        tessera_services_manifest)
endif ()
