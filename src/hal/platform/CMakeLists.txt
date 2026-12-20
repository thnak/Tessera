# SPDX-License-Identifier: MIT

# The process-level platform seam (ADR-142). Landing 1 is the interface plus the headless
# `ManualPlatform`; the OS platforms implement the same interface in landing 2. The library links
# `tessera_runtime` only for `runtime::ManualClock`; `tessera_runtime` links `tessera_hal_window`,
# which this target also needs, so no edge points back from the HAL to this library.
add_library(tessera_hal_platform STATIC
    manual_platform.cpp
    manual_compositor.cpp
    headless_factory.cpp
    factory.cpp
    stub_platform.cpp)

target_include_directories(tessera_hal_platform PUBLIC
    ${PROJECT_SOURCE_DIR}/include)
# The platform implementations construct the process clipboard through its private HAL factory.
target_include_directories(tessera_hal_platform PRIVATE
    ${PROJECT_SOURCE_DIR}/src/hal/clipboard)

target_link_libraries(tessera_hal_platform PUBLIC
    tessera_hal_window
    tessera_hal_clipboard
    tessera_runtime)

if (WIN32)
    target_sources(tessera_hal_platform PRIVATE
        ${PROJECT_SOURCE_DIR}/src/platform/windows/platform_win32.cpp
        ${PROJECT_SOURCE_DIR}/src/platform/windows/win32_system_window.cpp)
    target_include_directories(tessera_hal_platform PRIVATE
        ${PROJECT_SOURCE_DIR}/src/platform/windows
        ${CMAKE_CURRENT_SOURCE_DIR})
endif()

if (ANDROID)
    target_sources(tessera_hal_platform PRIVATE
        ${PROJECT_SOURCE_DIR}/src/platform/android/platform_android.cpp)
    target_include_directories(tessera_hal_platform PRIVATE
        ${PROJECT_SOURCE_DIR}/src/platform/android
        ${CMAKE_CURRENT_SOURCE_DIR})
endif()

if (TESSERA_X11_FOUND OR TESSERA_WAYLAND_FOUND)
    target_sources(tessera_hal_platform PRIVATE
        ${PROJECT_SOURCE_DIR}/src/platform/linux/platform_linux.cpp)
    target_include_directories(tessera_hal_platform PRIVATE
        ${PROJECT_SOURCE_DIR}/src/platform/linux
        ${CMAKE_CURRENT_SOURCE_DIR})
    if (TESSERA_X11_FOUND)
        target_compile_definitions(tessera_hal_platform PRIVATE TESSERA_HAS_X11=1)
        target_sources(tessera_hal_platform PRIVATE
            ${PROJECT_SOURCE_DIR}/src/platform/linux/platform_x11.cpp)
    endif()
    if (TESSERA_WAYLAND_FOUND)
        target_compile_definitions(tessera_hal_platform PRIVATE TESSERA_HAS_WAYLAND=1)
        target_sources(tessera_hal_platform PRIVATE
            ${PROJECT_SOURCE_DIR}/src/platform/linux/platform_wayland.cpp)
    endif()
endif()

target_compile_features(tessera_hal_platform PUBLIC cxx_std_23)

# Registered here, beside the code, so this lane never edits the shared unit-test registry.
if (TESSERA_BUILD_TESTS)
    enable_testing()
    tessera_add_test_executable(platform_loop_tests TEST platform_loop
        SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/platform_loop_tests.cpp
        LIBS tessera_hal_platform tessera_runtime)
    tessera_add_test_executable(system_event_platform_tests TEST system_event_platform
        SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/system_event_platform_tests.cpp
        LIBS tessera_hal_platform tessera_runtime)
    target_include_directories(system_event_platform_tests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR})
    tessera_add_test_executable(platform_services_tests TEST platform_services
        SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/platform_services_tests.cpp
        LIBS tessera_hal_platform tessera_runtime)
    # The deterministic wake handle (issue #1852): copy/move, wake-before-wait, wake-during-block
    # and the `ManualPlatform` park that joins it. No wall clock and no OS primitive.
    tessera_add_test_executable(manual_wake_tests TEST manual_wake
        SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/manual_wake_tests.cpp
        LIBS tessera_hal_platform tessera_runtime)
    # The OS-compositor layer seam (ADR-146 section 4, landing 5, #1854) on the fake platform:
    # z-order, lifecycle, visibility/opacity/transform, hit-test policy, idle and device loss.
    tessera_add_test_executable(compositor_layer_tests TEST compositor_layer
        SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/compositor_layer_tests.cpp
        LIBS tessera_hal_platform tessera_runtime)
endif ()
