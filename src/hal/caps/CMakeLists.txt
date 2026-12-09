# SPDX-License-Identifier: MIT
#
# The capability registry (ADR-119). One implementation per platform, chosen here at configure time:
# the CPU probe by architecture family (the arch macros pick which of cpu_x86.cpp / cpu_other.cpp
# has a body, because one universal macOS build has both), the system probes by operating system.

set(TESSERA_CAPS_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/caps.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/cpu_x86.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/cpu_other.cpp)

if (WIN32)
    list(APPEND TESSERA_CAPS_SOURCES
        ${PROJECT_SOURCE_DIR}/src/platform/windows/caps_probe_win32.cpp)
else()
    list(APPEND TESSERA_CAPS_SOURCES
        ${PROJECT_SOURCE_DIR}/src/platform/linux/caps_probe_posix.cpp)
endif()

# Same condition as src/hal/clipboard/CMakeLists.txt: availability means a HAL backend exists.
if (WIN32 OR ANDROID)
    set(TESSERA_CAPS_CLIPBOARD_VALUE 1)
else()
    set(TESSERA_CAPS_CLIPBOARD_VALUE 0)
endif()

# The TESSERA_ISA_* options are defined on this target, PUBLIC, so every consumer of the registry
# (and of a kernel that dispatches on it) sees the same set and no flag can differ between two
# translation units of one binary.
function(tessera_add_caps_library name)
    cmake_parse_arguments(ARG "" "SSE2;AVX2;AVX512;NEON" "" ${ARGN})
    add_library(${name} STATIC ${TESSERA_CAPS_SOURCES})
    target_include_directories(${name}
        PUBLIC ${PROJECT_SOURCE_DIR}/include
        PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_features(${name} PUBLIC cxx_std_23)
    target_compile_definitions(${name}
        PUBLIC
            TESSERA_ISA_SSE2=${ARG_SSE2}
            TESSERA_ISA_AVX2=${ARG_AVX2}
            TESSERA_ISA_AVX512=${ARG_AVX512}
            TESSERA_ISA_NEON=${ARG_NEON}
        PRIVATE
            TESSERA_CAPS_CLIPBOARD=${TESSERA_CAPS_CLIPBOARD_VALUE})
endfunction()

function(tessera_isa_option_value out option)
    if (${option})
        set(${out} 1 PARENT_SCOPE)
    else()
        set(${out} 0 PARENT_SCOPE)
    endif()
endfunction()

tessera_isa_option_value(_sse2 TESSERA_ISA_SSE2)
tessera_isa_option_value(_avx2 TESSERA_ISA_AVX2)
tessera_isa_option_value(_avx512 TESSERA_ISA_AVX512)
tessera_isa_option_value(_neon TESSERA_ISA_NEON)
tessera_add_caps_library(tessera_hal_caps SSE2 ${_sse2} AVX2 ${_avx2} AVX512 ${_avx512} NEON ${_neon})

# A copy with every tier compiled out. The unit tests link it to prove that a build with the options
# off still dispatches (to portable) and still produces the reference bytes, on every CI lane and not
# only in a dedicated configuration.
if (TESSERA_BUILD_TESTS)
    tessera_add_caps_library(tessera_hal_caps_noisa SSE2 0 AVX2 0 AVX512 0 NEON 0)

    # Registry tests live here, like the image lane's, so the shared tests/unit registry stays out of
    # the conflict zone. Each registers a second run with TESSERA_FORCE_PORTABLE=1 for the override.
    enable_testing()
    add_executable(platform_caps_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/platform_caps_tests.cpp)
    target_link_libraries(platform_caps_tests PRIVATE tessera_hal_caps)
    add_test(NAME platform_caps COMMAND platform_caps_tests)
    add_test(NAME platform_caps_forced_portable COMMAND platform_caps_tests --expect-forced)
    set_tests_properties(platform_caps_forced_portable PROPERTIES
        ENVIRONMENT "TESSERA_FORCE_PORTABLE=1")
endif()
