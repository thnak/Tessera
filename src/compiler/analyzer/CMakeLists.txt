# SPDX-License-Identifier: MIT

# Own JSX/TSX front end (ADR-036). Portable C++ only: no OS, thread or filesystem calls, so the
# same library links into the native compiler and the Wasm designer engine.
add_library(tessera_jsx_frontend STATIC
    src/ast.cpp
    src/diagnostic.cpp
    src/lexer.cpp
    src/lexer_literals.cpp
    src/jsx_text.cpp
    src/json.cpp
    src/hook_manifest.cpp
    src/hook_inventory.cpp
    src/parser.cpp
    src/parser_expr.cpp
    src/parser_jsx.cpp
    src/parser_jsx_attributes.cpp
    src/parser_primary.cpp
    src/parser_arrow.cpp
    src/parser_arrow_patterns.cpp
    src/parser_async.cpp
    src/parser_try.cpp
    src/parser_literals.cpp
    src/parser_collections.cpp
    src/parser_entries.cpp
    src/parser_handler_sugar.cpp
    src/parser_switch.cpp
    src/parser_accumulation.cpp
    src/parser_type.cpp
    src/parser_type_queries.cpp
    src/parser_type_expand.cpp
    src/parser_type_generics.cpp
    src/parser_type_decls.cpp
    src/parser_lazy.cpp
    src/parser_module.cpp
    src/parser_module_items.cpp
    src/parser_component.cpp
    src/parser_return.cpp
    src/parser_statement.cpp
    src/parser_string_types.cpp
    src/parser_guard.cpp
    src/parser_helper.cpp
    src/parser_script.cpp
    src/helper_expansion.cpp
    src/helper_inline.cpp
    src/helper_substitute.cpp
    src/parser_memo.cpp
    src/parser_number_hint.cpp
    src/parser_reducer.cpp
    src/parser_hook.cpp
    src/hook_expansion.cpp
    src/shim_expansion.cpp
    src/shim_import_bindings.cpp
    src/shim_store.cpp
    src/shim_store_rewrite.cpp
    src/shim_i18n.cpp
    src/i18next_import.cpp
    src/shim_i18n_key.cpp
    src/shim_i18n_message.cpp
    src/shim_blocker.cpp
    src/shim_query.cpp
    src/shim_timers.cpp
    src/shim_forms.cpp
    src/shim_forms_actions.cpp
    src/shim_forms_widgets.cpp
    src/shim_forms_jsx.cpp
    src/shim_forms_data.cpp
    src/form_controls.cpp
    src/form_initial.cpp
    src/shim_field_array.cpp
    src/shim_field_array_rows.cpp
    src/shim_field_array_data.cpp
    src/shim_forms_text.cpp
    src/forms_codemod.cpp
    src/shim_forms_zod.cpp
    src/shim_location.cpp
    src/shim_navigate.cpp
    src/shim_navigator.cpp
    src/shim_search_params.cpp
    src/shim_navlink.cpp
    src/shim_outlet_context.cpp
    src/shim_outlet_hook.cpp
    src/shim_routes.cpp
    src/shim_unify.cpp
    src/dom_substitutes.cpp
    src/dom_storage.cpp
    src/dom_queries.cpp
    src/async_effects.cpp
    src/shim_table.cpp
    src/svg_attributes.cpp
    src/svg_defs.cpp
    src/svg_dynamic.cpp
    src/svg_geometry.cpp
    src/svg_gradients.cpp
    src/svg_gradient_parse.cpp
    src/svg_transform.cpp
    src/svg_path_attrs.cpp
    src/svg_text.cpp
    src/svg_picture.cpp
    src/svg_rewrite.cpp
    src/svg_shapes.cpp
    src/hook_expansion_call.cpp
    src/hook_expansion_bind.cpp
    src/hook_expansion_clone.cpp
    src/hook_expansion_substitute.cpp
    src/module_dump.cpp
    src/parser_rules.cpp
    src/bind_pairing.cpp
    src/ast_dump.cpp
    src/source_map.cpp
    src/utf8.cpp)

target_include_directories(tessera_jsx_frontend
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        # The shared image decode-capability table (`tessera/compiler/image_capabilities.hpp`,
        # #1299/#1359) lives at the repository include root; the front end links no IR library,
        # so it names the directory directly (the same header-only shared-rule pattern as
        # `tessera/compiler/spelling.hpp` on tessera_ir).
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>)

target_compile_features(tessera_jsx_frontend PUBLIC cxx_std_23)

# The built-in hook inventory is embedded in the front end (issue #1559): one table of every hook
# name the compiler recognizes, for rules, the project allowlist and used-hook reporting. Embedded
# as a raw string literal the same way the rules embed the hook manifest.
set(TESSERA_HOOKS_INVENTORY_JSON
    "${PROJECT_SOURCE_DIR}/src/compiler/analyzer/hooks-inventory.json")
file(READ "${TESSERA_HOOKS_INVENTORY_JSON}" TESSERA_HOOKS_INVENTORY_TEXT)
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/src/hooks_inventory_text.inc.in"
    "${CMAKE_CURRENT_BINARY_DIR}/hooks_inventory_text.inc"
    @ONLY)
target_include_directories(tessera_jsx_frontend PRIVATE ${CMAKE_CURRENT_BINARY_DIR})

# The deterministic limits/stress corpus (docs/design/security.md section 3). It is registered
# here, next to the limits it exercises, so this lane does not depend on tests/unit/CMakeLists.txt;
# the source still lives with the other front-end tests. enable_testing() is idempotent and makes
# CTest pick this subdirectory's test list up even though the root enables testing later.
if (TESSERA_BUILD_TESTS)
    enable_testing()
    add_executable(compiler_limits_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/compiler_limits_tests.cpp)
    target_include_directories(compiler_limits_tests PRIVATE ${PROJECT_SOURCE_DIR}/include)
    target_link_libraries(compiler_limits_tests PRIVATE tessera_jsx_frontend)
    add_test(NAME compiler_limits COMMAND compiler_limits_tests)

    # The diagnostic-code registry golden: one fixture per stable code, the committed golden, and
    # a source scan for codes that have no fixture or skip entry. Registered here for the same
    # reason as the limits corpus: the lane owns its test list, the source lives with the other
    # front-end tests.
    #
    # The registry spans the front end and the Tier-1 rules (the `TESSERA_REACT_*` checks that are
    # not parser-level), so this test links both stages. The analyzer library itself still links
    # only the front end: the rules edge is test-only.
    add_executable(jsx_diagnostics_registry_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/jsx_diagnostics_registry_tests.cpp)
    target_include_directories(jsx_diagnostics_registry_tests PRIVATE ${PROJECT_SOURCE_DIR}/include)
    target_link_libraries(jsx_diagnostics_registry_tests PRIVATE
        tessera_jsx_frontend
        tessera_react_rules)
    target_compile_definitions(jsx_diagnostics_registry_tests PRIVATE
        TESSERA_COMPILER_SOURCE_DIR="${PROJECT_SOURCE_DIR}/src/compiler"
        TESSERA_JSX_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/jsx")
    add_test(NAME jsx_diagnostics_registry COMMAND jsx_diagnostics_registry_tests)

    add_executable(hook_manifest_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/hook_manifest_tests.cpp)
    target_include_directories(hook_manifest_tests PRIVATE ${PROJECT_SOURCE_DIR}/include)
    target_link_libraries(hook_manifest_tests PRIVATE tessera_jsx_frontend)
    target_compile_definitions(hook_manifest_tests PRIVATE
        TESSERA_HOOKS_MANIFEST="${CMAKE_CURRENT_SOURCE_DIR}/hooks-manifest.json")
    add_test(NAME hook_manifest COMMAND hook_manifest_tests)
endif()
