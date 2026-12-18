# SPDX-License-Identifier: MIT
#
# Tessera overlay port (issue #1846). Deterministic, source-based: the published port pins an exact
# commit through vcpkg_from_git; a local overlay run may set TESSERA_PORT_SOURCE_DIR to build the
# checked-out source tree instead (no network, same configure options).
#
# The TSX compiler (tessera_codegen) is a build-host tool: the Tessera build produces and installs it
# under bin/ beside the package config, so the consumer's tessera_add_app() runs it at build time
# while linking the target-triplet static libraries from lib/. Native x64/triplet builds compile it
# with the same toolchain; a cross build must build the compiler in a host context (for example a
# native vcpkg host triplet install of this port) and point the consuming build at that binary.

set(VCPKG_BUILD_TYPE release)

if (DEFINED ENV{TESSERA_PORT_SOURCE_DIR} AND NOT "$ENV{TESSERA_PORT_SOURCE_DIR}" STREQUAL "")
    get_filename_component(SOURCE_PATH "$ENV{TESSERA_PORT_SOURCE_DIR}" ABSOLUTE)
    if (NOT EXISTS "${SOURCE_PATH}/CMakeLists.txt")
        message(FATAL_ERROR
            "TESSERA_PORT_SOURCE_DIR does not contain a Tessera checkout: ${SOURCE_PATH}")
    endif ()
else ()
    # Pinned commit for reproducible builds: the main-branch commit that carries the CMake package
    # support (issue #1846) and the compiler/build fixes needed to configure and compile the SDK
    # cleanly on every triplet. Bump REF on a later release/source change. Local overlay runs use
    # TESSERA_PORT_SOURCE_DIR above so they build the working tree without network access.
    # vcpkg_from_git fetches the exact commit and verifies it resolves to REF.
    vcpkg_from_git(
        OUT_SOURCE_PATH SOURCE_PATH
        URL https://github.com/thnak/Tessera.git
        REF 86b4ed21166b2470a6b0a480af1e34bb7f44ee59
    )
endif ()

vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        -DTESSERA_BUILD_TESTS=OFF
        -DTESSERA_BUILD_POC=OFF
        -DTESSERA_BUILD_TOOLS=OFF
        -DTESSERA_BUILD_GALLERY=OFF
        -DTESSERA_BUILD_VULKAN=OFF
        -DTESSERA_BUILD_D3D12=OFF
        -DTESSERA_BUILD_WEBGPU=OFF
        -DTESSERA_ENABLE_THORVG=OFF
        -DTESSERA_ENABLE_VIEWER3D=OFF
        -DTESSERA_APPFW_SQLITE=OFF
        -DTESSERA_ICU_REDUCED_DATA=OFF
        -DTESSERA_USE_COMPILER_CACHE=OFF
        -DTESSERA_STATIC_RUNTIME=ON
        -DTESSERA_INSTALL=ON
        -DBUILD_SHARED_LIBS=OFF
        # vcpkg prepends FETCHCONTENT_FULLY_DISCONNECTED=ON; this option follows it so the pinned
        # FetchContent tarballs (URL + SHA-256 in third_party/CMakeLists.txt) populate as usual.
        -DFETCHCONTENT_FULLY_DISCONNECTED=OFF
    MAYBE_UNUSED_VARIABLES
        TESSERA_STATIC_RUNTIME
        FETCHCONTENT_FULLY_DISCONNECTED
)

vcpkg_cmake_build(TARGET tessera_sdk_package)
vcpkg_cmake_install()

# The package installs its own relocatable CMake config at lib/cmake/Tessera, a standard CMake
# package search path. Do not move it through vcpkg_cmake_config_fixup: the config computes
# PACKAGE_PREFIX_DIR relative to lib/cmake/Tessera and the targets use _IMPORT_PREFIX from it.
vcpkg_copy_pdbs()

# The build-host tools ship in bin/ (release and debug are kept separate by vcpkg).
file(REMOVE_RECURSE
    "${CURRENT_PACKAGES_DIR}/debug/include"
    "${CURRENT_PACKAGES_DIR}/debug/share"
    "${CURRENT_PACKAGES_DIR}/debug/bin/tessera_codegen${CMAKE_EXECUTABLE_SUFFIX}"
    "${CURRENT_PACKAGES_DIR}/debug/bin/tessera_identity${CMAKE_EXECUTABLE_SUFFIX}")

# vcpkg installs the package's own license/SBOM bundle under share/tessera/licenses; keep the
# top-level copyright file the registry expects too.
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE")
