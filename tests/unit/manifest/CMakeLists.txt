# SPDX-License-Identifier: MIT

# Shader-manifest validation tests; the slice registers its own executables and ctest names here
# so no two slices edit `tests/unit/CMakeLists.txt` at the same time.

tessera_add_test_executable(manifest_parse_tests TEST manifest_parse
    SOURCES manifest_parse_tests.cpp
    LIBS tessera_schema)

tessera_add_test_executable(manifest_limits_tests TEST manifest_limits
    SOURCES manifest_limits_tests.cpp
    LIBS tessera_schema)

tessera_add_test_executable(manifest_keys_tests TEST manifest_keys
    SOURCES manifest_keys_tests.cpp
    LIBS tessera_schema)

tessera_add_test_executable(manifest_stages_tests TEST manifest_stages
    SOURCES manifest_stages_tests.cpp
    LIBS tessera_schema)

tessera_add_test_executable(manifest_errors_tests TEST manifest_errors
    SOURCES manifest_errors_tests.cpp
    LIBS tessera_schema)

# Duplicate-key detection is linear in the object width (security review finding S13, issue
# #1488). `json.hpp` is internal to the schema module, so the test reaches its private source dir.
add_executable(manifest_json_scan_tests
    manifest_json_scan_tests.cpp)

target_link_libraries(manifest_json_scan_tests PRIVATE tessera_schema)

target_include_directories(manifest_json_scan_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/schema/src)

add_test(NAME manifest_json_scan COMMAND manifest_json_scan_tests)

# A quadratic duplicate scan takes ~100 s on this 50000-member fixture, so the fixed parser
# finishing in well under a second is the signal; the timeout turns a regression into a fast,
# clear ctest failure instead of a slow pass.
set_tests_properties(manifest_json_scan PROPERTIES TIMEOUT 30)

# The build-step contract: the repository manifest loads, a broken copy fails with the typed
# error, and the batched2d entry matches Vertex2D and the authored GLSL (section 5/9).
add_executable(manifest_build_step_tests
    manifest_build_step_tests.cpp)

target_link_libraries(manifest_build_step_tests PRIVATE tessera_schema)

target_include_directories(manifest_build_step_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/include)

target_compile_definitions(manifest_build_step_tests PRIVATE
    TESSERA_SHADER_MANIFEST_PATH="${PROJECT_SOURCE_DIR}/tools/shaders/manifest.json"
    TESSERA_SHADER_GLSL_DIR="${PROJECT_SOURCE_DIR}/src/rendering/backend/vulkan/shaders")

add_test(NAME manifest_build_step COMMAND manifest_build_step_tests)
