# Tessera build variant manifest (ADR-119, docs/specs/platform-caps-v1.md).
#
# Writes ${PROJECT_BINARY_DIR}/tessera-variant.json at configure time and installs it next to the
# license bundle. It states what this particular build carries (graphics backends, ISA tiers,
# optional features) so a store submission or installer can pick, label or reject a variant without
# running the binary. It records configure-time facts only: no clock, no host path, so the bytes are
# reproducible. Included last from the root CMakeLists.txt so every backend option exists.

include(GNUInstallDirs)

function(tessera_variant_flag out)
    set(_on FALSE)
    foreach(_name IN LISTS ARGN)
        if (${_name})
            set(_on TRUE)
        endif()
    endforeach()
    if (_on)
        set(${out} true PARENT_SCOPE)
    else()
        set(${out} false PARENT_SCOPE)
    endif()
endfunction()

if (EMSCRIPTEN)
    set(_variant_os "web")
    set(_variant_arch "wasm32")
else()
    string(TOLOWER "${CMAKE_SYSTEM_NAME}" _variant_os)
    string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" _variant_arch)
    if (_variant_arch MATCHES "^(amd64|x64)$")
        set(_variant_arch "x86_64")
    elseif (_variant_arch STREQUAL "aarch64")
        set(_variant_arch "arm64")
    endif()
endif()

tessera_variant_flag(_v_vulkan TESSERA_BUILD_VULKAN)
tessera_variant_flag(_v_d3d12 TESSERA_BUILD_D3D12)
tessera_variant_flag(_v_metal TESSERA_BUILD_METAL)
tessera_variant_flag(_v_webgpu TESSERA_BUILD_WEBGPU EMSCRIPTEN)
tessera_variant_flag(_v_sse2 TESSERA_ISA_SSE2)
tessera_variant_flag(_v_avx2 TESSERA_ISA_AVX2)
tessera_variant_flag(_v_avx512 TESSERA_ISA_AVX512)
tessera_variant_flag(_v_neon TESSERA_ISA_NEON)
tessera_variant_flag(_v_thorvg TESSERA_ENABLE_THORVG)
tessera_variant_flag(_v_sqlite TESSERA_APPFW_SQLITE)
tessera_variant_flag(_v_tracing TESSERA_ENABLE_TRACING)

# An ISA tier that does not exist for the target architecture is not "compiled" whatever the option.
if (NOT _variant_arch STREQUAL "x86_64")
    set(_v_sse2 false)
    set(_v_avx2 false)
    set(_v_avx512 false)
endif()
if (NOT _variant_arch STREQUAL "arm64")
    set(_v_neon false)
endif()

set(TESSERA_VARIANT_MANIFEST "${PROJECT_BINARY_DIR}/tessera-variant.json")
# A checkout's tessera_add_app() (FetchContent or add_subdirectory) finds the engine template
# through the codegen target; an installed package sets it in TesseraConfig.cmake.
if (TARGET tessera_codegen_cli)
    set_property(TARGET tessera_codegen_cli PROPERTY
        TESSERA_VARIANT_MANIFEST "${TESSERA_VARIANT_MANIFEST}")
endif ()
file(WRITE "${TESSERA_VARIANT_MANIFEST}" "{
  \"schema\": \"tessera.variant/1\",
  \"version\": \"${PROJECT_VERSION}\",
  \"os\": \"${_variant_os}\",
  \"arch\": \"${_variant_arch}\",
  \"backends\": {
    \"vulkan\": ${_v_vulkan},
    \"d3d12\": ${_v_d3d12},
    \"metal\": ${_v_metal},
    \"webgpu\": ${_v_webgpu}
  },
  \"isa\": {
    \"portable\": true,
    \"sse2\": ${_v_sse2},
    \"avx2\": ${_v_avx2},
    \"avx512\": ${_v_avx512},
    \"neon\": ${_v_neon}
  },
  \"features\": {
    \"thorvg\": ${_v_thorvg},
    \"sqlite\": ${_v_sqlite},
    \"tracing\": ${_v_tracing}
  }
}
")

install(FILES "${TESSERA_VARIANT_MANIFEST}"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/tessera")

if (TESSERA_BUILD_TESTS)
    add_test(NAME variant_manifest
        COMMAND ${CMAKE_COMMAND}
            -DMANIFEST=${TESSERA_VARIANT_MANIFEST}
            -DEXPECT_AVX512=${_v_avx512}
            -DEXPECT_VULKAN=${_v_vulkan}
            -P ${CMAKE_CURRENT_LIST_DIR}/check_variant_manifest.cmake)
    add_test(NAME app_variant_manifest
        COMMAND ${CMAKE_COMMAND}
            -DSOURCE_DIR=${PROJECT_SOURCE_DIR}
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/app_variant_manifest_test
            -P ${PROJECT_SOURCE_DIR}/tests/unit/app_variant_manifest_tests.cmake)
endif()
