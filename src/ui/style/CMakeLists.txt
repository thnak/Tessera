# SPDX-License-Identifier: MIT

# The style engine is one static library per area (see docs/architecture/style-areas.md). Each area
# links only the areas beneath it, so an edit rebuilds and relinks its own area and the areas above,
# not the whole engine. `tessera_style` is the umbrella consumers link; it adds no code.

foreach (area IN ITEMS color syntax query transform values text layout var selector computed assign properties stylesheet theme)
    add_subdirectory(${area})
endforeach ()

add_library(tessera_style INTERFACE)
target_link_libraries(tessera_style INTERFACE
    tessera_value
    tessera_style_color
    tessera_style_syntax
    tessera_style_query
    tessera_style_transform
    tessera_style_values
    tessera_style_text
    tessera_style_layout
    tessera_style_var
    tessera_style_selector
    tessera_style_computed
    tessera_style_assign
    tessera_style_properties
    tessera_style_stylesheet
    tessera_style_theme)

# `tessera theme --seed <color>` (issue #79, ADR-047 item 5): the CLI for the token-set generator.
# It is registered from this module, not from the root CMakeLists.txt, on the same precedent as
# `tessera_codegen_cli` in src/compiler/codegen -- the module that owns the library registers the
# tool that drives it. The binary is `tessera_theme` so the future `tessera` driver can forward its
# arguments, exactly as `tessera icons add` does.
add_executable(tessera_theme
    ${PROJECT_SOURCE_DIR}/tools/theme/src/main.cpp)

target_link_libraries(tessera_theme PRIVATE tessera_style_theme)

# Glass style surface (issue #244): grammar, UnsupportedValue, initial value, alias and @supports.
# Registered here, not in the shared tests/unit registry, so a lane adding tests never edits a file
# another lane is working in.
# The Studio's theme generator module (issue #1017): the seed action of the Theme panel. ES6
# modularized with no entry point, like tessera_format (tools/fmt/CMakeLists.txt). Only the Wasm lane
# links it; the host lanes build the same entry into theme_generate_entry_tests below.
if (EMSCRIPTEN)
    add_executable(tessera_theme_wasm ${CMAKE_CURRENT_SOURCE_DIR}/theme/theme_generate_entry.cpp)
    target_link_libraries(tessera_theme_wasm PRIVATE tessera_style)
    set_target_properties(tessera_theme_wasm PROPERTIES OUTPUT_NAME tessera_theme_gen)
    target_link_options(tessera_theme_wasm PRIVATE
        --no-entry
        -sMODULARIZE=1
        -sEXPORT_ES6=1
        -sEXPORT_NAME=createTesseraTheme
        -sENVIRONMENT=web,worker,node
        -sALLOW_MEMORY_GROWTH=1
        -sEXPORTED_FUNCTIONS=["_tessera_theme_generate","_tessera_theme_last_error","_tessera_free","_malloc","_free"]
        -sEXPORTED_RUNTIME_METHODS=["UTF8ToString","lengthBytesUTF8","stringToUTF8"])
endif ()

if (TESSERA_BUILD_TESTS)
    enable_testing()

    add_executable(glass_style_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/glass_style_tests.cpp)
    target_link_libraries(glass_style_tests PRIVATE tessera_style_properties)
    add_test(NAME glass_style COMMAND glass_style_tests)

    # Interaction properties (issue #247): pointer-events in hit testing, user-select as the
    # selection gate, @supports answers and the unsupported-value diagnostics.
    add_executable(interaction_style_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/interaction_style_tests.cpp)
    target_link_libraries(interaction_style_tests PRIVATE tessera_style_apply tessera_style_stylesheet)
    add_test(NAME interaction_style COMMAND interaction_style_tests)

    # CSS Grid subset (issue #249): the registry entries, the `gap`/`place-self` shorthands, the
    # shared value grammar and the `@supports` answers.
    add_executable(grid_style_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/grid_style_tests.cpp)
    target_link_libraries(grid_style_tests PRIVATE tessera_style_properties)
    add_test(NAME grid_style COMMAND grid_style_tests)

    # The grid remainder (issue #1305): auto tracks, named lines, areas, fit-content() and dense.
    add_executable(grid_extras_style_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/grid_extras_style_tests.cpp)
    target_link_libraries(grid_extras_style_tests PRIVATE tessera_style_properties)
    add_test(NAME grid_extras_style COMMAND grid_extras_style_tests)

    # `::part()` (issue #235): selector parse, specificity, matching across the component boundary,
    # the undeclared-part diagnostic and the compiled-stylesheet round trip. Registered here for the
    # same reason as the glass lane above.
    add_executable(part_pseudo_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/part_pseudo_tests.cpp)
    target_link_libraries(part_pseudo_tests PRIVATE tessera_style_stylesheet)
    add_test(NAME part_pseudo COMMAND part_pseudo_tests)

    # The `part` attribute path (issue #235): JSX -> IR prop -> generated `set_part`, and the
    # component name a host node carries. Registered here for the same reason.
    add_executable(part_attribute_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/part_attribute_tests.cpp)
    target_link_libraries(part_attribute_tests PRIVATE
        tessera_codegen
        tessera_lowering
        tessera_ir)
    add_test(NAME part_attribute COMMAND part_attribute_tests)

    # The component-host default (issue #1237, ADR-136): generated hosts carry no display
    # declaration, including hosts of size-observing roots. Registered here beside the other
    # host-name checks.
    add_executable(component_host_codegen_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/component_host_codegen_tests.cpp)
    target_link_libraries(component_host_codegen_tests PRIVATE
        tessera_codegen
        tessera_lowering
        tessera_ir)
    add_test(NAME component_host_codegen COMMAND component_host_codegen_tests)

    # The V1 compatibility matrix and the registry must agree (issue #250). The matrix's property
    # list is a machine-readable file next to the spec, so the test reads it instead of parsing the
    # markdown table. Registered here for the same reason as the lanes above.
    add_executable(property_registry_matrix_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/property_registry_matrix_tests.cpp)
    target_link_libraries(property_registry_matrix_tests PRIVATE tessera_style_stylesheet)
    target_compile_definitions(property_registry_matrix_tests PRIVATE
        TESSERA_STYLESHEET_SPEC_DIR="${PROJECT_SOURCE_DIR}/docs/specs")
    add_test(NAME property_registry_matrix COMMAND property_registry_matrix_tests)

    # The schema inline-style table and the registry must agree (issue #272). This is the only place
    # both are visible: `tessera_schema` may not link the UI module, so the table is hand-maintained
    # and this test is the seam that keeps the two from drifting again. Registered here for the same
    # reason as the lanes above; the link to `tessera_schema` is a test-only edge, not a library one.
    add_executable(schema_style_registry_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/schema_style_registry_tests.cpp)
    target_link_libraries(schema_style_registry_tests PRIVATE tessera_style_properties tessera_schema)
    add_test(NAME schema_style_registry COMMAND schema_style_registry_tests)

    # Theme generation from one seed color (issue #79, ADR-047 item 5). Four lanes, registered
    # here for the same reason as the lanes above:
    #   color_oklch     the OKLCH/sRGB math with published reference vectors
    #   theme_contrast  the WCAG 2.2 checker, its role table and the floors per role
    #   theme_generate  the generator across the hue wheel, determinism and identical token sets
    #   theme_golden    byte goldens for the hard seeds, in tests/golden/theme
    add_executable(color_oklch_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/color_oklch_tests.cpp)
    target_link_libraries(color_oklch_tests PRIVATE tessera_style_color)
    add_test(NAME color_oklch COMMAND color_oklch_tests)

    add_executable(theme_contrast_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/theme_contrast_tests.cpp)
    target_link_libraries(theme_contrast_tests PRIVATE tessera_style_theme)
    add_test(NAME theme_contrast COMMAND theme_contrast_tests)

    add_executable(theme_generate_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/theme_generate_tests.cpp)
    target_link_libraries(theme_generate_tests PRIVATE tessera_style_theme)
    add_test(NAME theme_generate COMMAND theme_generate_tests)

    add_executable(theme_golden_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/theme_golden_tests.cpp)
    target_link_libraries(theme_golden_tests PRIVATE tessera_style_theme)
    target_compile_definitions(theme_golden_tests PRIVATE
        TESSERA_THEME_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/theme")
    add_test(NAME theme_golden COMMAND theme_golden_tests)

    # The generator's C ABI, the same functions the Studio's Wasm module exports (issue #1017).
    add_executable(theme_generate_entry_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/theme_generate_entry_tests.cpp
        theme/theme_generate_entry.cpp)
    target_include_directories(theme_generate_entry_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/theme)
    target_link_libraries(theme_generate_entry_tests PRIVATE tessera_style_theme)
    target_compile_definitions(theme_generate_entry_tests PRIVATE
        TESSERA_THEME_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/theme")
    add_test(NAME theme_generate_entry COMMAND theme_generate_entry_tests)

    # The theme source build (spike #662, ADR-064 item 6): a role-token source compiles to plain
    # CSS custom properties inside `@layer`, and the engine's own cascade resolves the result in
    # both schemes. Registered here for the same reason as the lanes above.
    add_executable(theme_source_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/theme_source_tests.cpp)
    target_link_libraries(theme_source_tests PRIVATE tessera_style_theme)
    target_compile_definitions(theme_source_tests PRIVATE
        TESSERA_THEME_SOURCE_FIXTURE="${PROJECT_SOURCE_DIR}/tests/fixtures/themes/spike-instrument.theme.json")
    add_test(NAME theme_source COMMAND theme_source_tests)

    # CLI contract: --seed writes the asset and is byte-deterministic, --check accepts it and
    # rejects a doctored copy, an invalid seed and an invalid id prefix exit non-zero, and the
    # shipped Instrument asset passes the same lint.
    add_test(NAME theme_cli
        COMMAND ${CMAKE_COMMAND}
            -DTOOL=$<TARGET_FILE:tessera_theme>
            -DOUT=${CMAKE_CURRENT_BINARY_DIR}/theme_cli_out
            -DGOLDEN=${PROJECT_SOURCE_DIR}/tests/golden/theme
            -DINSTRUMENT=${PROJECT_SOURCE_DIR}/packages/tessera-ui/themes/instrument.theme.json
            -P ${PROJECT_SOURCE_DIR}/tools/theme/run_cli_tests.cmake)
endif()