# SPDX-License-Identifier: MIT

# The process-level platform seam (ADR-142). Landing 1 is the interface plus the headless
# `ManualPlatform`; the OS platforms implement the same interface in landing 2. The library links
# `tessera_runtime` only for `runtime::ManualClock`; `tessera_runtime` links `tessera_hal_window`,
# which this target also needs, so no edge points back from the HAL to this library.
add_library(tessera_hal_platform STATIC
    system_event.cpp
    manual_platform.cpp)

target_include_directories(tessera_hal_platform PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_link_libraries(tessera_hal_platform PUBLIC
    tessera_hal_window
    tessera_hal_clipboard
    tessera_runtime)

target_compile_features(tessera_hal_platform PUBLIC cxx_std_23)

# Registered here, beside the code, so this lane never edits the shared unit-test registry.
if (TESSERA_BUILD_TESTS)
    enable_testing()
    tessera_add_test_executable(platform_loop_tests TEST platform_loop
        SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/platform_loop_tests.cpp
        LIBS tessera_hal_platform tessera_runtime)
endif ()
