# SPDX-License-Identifier: MIT
#
# CMake package export and install layout (issue #1846).
#
# A top-level `cmake --install <build> --prefix <prefix>` (or TESSERA_INSTALL=ON from a subproject)
# writes a relocatable Tessera SDK:
#
#   include/tessera/...                public (and compiler) headers, merged from every include root
#   lib/libtessera_*.a (or .lib)       framework libraries
#   lib/tessera_deps/...               static third-party archives referenced by the framework
#   bin/tessera_codegen[.exe]          TSX -> C++ compiler (build-host tool)
#   bin/tessera_identity[.exe]         app identity generator (build-host tool)
#   bin/tessera_package[.exe]          packager (`tessera package`, build-host tool)
#   bin/tessera_launcher[.exe]         launcher the packager puts in every package
#   bin/tessera_glyph_bake[.exe]       build-time glyph page (build-host tool)
#   lib/cmake/Tessera/TesseraConfig.cmake, TesseraTargets.cmake, TesseraDeps.cmake, TesseraApp.cmake
#   share/tessera/packages/...         bundled tessera-ui and tessera-fonts packages
#   share/tessera/licenses/...         LICENSE, third-party notices, bundle and SBOM (tessera_packaging)
#   share/tessera/tessera-variant.json build variant manifest
#
# Every framework/exported library gets the target name `Tessera::<name>` (the library target without
# its `tessera_` prefix). Third-party archives built by FetchContent or third_party/ are installed
# under lib/tessera_deps and imported as `Tessera::dep_<target>` by TesseraDeps.cmake, so the link
# graph is self-contained and the upstream projects' own install/export rules never collide with
# Tessera's export set. `find_package(Tessera CONFIG COMPONENTS <name> ...)` resolves component names
# against the `Tessera::` targets. In a checkout, imported interface targets provide the same
# `Tessera::<name>` names, and `cmake/TesseraApp.cmake` defines `tessera_add_app()` and
# `tessera_add_component_library()` for both modes.

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include("${CMAKE_CURRENT_LIST_DIR}/TesseraApp.cmake")

option(TESSERA_INSTALL
    "Install the Tessera CMake package and headers when Tessera is built as a subproject"
    ${PROJECT_IS_TOP_LEVEL})

set(TESSERA_SDK_CMAKEDIR "${CMAKE_INSTALL_LIBDIR}/cmake/Tessera")
set(TESSERA_SDK_PACKAGES_SUBDIR "${CMAKE_INSTALL_DATADIR}/tessera/packages")
set(TESSERA_SDK_DEPS_SUBDIR "${CMAKE_INSTALL_LIBDIR}/tessera_deps")

# ---------------------------------------------------------------------------------------------
# Build-tree `Tessera::<name>` lookup targets (imported GLOBAL interface targets linking the real
# target). Installed packages use the exported imported targets instead.
# ---------------------------------------------------------------------------------------------
function(_tessera_sdk_make_aliases export_pairs)
    foreach (_pair IN LISTS export_pairs)
        string(REPLACE "|" ";" _parts "${_pair}")
        list(GET _parts 0 _target)
        list(GET _parts 1 _name)
        if (TARGET "Tessera::${_name}")
            continue()
        endif ()
        get_target_property(_type "${_target}" TYPE)
        if (_type STREQUAL "EXECUTABLE")
            continue()
        endif ()
        add_library("Tessera::${_name}" INTERFACE IMPORTED GLOBAL)
        set_target_properties("Tessera::${_name}" PROPERTIES
            INTERFACE_LINK_LIBRARIES "${_target}")
    endforeach ()
endfunction()

# ---------------------------------------------------------------------------------------------
# Collect library and host-tool targets from the framework, its vendored/FetchContent dependencies
# and the two host tools. Test, sample, PoC and repository-tool directories are not part of the SDK.
# ---------------------------------------------------------------------------------------------
function(_tessera_sdk_collect dir collected_var)
    set(_collected ${${collected_var}})
    get_property(_targets DIRECTORY "${dir}" PROPERTY BUILDSYSTEM_TARGETS)
    get_directory_property(_src DIRECTORY "${dir}" PROPERTY SOURCE_DIR)
    get_filename_component(_src "${_src}" ABSOLUTE)
    string(REPLACE "\\" "/" _src "${_src}")
    set(_skip FALSE)
    if (_src MATCHES "^${PROJECT_SOURCE_DIR}/(tests|samples)(/|$)" OR
        _src MATCHES "^${PROJECT_SOURCE_DIR}/tools/(poc|bench|corpus|mcp|port-check|schema_dump|fmt|icons|shaders)(/|$)")
        set(_skip TRUE)
    elseif (_src MATCHES "^${PROJECT_SOURCE_DIR}/tools/" AND NOT _src MATCHES "^${PROJECT_SOURCE_DIR}/tools/(identity|glyphs|package)(/|$)")
        set(_skip TRUE)
    endif ()
    if (NOT _skip)
        foreach (_target IN LISTS _targets)
            get_target_property(_type "${_target}" TYPE)
            if (_type STREQUAL "OBJECT_LIBRARY")
                continue()
            endif ()
            if (_type STREQUAL "EXECUTABLE")
                if (_target STREQUAL "tessera_codegen_cli" OR _target STREQUAL "tessera_identity_cli" OR
                    _target STREQUAL "tessera_glyph_bake" OR _target STREQUAL "tessera_package_cli" OR
                    _target STREQUAL "tessera_launcher")
                    list(APPEND _collected "${_target}|${_src}")
                endif ()
                continue()
            endif ()
            if (_type MATCHES "LIBRARY$")
                list(APPEND _collected "${_target}|${_src}")
            endif ()
        endforeach ()
    endif ()
    get_property(_subdirs DIRECTORY "${dir}" PROPERTY SUBDIRECTORIES)
    foreach (_sub IN LISTS _subdirs)
        _tessera_sdk_collect("${_sub}" _collected)
    endforeach ()
    set(${collected_var} "${_collected}" PARENT_SCOPE)
endfunction()

# Only third-party targets reachable from the exported link interfaces are installed: libwebp,
# for example, also defines an unlinked `webpdecoder` archive that need not be built or shipped.
function(_tessera_sdk_reachable_deps export_pairs dep_pairs out)
    set(_dep_names "")
    foreach (_pair IN LISTS dep_pairs)
        string(REPLACE "|" ";" _parts "${_pair}")
        list(GET _parts 0 _target)
        list(APPEND _dep_names "${_target}")
    endforeach ()
    set(_queue "")
    foreach (_pair IN LISTS export_pairs)
        string(REPLACE "|" ";" _parts "${_pair}")
        list(GET _parts 0 _target)
        list(APPEND _queue "${_target}")
    endforeach ()
    set(_seen "")
    set(_reach "")
    while (_queue)
        list(POP_FRONT _queue _target)
        if (_target STREQUAL "" OR _target IN_LIST _seen)
            continue()
        endif ()
        if (NOT TARGET "${_target}")
            continue()
        endif ()
        list(APPEND _seen "${_target}")
        if (_target IN_LIST _dep_names)
            list(APPEND _reach "${_target}")
        endif ()
        foreach (_prop LINK_LIBRARIES INTERFACE_LINK_LIBRARIES)
            get_target_property(_links "${_target}" ${_prop})
            if (NOT _links)
                continue()
            endif ()
            foreach (_item IN LISTS _links)
                if (_item STREQUAL "")
                    continue()
                endif ()
                if (_item MATCHES "^\\$<LINK_ONLY:(.*)>$" OR
                    _item MATCHES "^\\$<TARGET_NAME_IF_EXISTS:(.*)>$")
                    set(_item "${CMAKE_MATCH_1}")
                endif ()
                if (_item STREQUAL "" OR _item MATCHES "^\\$<")
                    continue()
                endif ()
                if (_item IN_LIST _dep_names OR _item IN_LIST _seen)
                    list(APPEND _queue "${_item}")
                endif ()
            endforeach ()
        endforeach ()
    endwhile ()
    set(_kept "")
    foreach (_pair IN LISTS dep_pairs)
        string(REPLACE "|" ";" _parts "${_pair}")
        list(GET _parts 0 _target)
        if (_target IN_LIST _reach)
            list(APPEND _kept "${_pair}")
        endif ()
    endforeach ()
    set(${out} "${_kept}" PARENT_SCOPE)
endfunction ()

set(_tessera_sdk_all_targets "")
_tessera_sdk_collect("${PROJECT_BINARY_DIR}" _tessera_sdk_all_targets)

# Our targets start with `tessera_`; everything else under third_party/_deps is a dependency.
set(_tessera_sdk_export_targets "")
set(_tessera_sdk_dep_targets "")
foreach (_pair IN LISTS _tessera_sdk_all_targets)
    string(REPLACE "|" ";" _parts "${_pair}")
    list(GET _parts 0 _target)
    if (_target MATCHES "^tessera_")
        list(APPEND _tessera_sdk_export_targets "${_pair}")
    else ()
        list(APPEND _tessera_sdk_dep_targets "${_pair}")
    endif ()
endforeach ()
_tessera_sdk_reachable_deps("${_tessera_sdk_export_targets}" "${_tessera_sdk_dep_targets}"
    _tessera_sdk_reachable)
set(_tessera_sdk_dep_targets "${_tessera_sdk_reachable}")

# ---------------------------------------------------------------------------------------------
# Normalize interface properties for relocatable installs and rewrite target references.
# ---------------------------------------------------------------------------------------------
function(_tessera_sdk_export_name target out)
    if (target MATCHES "^tessera_(.+)$")
        set(${out} "${CMAKE_MATCH_1}" PARENT_SCOPE)
    else ()
        set(${out} "${target}" PARENT_SCOPE)
    endif ()
endfunction()

function(_tessera_sdk_rewrite_include entry out)
    if (entry MATCHES "^\\$<INSTALL_INTERFACE:(.*)>$")
        set(${out} "${entry}" PARENT_SCOPE)
        return()
    endif ()
    set(_path "${entry}")
    if (entry MATCHES "^\\$<BUILD_INTERFACE:(.*)>$")
        set(_path "${CMAKE_MATCH_1}")
    endif ()
    set(_public FALSE)
    if (_path STREQUAL "${PROJECT_SOURCE_DIR}/include")
        set(_public TRUE)
    elseif (_path MATCHES "^${PROJECT_SOURCE_DIR}/src/.*/include$")
        set(_public TRUE)
    endif ()
    if (_public)
        set(${out} "$<BUILD_INTERFACE:${_path}>;$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>" PARENT_SCOPE)
    else ()
        set(${out} "$<BUILD_INTERFACE:${_path}>" PARENT_SCOPE)
    endif ()
endfunction()

function(_tessera_sdk_is_local_dep name out)
    set(${out} FALSE PARENT_SCOPE)
    if (name IN_LIST TESSERA_SDK_DEP_NAMES)
        set(${out} TRUE PARENT_SCOPE)
    endif ()
endfunction()

function(_tessera_sdk_rewrite_links target)
    get_target_property(_links "${target}" INTERFACE_LINK_LIBRARIES)
    if (NOT _links)
        return()
    endif ()
    set(_new "")
    foreach (_item IN LISTS _links)
        if (_item MATCHES "^\\$<LINK_ONLY:(.*)>$")
            set(_inner "${CMAKE_MATCH_1}")
            set(_wrapped TRUE)
        else ()
            set(_inner "${_item}")
            set(_wrapped FALSE)
        endif ()
        _tessera_sdk_is_local_dep("${_inner}" _is_dep)
        if (_is_dep)
            set(_inner "Tessera::dep_${_inner}")
        elseif (IS_ABSOLUTE "${_inner}" AND _inner MATCHES "\\.(so|a|dylib|lib)(\\.*)?$")
            get_filename_component(_name "${_inner}" NAME)
            string(REGEX REPLACE "^lib" "" _name "${_name}")
            string(REGEX REPLACE "\\.(so|a|dylib|lib)(\\.*)?$" "" _name "${_name}")
            set(_inner "${_name}")
        endif ()
        if (_wrapped)
            list(APPEND _new "$<LINK_ONLY:${_inner}>")
        else ()
            list(APPEND _new "${_inner}")
        endif ()
    endforeach ()
    set_target_properties("${target}" PROPERTIES INTERFACE_LINK_LIBRARIES "${_new}")
endfunction()

function(_tessera_sdk_dep_file target out)
    get_target_property(_type "${target}" TYPE)
    get_target_property(_outname "${target}" OUTPUT_NAME)
    if (NOT _outname)
        set(_outname "${target}")
    endif ()
    if (_type STREQUAL "SHARED_LIBRARY")
        set(_prefix "${CMAKE_SHARED_LIBRARY_PREFIX}")
        set(_suffix "${CMAKE_SHARED_LIBRARY_SUFFIX}")
    else ()
        set(_prefix "${CMAKE_STATIC_LIBRARY_PREFIX}")
        set(_suffix "${CMAKE_STATIC_LIBRARY_SUFFIX}")
    endif ()
    get_target_property(_p "${target}" PREFIX)
    if (_p)
        set(_prefix "${_p}")
    endif ()
    get_target_property(_s "${target}" SUFFIX)
    if (_s)
        set(_suffix "${_s}")
    endif ()
    set(${out} "${_prefix}${_outname}${_suffix}" PARENT_SCOPE)
endfunction()

set(TESSERA_SDK_DEP_NAMES "")
foreach (_pair IN LISTS _tessera_sdk_dep_targets)
    string(REPLACE "|" ";" _parts "${_pair}")
    list(GET _parts 0 _target)
    list(APPEND TESSERA_SDK_DEP_NAMES "${_target}")
endforeach ()

# Build-tree `Tessera::dep_<name>` lookup targets so rewritten interfaces also resolve before install.
foreach (_dep IN LISTS TESSERA_SDK_DEP_NAMES)
    if (NOT TARGET "Tessera::dep_${_dep}")
        add_library("Tessera::dep_${_dep}" INTERFACE IMPORTED GLOBAL)
        set_target_properties("Tessera::dep_${_dep}" PROPERTIES
            INTERFACE_LINK_LIBRARIES "${_dep}")
    endif ()
endforeach ()

set(_tessera_sdk_export_pairs "")
foreach (_pair IN LISTS _tessera_sdk_export_targets)
    string(REPLACE "|" ";" _parts "${_pair}")
    list(GET _parts 0 _target)
    get_target_property(_type "${_target}" TYPE)
    _tessera_sdk_export_name("${_target}" _export_name)
    set_target_properties("${_target}" PROPERTIES EXPORT_NAME "${_export_name}")
    list(APPEND _tessera_sdk_export_pairs "${_target}|${_export_name}")
    _tessera_sdk_rewrite_links("${_target}")

    if (NOT TESSERA_INSTALL)
        continue()
    endif ()

    get_target_property(_includes "${_target}" INTERFACE_INCLUDE_DIRECTORIES)
    if (_includes)
        set(_new_includes "")
        foreach (_include IN LISTS _includes)
            if (_include STREQUAL "")
                continue()
            endif ()
            _tessera_sdk_rewrite_include("${_include}" _value)
            list(APPEND _new_includes ${_value})
        endforeach ()
        list(REMOVE_DUPLICATES _new_includes)
        set_target_properties("${_target}" PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "${_new_includes}")
    endif ()
    set_target_properties("${_target}" PROPERTIES INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "")
    get_target_property(_link_dirs "${_target}" INTERFACE_LINK_DIRECTORIES)
    if (_link_dirs)
        set(_new_dirs "")
        foreach (_d IN LISTS _link_dirs)
            list(APPEND _new_dirs "$<BUILD_INTERFACE:${_d}>")
        endforeach ()
        set_target_properties("${_target}" PROPERTIES INTERFACE_LINK_DIRECTORIES "${_new_dirs}")
    endif ()

    if (_type STREQUAL "INTERFACE_LIBRARY")
        install(TARGETS "${_target}" EXPORT TesseraTargets)
    elseif (_type STREQUAL "EXECUTABLE")
        # iOS makes every executable an app bundle, which installs through BUNDLE.
        install(TARGETS "${_target}" EXPORT TesseraTargets
            RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
            BUNDLE DESTINATION "${CMAKE_INSTALL_BINDIR}")
    else ()
        install(TARGETS "${_target}" EXPORT TesseraTargets
            ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
            LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
            RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
    endif ()
endforeach ()
# Make the dependency names visible to the function-defined helpers above.
_tessera_sdk_make_aliases("${_tessera_sdk_export_pairs}")

# One build target for everything the installed SDK needs (the exported libraries and the two
# host tools), so a package build does not compile repository-only executables. `scripts/check_consume.py`,
# the vcpkg port and the Conan recipe build this target before `cmake --install`.
set(_tessera_sdk_package_deps "")
foreach (_pair IN LISTS _tessera_sdk_export_pairs)
    string(REPLACE "|" ";" _parts "${_pair}")
    list(GET _parts 0 _target)
    get_target_property(_type "${_target}" TYPE)
    if (NOT _type STREQUAL "INTERFACE_LIBRARY")
        list(APPEND _tessera_sdk_package_deps "${_target}")
    endif ()
endforeach ()
if (_tessera_sdk_package_deps)
    add_custom_target(tessera_sdk_package DEPENDS ${_tessera_sdk_package_deps})
endif ()

# Static C/C++ runtime (ADR-012): the linker flag is directory-scoped in the root CMakeLists.txt,
# so it does not reach an external consumer unless it travels in the exported targets' link
# options. GNU/Clang with libstdc++ use the same flags as the top-level build; MSVC consumers
# select /MT through CMAKE_MSVC_RUNTIME_LIBRARY (checked by TesseraConfig.cmake).
if (TESSERA_STATIC_RUNTIME AND NOT TESSERA_SANITIZERS AND (CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR
    (CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND NOT APPLE)))
    foreach (_pair IN LISTS _tessera_sdk_export_pairs)
        string(REPLACE "|" ";" _parts "${_pair}")
        list(GET _parts 0 _target)
        get_target_property(_type "${_target}" TYPE)
        if (NOT _type STREQUAL "EXECUTABLE")
            set_property(TARGET "${_target}" APPEND PROPERTY
                INTERFACE_LINK_OPTIONS -static-libstdc++ -static-libgcc)
        endif ()
    endforeach ()
endif ()

if (NOT TESSERA_INSTALL)
    return()
endif ()

# ---------------------------------------------------------------------------------------------
# Install third-party archives and generate TesseraDeps.cmake.
# ---------------------------------------------------------------------------------------------
include("${PROJECT_SOURCE_DIR}/cmake/TesseraSdkDeps.cmake")

# ---------------------------------------------------------------------------------------------
# Headers, bundled packages, helper modules, package config files.
# ---------------------------------------------------------------------------------------------
install(DIRECTORY "${PROJECT_SOURCE_DIR}/include/tessera"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")

set(_tessera_sdk_include_roots "")
file(GLOB _tessera_sdk_include_roots LIST_DIRECTORIES true
    "${PROJECT_SOURCE_DIR}/src/*/include"
    "${PROJECT_SOURCE_DIR}/src/*/*/include"
    "${PROJECT_SOURCE_DIR}/src/*/*/*/include"
    "${PROJECT_SOURCE_DIR}/src/*/*/*/*/include")
foreach (_root IN LISTS _tessera_sdk_include_roots)
    if (IS_DIRECTORY "${_root}/tessera")
        install(DIRECTORY "${_root}/tessera"
            DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
    endif ()
endforeach ()

foreach (_package tessera-ui tessera-fonts)
    if (IS_DIRECTORY "${PROJECT_SOURCE_DIR}/packages/${_package}")
        install(DIRECTORY "${PROJECT_SOURCE_DIR}/packages/${_package}"
            DESTINATION "${TESSERA_SDK_PACKAGES_SUBDIR}")
    endif ()
endforeach ()

install(FILES
    "${PROJECT_SOURCE_DIR}/cmake/TesseraApp.cmake"
    "${PROJECT_SOURCE_DIR}/cmake/TesseraAssets.cmake"
    "${PROJECT_SOURCE_DIR}/cmake/TesseraGlyphs.cmake"
    "${PROJECT_SOURCE_DIR}/cmake/TesseraPackages.cmake"
    "${PROJECT_SOURCE_DIR}/cmake/TesseraDeveloperSources.cmake"
    "${PROJECT_SOURCE_DIR}/cmake/tessera_app_variant.cmake"
    "${PROJECT_SOURCE_DIR}/cmake/TesseraAddOns.cmake"
    "${PROJECT_SOURCE_DIR}/cmake/embed_assets.cmake"
    # The generated-component PCH (issue #1893): TesseraApp.cmake includes this module and the
    # module compiles the installed header for each generated target.
    "${PROJECT_SOURCE_DIR}/cmake/tessera_component_pch.cmake"
    "${PROJECT_SOURCE_DIR}/cmake/tessera_component_pch.hpp"
    DESTINATION "${TESSERA_SDK_CMAKEDIR}")

install(EXPORT TesseraTargets
    FILE TesseraTargets.cmake
    NAMESPACE Tessera::
    DESTINATION "${TESSERA_SDK_CMAKEDIR}")

set(TESSERA_CONFIG_NEEDS_VULKAN OFF)
if (TESSERA_BUILD_VULKAN OR TARGET tessera_rhi_vulkan)
    set(TESSERA_CONFIG_NEEDS_VULKAN ON)
endif ()
set(TESSERA_CONFIG_NEEDS_X11 OFF)
if (TESSERA_X11_FOUND)
    set(TESSERA_CONFIG_NEEDS_X11 ON)
endif ()
# Read the link off the target: src/appfw finds curl in its own directory scope, so neither
# CURL_FOUND nor the imported target is visible here.
set(TESSERA_CONFIG_NEEDS_CURL OFF)
if (TARGET tessera_appfw_net)
    get_target_property(_tessera_net_libs tessera_appfw_net INTERFACE_LINK_LIBRARIES)
    if ("CURL::libcurl" IN_LIST _tessera_net_libs)
        set(TESSERA_CONFIG_NEEDS_CURL ON)
    endif ()
endif ()
set(TESSERA_PACKAGE_INSTALL_SUBDIR "${TESSERA_SDK_PACKAGES_SUBDIR}")
set(TESSERA_VARIANT_INSTALL_SUBDIR "${CMAKE_INSTALL_DATADIR}/tessera")

configure_package_config_file(
    "${PROJECT_SOURCE_DIR}/cmake/TesseraConfig.cmake.in"
    "${PROJECT_BINARY_DIR}/TesseraConfig.cmake"
    INSTALL_DESTINATION "${TESSERA_SDK_CMAKEDIR}")

write_basic_package_version_file(
    "${PROJECT_BINARY_DIR}/TesseraConfigVersion.cmake"
    VERSION "${PROJECT_VERSION}"
    COMPATIBILITY SameMajorVersion)

install(FILES
    "${PROJECT_BINARY_DIR}/TesseraConfig.cmake"
    "${PROJECT_BINARY_DIR}/TesseraConfigVersion.cmake"
    "${PROJECT_BINARY_DIR}/TesseraDeps.cmake"
    DESTINATION "${TESSERA_SDK_CMAKEDIR}")

message(STATUS
    "Tessera: CMake package installs to ${TESSERA_SDK_CMAKEDIR} "
    "(${TESSERA_SDK_PACKAGES_SUBDIR}, ${CMAKE_INSTALL_INCLUDEDIR}/tessera)")
