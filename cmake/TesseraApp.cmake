# SPDX-License-Identifier: MIT
#
# Application build helpers installed with the Tessera package and available from a checkout
# (FetchContent / add_subdirectory), issue #1846:
#
#   tessera_add_app(<target>
#       [ENTRY <ui/App.tsx>] [TSX <files...>] [SOURCES <files...>]
#       [NAMESPACE <ns>] [ROOT <project root>] [DEV_DIR <developer source dir>]
#       [GENERATED_DIR <dir>] [PACKAGES_DIR <dir>] [VARIANT_MANIFEST <file>]
#       [STYLESHEETS <files or globs...>] [LIBRARIES <targets...>])
#
#   tessera_add_component_library(<target>
#       [TSX <files...>] [SOURCES <files...>]
#       [NAMESPACE <ns>] [ROOT <project root>] [DEV_DIR <developer source dir>]
#       [GENERATED_DIR <dir>] [PACKAGES_DIR <dir>] [STYLESHEETS <files or globs...>]
#       [LIBRARIES <targets...>])
#
# STYLESHEETS names the sheets the app's C++ attaches, relative to the project root, in attach order;
# a glob expands, sorted, where it stands (after the bundled packages are staged). They are compiled
# into <namespace>_style_tables.hpp after the sheets the TSX imports, so the app calls
# AppHost::register_static_stylesheets(kStaticStylesheets) and parses no CSS at startup. A file may
# be outside the project root; editing it regenerates.
#
# Both run the TSX compiler (`tessera_codegen`) as a build step over the project's TSX import graph
# and compile the generated code through one fixed-name amalgamation translation unit
# (`--amalgamate`, issue #1846). The build system therefore needs no hand-kept output list: the
# generated base headers and generated/scaffolded `.cpp` files are discovered by the compiler at
# build time, and adding a component to TSX only needs that file to be passed (or be imported by
# the entry). Developer classes in DEV_DIR (default <root>/src) are written once by the generator,
# never rewritten. Their `.cpp` files may be listed in SOURCES (or in a linked target); any that is
# not listed is compiled through a second fixed-name unit, so the build that scaffolds a class also
# links it.

include_guard(GLOBAL)

include("${CMAKE_CURRENT_LIST_DIR}/TesseraAssets.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/TesseraGlyphs.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/TesseraPackages.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/TesseraDeveloperSources.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/TesseraAddOns.cmake" OPTIONAL)
# The generated-component precompiled header (issue #1893); installed next to this file in the SDK.
include("${CMAKE_CURRENT_LIST_DIR}/tessera_component_pch.cmake")

# The compiler executable: the build-tree target in a checkout, the installed imported executable
# (`Tessera::codegen_cli`) from a find_package() prefix, or an explicit TESSERA_CODEGEN_EXECUTABLE.
function(_tessera_codegen_tool out)
    if (TARGET tessera_codegen_cli)
        set(_tool tessera_codegen_cli)
    elseif (TARGET Tessera::codegen_cli)
        set(_tool Tessera::codegen_cli)
    elseif (DEFINED TESSERA_CODEGEN_EXECUTABLE AND NOT TESSERA_CODEGEN_EXECUTABLE STREQUAL "")
        set(_tool "${TESSERA_CODEGEN_EXECUTABLE}")
    else ()
        message(FATAL_ERROR
            "Tessera: tessera_codegen is not available. Use find_package(Tessera CONFIG) from an "
            "installed package, add_subdirectory/FetchContent of a checkout, or set "
            "TESSERA_CODEGEN_EXECUTABLE to a built tessera_codegen binary.")
    endif ()
    set(${out} "${_tool}" PARENT_SCOPE)
endfunction()

# The engine build's variant manifest (ADR-119, platform-caps-v1 section 9), used as the template
# for an app variant manifest: the installed package sets TESSERA_VARIANT_MANIFEST, and a checkout
# sets it on the codegen tool target (a normal variable would not cross into the app's scope).
function(_tessera_variant_template out tool)
    if (DEFINED TESSERA_VARIANT_MANIFEST AND NOT TESSERA_VARIANT_MANIFEST STREQUAL "" AND
        EXISTS "${TESSERA_VARIANT_MANIFEST}")
        set(${out} "${TESSERA_VARIANT_MANIFEST}" PARENT_SCOPE)
        return()
    endif ()
    if (TARGET "${tool}")
        get_target_property(_manifest "${tool}" TESSERA_VARIANT_MANIFEST)
        if (_manifest AND EXISTS "${_manifest}")
            set(${out} "${_manifest}" PARENT_SCOPE)
            return()
        endif ()
    endif ()
    message(FATAL_ERROR
        "Tessera: no engine variant manifest template found. Use an installed Tessera package, "
        "a checkout configured with tessera_variant.cmake, or set TESSERA_VARIANT_MANIFEST.")
endfunction()

# Where the bundled tessera-ui package root lives: TESSERA_PACKAGES_DIR from the caller or the
# installed package config, or <checkout>/packages for a checkout. Empty when none is present.
function(_tessera_default_packages out)
    if (DEFINED TESSERA_PACKAGES_DIR AND EXISTS "${TESSERA_PACKAGES_DIR}/tessera-ui")
        set(${out} "${TESSERA_PACKAGES_DIR}" PARENT_SCOPE)
        return()
    endif ()
    get_filename_component(_checkout "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
    if (EXISTS "${_checkout}/packages/tessera-ui")
        set(${out} "${_checkout}/packages" PARENT_SCOPE)
        return()
    endif ()
    get_filename_component(_prefix "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../../.." ABSOLUTE)
    if (EXISTS "${_prefix}/share/tessera/packages/tessera-ui")
        set(${out} "${_prefix}/share/tessera/packages" PARENT_SCOPE)
        return()
    endif ()
    set(${out} "" PARENT_SCOPE)
endfunction()

# Package roots are project-relative (`tessera.json` packages[].root = packages/tessera-ui), so the
# bundled tessera-ui is staged beside the project's sources and kept current. A file the project
# edited is never overwritten (TesseraPackages.cmake).
function(_tessera_stage_packages root packages_dir)
    if (packages_dir STREQUAL "" OR NOT EXISTS "${packages_dir}/tessera-ui")
        return()
    endif ()
    # Only projects whose tessera.json declares package roots (`packages`) use the bundled library;
    # a TSX-only project must not have packages/ copied into its source tree.
    set(_config "${root}/tessera.json")
    if (NOT EXISTS "${_config}")
        return()
    endif ()
    file(READ "${_config}" _text)
    string(JSON _entry ERROR_VARIABLE _error GET "${_text}" packages)
    if (_error OR _entry STREQUAL "null")
        return()
    endif ()
    tessera_sync_bundled_ui("${root}" "${packages_dir}")
endfunction()

function(_tessera_abs out value base)
    if (IS_ABSOLUTE "${value}")
        set(${out} "${value}" PARENT_SCOPE)
    else ()
        get_filename_component(_abs "${value}" ABSOLUTE BASE_DIR "${base}")
        set(${out} "${_abs}" PARENT_SCOPE)
    endif ()
endfunction()

# The STYLESHEETS entries as absolute paths, in the order given; an entry that matches nothing is an
# error, so a moved directory never silently ships an unstyled app.
function(_tessera_stylesheet_files out target root entries)
    set(_files "")
    foreach (_entry IN LISTS entries)
        _tessera_abs(_pattern "${_entry}" "${root}")
        if (_pattern MATCHES "[*?]")
            file(GLOB _found CONFIGURE_DEPENDS "${_pattern}")
            list(SORT _found)
        elseif (EXISTS "${_pattern}")
            set(_found "${_pattern}")
        else ()
            set(_found "")
        endif ()
        if (NOT _found)
            message(FATAL_ERROR "Tessera: ${target}: STYLESHEETS `${_entry}` matches no file")
        endif ()
        list(APPEND _files ${_found})
    endforeach ()
    set(${out} "${_files}" PARENT_SCOPE)
endfunction()

# The codegen custom command shared by both helpers. Sets <amalgamation_var> to the fixed-name
# translation unit that the target compiles, <developer_var> to the unit of the developer classes
# it does not list, and <stamp_var> to the rule's declared OUTPUT. When
# `variant_manifest` is non-empty, also reports used hooks (`--used-hooks`) and merges them into
# that app variant manifest (issue #1559).
function(_tessera_codegen_rule target root gen ns dev_dir packages_dir tsx_inputs stylesheets
                                variant_manifest amalgamation_var developer_var stamp_var)
    _tessera_codegen_tool(_tool)
    string(MAKE_C_IDENTIFIER "${target}" _ident)
    # TESSERA_CODEGEN_EXECUTABLE is a path, which $<TARGET_FILE:> does not accept.
    set(_tool_file "${_tool}")
    if (TARGET "${_tool}")
        set(_tool_file "$<TARGET_FILE:${_tool}>")
    endif ()
    set(_amalgamation "${gen}/${_ident}_generated.cpp")
    set(_stamp "${gen}/${_ident}_codegen.stamp")
    set(_developer_unit "${gen}/${_ident}_developer.cpp")
    set(_compiled_sources "${gen}/${_ident}_compiled_sources.txt")
    _tessera_defer_compiled_sources("${target}" "${_compiled_sources}")
    set(_used_hooks_flag "")
    set(_variant_command "")
    set(_variant_outputs "")
    set(_variant_byproducts "")
    if (NOT variant_manifest STREQUAL "")
        _tessera_variant_template(_engine_variant "${_tool}")
        set(_hooks "${gen}/${_ident}_used_hooks.txt")
        set(_used_hooks_flag --used-hooks "${_hooks}")
        set(_variant_command
            COMMAND ${CMAKE_COMMAND}
                "-DENGINE_MANIFEST=${_engine_variant}"
                "-DHOOKS_FILE=${_hooks}"
                "-DOUTPUT=${variant_manifest}"
                -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/tessera_app_variant.cmake")
        set(_variant_outputs "${variant_manifest}")
        set(_variant_byproducts "${_hooks}")
    endif ()
    set(_tsx_abs "")
    foreach (_tsx IN LISTS tsx_inputs)
        _tessera_abs(_one "${_tsx}" "${root}")
        list(APPEND _tsx_abs "${_one}")
    endforeach ()
    if (NOT _tsx_abs)
        message(FATAL_ERROR
            "Tessera: ${target} needs a TSX entry (ENTRY <file> or TSX <files...>)")
    endif ()

    # Every source-like input that can change the generated code, so an edit to an imported TSX,
    # stylesheet, locale, element manifest or developer class reruns the compiler. CONFIGURE_DEPENDS
    # re-globs when files are added.
    file(GLOB_RECURSE _inputs CONFIGURE_DEPENDS
        "${root}/ui/*.tsx" "${root}/ui/*.ts" "${root}/ui/*.css" "${root}/ui/*.json"
        "${root}/locales/*.json" "${root}/tessera.json"
        "${root}/src/*.hpp" "${root}/src/*.h")
    # Adding or deleting a developer .cpp changes what the developer unit includes; editing one does
    # not, so the rule depends on the list of names (rewritten only when it changes).
    file(GLOB _developer_cpps CONFIGURE_DEPENDS "${dev_dir}/*.cpp")
    list(JOIN _developer_cpps "\n" _developer_names)
    set(_developer_listing "${gen}/${_ident}_developer_files.txt")
    file(CONFIGURE OUTPUT "${_developer_listing}" CONTENT "@_developer_names@\n" @ONLY)
    # The project's own package copies are what the compiler reads.
    file(GLOB_RECURSE _staged_inputs CONFIGURE_DEPENDS
        "${root}/packages/*.tsx" "${root}/packages/*.css" "${root}/packages/*.json")
    list(APPEND _inputs ${_staged_inputs})
    if (EXISTS "${packages_dir}/tessera-ui")
        file(GLOB_RECURSE _package_inputs CONFIGURE_DEPENDS
            "${packages_dir}/tessera-ui/*.tsx" "${packages_dir}/tessera-ui/*.css"
            "${packages_dir}/tessera-ui/*.json")
        list(APPEND _inputs ${_package_inputs})
    endif ()

    # The attached sheets go through a list file: a large set would not fit on a Windows command line.
    set(_sheet_flag "")
    set(_sheet_inputs "")
    if (NOT stylesheets STREQUAL "")
        set(_sheet_list "${gen}/${_ident}_stylesheets.txt")
        _tessera_stylesheet_files(_sheet_inputs "${target}" "${root}" "${stylesheets}")
        list(JOIN _sheet_inputs "\n" _sheet_names)
        file(CONFIGURE OUTPUT "${_sheet_list}" CONTENT "@_sheet_names@\n" @ONLY)
        set(_sheet_flag --stylesheets "${_sheet_list}")
        list(APPEND _sheet_inputs "${_sheet_list}")
    endif ()

    set(_addon_outputs "")
    set(_addon_inputs "")
    if (COMMAND tessera_add_on_files)
        tessera_add_on_files(_addon_outputs _addon_inputs NAMESPACE "${ns}"
            GENERATED_DIR "${gen}" PROJECT_ROOT "${root}")
    endif ()

    # Every file the compiler may write into <gen> is a byproduct of the rule: the generated header
    # is what the target's own sources include, so the build graph must know its producer (the
    # compiler writes only changed files, and the include scanner records these headers). A file
    # created by the first run joins the list at the next configure; the first build is ordered by
    # the stamp below, which is enough for it.
    file(GLOB_RECURSE _generated CONFIGURE_DEPENDS "${gen}/*")
    list(REMOVE_ITEM _generated "${_stamp}" "${_amalgamation}" "${_developer_unit}"
        "${_compiled_sources}" "${_developer_listing}" "${gen}/${_ident}_stylesheets.txt"
        ${_addon_outputs} ${_variant_outputs} ${_variant_byproducts})

    add_custom_command(
        OUTPUT "${_stamp}"
        BYPRODUCTS "${_amalgamation}" "${_developer_unit}" ${_generated} ${_addon_outputs}
            ${_variant_outputs} ${_variant_byproducts}
        COMMAND ${CMAKE_COMMAND} -E make_directory "${gen}"
        COMMAND "${_tool_file}" --write --out "${gen}" --namespace "${ns}"
                --root "${root}" --dev-dir "${dev_dir}"
                --amalgamate "${_amalgamation}" --developer-unit "${_developer_unit}"
                --compiled-sources "${_compiled_sources}" ${_used_hooks_flag}
                ${_sheet_flag} ${_tsx_abs}
        ${_variant_command}
        # Touch only the stamp, the declared OUTPUT: the rule must run when an input changes, and
        # restat then prunes everything downstream that did not change. The generated files follow
        # write_if_changed, so an edit that changes no output leaves the headers and the
        # amalgamation untouched and no compile follows (previously the unconditional touch of the
        # amalgamation forced every project source to recompile).
        COMMAND ${CMAKE_COMMAND} -E touch "${_stamp}"
        DEPENDS ${_tool} ${_tsx_abs} ${_inputs} ${_addon_inputs} "${_compiled_sources}"
            "${_developer_listing}" ${_sheet_inputs}
        WORKING_DIRECTORY "${root}"
        COMMENT "Generating ${target} from TSX"
        VERBATIM)
    set(${amalgamation_var} "${_amalgamation}" PARENT_SCOPE)
    set(${developer_var} "${_developer_unit}" PARENT_SCOPE)
    set(${stamp_var} "${_stamp}" PARENT_SCOPE)
endfunction()

function(_tessera_library_list out)
    set(_libs "")
    foreach (_name IN LISTS ARGN)
        if (TARGET "${_name}")
            list(APPEND _libs "${_name}")
        endif ()
    endforeach ()
    set(${out} "${_libs}" PARENT_SCOPE)
endfunction()

# ---------------------------------------------------------------------------------------------
# tessera_add_app
# ---------------------------------------------------------------------------------------------
function(tessera_add_app target)
    cmake_parse_arguments(ARG ""
        "ENTRY;NAMESPACE;ROOT;DEV_DIR;GENERATED_DIR;PACKAGES_DIR;VARIANT_MANIFEST"
        "TSX;SOURCES;STYLESHEETS;LIBRARIES" ${ARGN})
    if (ARG_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR
            "tessera_add_app(${target}): unknown arguments ${ARG_UNPARSED_ARGUMENTS}")
    endif ()
    if (ARG_ROOT)
        _tessera_abs(_root "${ARG_ROOT}" "${CMAKE_CURRENT_SOURCE_DIR}")
    else ()
        set(_root "${CMAKE_CURRENT_SOURCE_DIR}")
    endif ()
    if (NOT ARG_NAMESPACE)
        string(MAKE_C_IDENTIFIER "${target}" _namespace)
    else ()
        set(_namespace "${ARG_NAMESPACE}")
    endif ()
    if (ARG_GENERATED_DIR)
        _tessera_abs(_gen "${ARG_GENERATED_DIR}" "${CMAKE_CURRENT_BINARY_DIR}")
    else ()
        set(_gen "${CMAKE_CURRENT_BINARY_DIR}/generated")
    endif ()
    if (ARG_DEV_DIR)
        _tessera_abs(_dev "${ARG_DEV_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
    else ()
        set(_dev "${_root}/src")
    endif ()
    if (ARG_PACKAGES_DIR)
        _tessera_abs(_packages "${ARG_PACKAGES_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
    else ()
        _tessera_default_packages(_packages)
    endif ()
    _tessera_stage_packages("${_root}" "${_packages}")

    set(_tsx ${ARG_TSX})
    if (ARG_ENTRY)
        list(APPEND _tsx "${ARG_ENTRY}")
    endif ()
    if (NOT _tsx)
        set(_tsx "${_root}/ui/App.tsx")
    endif ()
    if (ARG_VARIANT_MANIFEST)
        _tessera_abs(_variant_manifest "${ARG_VARIANT_MANIFEST}" "${CMAKE_CURRENT_BINARY_DIR}")
    else ()
        set(_variant_manifest "${CMAKE_CURRENT_BINARY_DIR}/tessera-variant.json")
    endif ()
    _tessera_codegen_rule(${target} "${_root}" "${_gen}" "${_namespace}" "${_dev}"
        "${_packages}" "${_tsx}" "${ARG_STYLESHEETS}" "${_variant_manifest}" _amalgamation _developer_unit
        _codegen_stamp)

    set(_sources ${ARG_SOURCES})
    add_executable(${target} ${_sources} "${_amalgamation}" "${_developer_unit}")
    # Order-only: every project source must compile after the compiler has run, but an unchanged
    # generated header must not force a recompile. The headers' producers are registered as
    # byproducts of the rule, and the include scanner rebuilds exactly the sources that include a
    # header the compiler rewrote (issue #1893).
    add_custom_target(${target}_codegen DEPENDS "${_codegen_stamp}")
    add_dependencies(${target} ${target}_codegen)
    target_include_directories(${target} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${_root}/src"
        "${_root}"
        "${_gen}"
        "${_gen}/src")
    target_compile_features(${target} PRIVATE cxx_std_23)
    # One amalgamation TU carries every generated base, so the framework and standard include set is
    # parsed there; precompile it once (issue #1893). Option TESSERA_PRECOMPILE_COMPONENT_HEADERS.
    tessera_precompile_component_headers(${target})

    set(_libs ${ARG_LIBRARIES})
    if (NOT _libs)
        if (TARGET Tessera::app_window)
            list(APPEND _libs Tessera::app_window)
        elseif (TARGET Tessera::app)
            list(APPEND _libs Tessera::app)
        endif ()
        list(APPEND _libs Tessera::harness_image Tessera::element_scene Tessera::lottie)
        _tessera_library_list(_libs ${_libs})
    endif ()
    if (_libs)
        target_link_libraries(${target} PRIVATE ${_libs})
    endif ()
    # A `<video>` or `<audio>` compiles into `MediaBinding` calls, and `app::PlatformMedia` is how the
    # window plays them. Both are static libraries: an app without media pulls in none of them.
    _tessera_library_list(_media Tessera::media_view Tessera::media_platform)
    if (_media)
        target_link_libraries(${target} PRIVATE ${_media})
    endif ()
    if (COMMAND tessera_apply_add_ons)
        tessera_apply_add_ons(${target} PROJECT_ROOT "${_root}")
    endif ()
    set_target_properties(${target} PROPERTIES
        TESSERA_GENERATED_DIR "${_gen}"
        TESSERA_APP_VARIANT_MANIFEST "${_variant_manifest}")
    message(STATUS "Tessera: app ${target} -> generated from ${_tsx} into ${_gen}")
    message(STATUS "Tessera: app ${target} variant manifest -> ${_variant_manifest}")
endfunction()

# ---------------------------------------------------------------------------------------------
# tessera_add_component_library
# ---------------------------------------------------------------------------------------------
function(tessera_add_component_library target)
    cmake_parse_arguments(ARG ""
        "NAMESPACE;ROOT;DEV_DIR;GENERATED_DIR;PACKAGES_DIR"
        "TSX;SOURCES;STYLESHEETS;LIBRARIES" ${ARGN})
    if (ARG_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR
            "tessera_add_component_library(${target}): unknown arguments "
            "${ARG_UNPARSED_ARGUMENTS}")
    endif ()
    if (ARG_ROOT)
        _tessera_abs(_root "${ARG_ROOT}" "${CMAKE_CURRENT_SOURCE_DIR}")
    else ()
        set(_root "${CMAKE_CURRENT_SOURCE_DIR}")
    endif ()
    if (NOT ARG_NAMESPACE)
        string(MAKE_C_IDENTIFIER "${target}" _namespace)
    else ()
        set(_namespace "${ARG_NAMESPACE}")
    endif ()
    if (ARG_GENERATED_DIR)
        _tessera_abs(_gen "${ARG_GENERATED_DIR}" "${CMAKE_CURRENT_BINARY_DIR}")
    else ()
        set(_gen "${CMAKE_CURRENT_BINARY_DIR}/generated")
    endif ()
    if (ARG_DEV_DIR)
        _tessera_abs(_dev "${ARG_DEV_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
    else ()
        set(_dev "${_root}/src")
    endif ()
    if (ARG_PACKAGES_DIR)
        _tessera_abs(_packages "${ARG_PACKAGES_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
    else ()
        _tessera_default_packages(_packages)
    endif ()
    _tessera_stage_packages("${_root}" "${_packages}")
    _tessera_codegen_rule(${target} "${_root}" "${_gen}" "${_namespace}" "${_dev}"
        "${_packages}" "${ARG_TSX}" "${ARG_STYLESHEETS}" "" _amalgamation _developer_unit _codegen_stamp)

    add_library(${target} STATIC ${ARG_SOURCES} "${_amalgamation}" "${_developer_unit}")
    # Same order-only rule as tessera_add_app (issue #1893).
    add_custom_target(${target}_codegen DEPENDS "${_codegen_stamp}")
    add_dependencies(${target} ${target}_codegen)
    target_include_directories(${target} PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${_root}/src"
        "${_root}"
        "${_gen}"
        "${_gen}/src")
    target_compile_features(${target} PUBLIC cxx_std_23)
    # Same generated-code include set as tessera_add_app (issue #1893).
    tessera_precompile_component_headers(${target})

    set(_libs ${ARG_LIBRARIES})
    if (NOT _libs)
        _tessera_library_list(_libs
            Tessera::scene Tessera::style Tessera::behavior Tessera::animation
            Tessera::layout Tessera::text_edit)
    endif ()
    if (_libs)
        target_link_libraries(${target} PUBLIC ${_libs})
    endif ()
    # The generated code of a `<video>` or `<audio>` needs this, whatever LIBRARIES names.
    _tessera_library_list(_media Tessera::media_view)
    if (_media)
        target_link_libraries(${target} PUBLIC ${_media})
    endif ()
    if (COMMAND tessera_apply_add_ons)
        tessera_apply_add_ons(${target} PROJECT_ROOT "${_root}")
    endif ()
    set_target_properties(${target} PROPERTIES TESSERA_GENERATED_DIR "${_gen}")
    message(STATUS "Tessera: component library ${target} -> generated from ${ARG_TSX} into ${_gen}")
endfunction()
