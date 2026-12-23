# SPDX-License-Identifier: MIT
#
# guibench -- the gui-bench "app" scenario (Overview, Messages and empty pages), built like samples/notes.
#
# This project needs the Tessera framework. `tessera new` downloads nothing, so pick one of:
#
#   A. an installed Tessera SDK that provides TesseraConfig.cmake:
#        cmake --preset dev -DCMAKE_PREFIX_PATH=<sdk>
#   B. a Tessera checkout (builds the framework as part of this project):
#        cmake --preset dev -DTESSERA_SOURCE_DIR=<checkout>
#
# Route B is the one that works today; a release archive for route A is tracked by issue
# #77 and does not exist yet.

cmake_minimum_required(VERSION 3.24)
project(guibench LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Static linking is a hard requirement (ADR-012; tessera.json build.staticRuntime must be
# true). The app and the framework must agree on the C/C++ runtime, and this setting is
# inherited by add_subdirectory below, so set it before the framework is added.
if (MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif ()

set(TESSERA_SOURCE_DIR "" CACHE PATH
    "Tessera checkout to build this project against (route B). Empty: find_package")

if (TARGET tessera_app_window)
    # The framework's own build adds this directory so that a change that breaks the app fails its
    # build and ctest; the framework targets exist already.
    set(TESSERA_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../..")
elseif (TESSERA_SOURCE_DIR)
    # A framework checkout brings its own tests and PoCs; a new app wants neither.
    set(TESSERA_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(TESSERA_BUILD_POC OFF CACHE BOOL "" FORCE)
    add_subdirectory(${TESSERA_SOURCE_DIR} ${PROJECT_BINARY_DIR}/tessera)
else ()
    find_package(Tessera CONFIG REQUIRED)
endif ()

# The bundled component library (the `packages` entry of tessera.json resolves to packages/tessera-ui).
# A package root is project-relative, so it is staged here from the framework; packages/ is
# gitignored. Route A (an SDK) passes -DTESSERA_PACKAGES_DIR=<sdk>/packages.
set(TESSERA_PACKAGES_DIR "" CACHE PATH "Directory holding the tessera-ui package (route A)")
if (TESSERA_SOURCE_DIR)
    set(TESSERA_PACKAGES_DIR "${TESSERA_SOURCE_DIR}/packages")
endif ()
if (NOT EXISTS "${TESSERA_PACKAGES_DIR}/tessera-ui")
    message(FATAL_ERROR "tessera-ui not found: pass -DTESSERA_SOURCE_DIR=<checkout> or -DTESSERA_PACKAGES_DIR=<dir>")
endif ()
file(COPY "${TESSERA_PACKAGES_DIR}/tessera-ui" DESTINATION "${CMAKE_CURRENT_SOURCE_DIR}/packages")

# The font (IBM Plex Sans, OFL) comes from the framework's font pack; assets/ is gitignored. The app
# loads it at run time, so run it from the project root.
if (NOT EXISTS "${TESSERA_PACKAGES_DIR}/tessera-fonts/ibm-plex/fonts")
    message(FATAL_ERROR "tessera-fonts not found in ${TESSERA_PACKAGES_DIR}")
endif ()
foreach (weight Regular SemiBold Bold)
    file(COPY "${TESSERA_PACKAGES_DIR}/tessera-fonts/ibm-plex/fonts/IBMPlexSans-${weight}.ttf"
         DESTINATION "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts")
endforeach ()

# The row components come in two shapes (#1298 slice 0): "nested" is the app as authored, "flat" has the
# wrappers of the three fusible patterns removed by hand (the upper bound of node fusion). The chosen
# variant is staged into ui/variant/ (gitignored) at configure time, so a source tree holds one variant
# at a time; build the other one from a second checkout or re-configure.
set(GUIBENCH_VARIANT "nested" CACHE STRING "Row component variant: nested or flat")
set_property(CACHE GUIBENCH_VARIANT PROPERTY STRINGS nested flat)
if (NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/ui/variants/${GUIBENCH_VARIANT}")
    message(FATAL_ERROR "GUIBENCH_VARIANT must be nested or flat, got '${GUIBENCH_VARIANT}'")
endif ()
file(REMOVE_RECURSE "${CMAKE_CURRENT_SOURCE_DIR}/ui/variant")
file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/ui/variants/${GUIBENCH_VARIANT}/" DESTINATION "${CMAKE_CURRENT_SOURCE_DIR}/ui/variant")

# The generated base lives in the build output directory, never in the source tree
# (docs/guides/developer-workflow.md: generated code is build output, not committed).
set(GENERATED_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)
set(APP_TSX ${CMAKE_CURRENT_SOURCE_DIR}/ui/App.tsx)
file(MAKE_DIRECTORY ${GENERATED_DIR})

# Add-ons (ADR-082): a package of tessera.json whose tessera-package.json carries native
# sources, shaders or assets is built in by cmake/TesseraAddOns.cmake. Without a checkout
# (route A) the module is absent and no add-on resource is wired.
include("${TESSERA_SOURCE_DIR}/cmake/TesseraAddOns.cmake" OPTIONAL)
set(ADD_ON_OUTPUTS "")
set(ADD_ON_INPUTS "")
if (COMMAND tessera_add_on_files)
    tessera_add_on_files(ADD_ON_OUTPUTS ADD_ON_INPUTS NAMESPACE guibench GENERATED_DIR ${GENERATED_DIR})
endif ()

# `tessera_codegen` writes one generated base per component of the import graph into --out. The
# developer classes this project owns (`X.hpp`/`X.cpp` of GUIBENCH_COMPONENTS) live in src/ and
# `--dev-dir` tells the generator so: it scaffolds a missing one there and writes none into --out,
# and the generated `App.g.hpp`'s `#include "Shell.hpp"` finds the one definition through the
# include path (src/ is on guibench_core's), so no second `guibench::Shell` exists (#1224). The scaffolds
# of the bundled library components (a package root) stay in --out. A custom command has to list
# its outputs at configure time, which the CLI cannot give before it is built, so the list of
# generated files is kept by hand (`--list-outputs` writes the real one for a check:
# docs/guides/native-app.md, "Gaps").
set(GUIBENCH_LIBRARY_COMPONENTS Button Spinner Checkbox Icon IconGlyph Switch)
set(GUIBENCH_COMPONENTS App KpiCard NavRow SegmentButton ChartSlot SparkTick OrderLine MessageCard
    OverviewPage MessagesPage)
set(GENERATED_OUTPUTS ${GENERATED_DIR}/guibench_types.hpp ${GENERATED_DIR}/guibench_vector_assets.hpp
    ${GENERATED_DIR}/automation.manifest.json ${GENERATED_DIR}/services.d.ts)
set(GENERATED_SOURCES "")
foreach (component IN LISTS GUIBENCH_LIBRARY_COMPONENTS)
    list(APPEND GENERATED_OUTPUTS ${GENERATED_DIR}/${component}.g.hpp ${GENERATED_DIR}/${component}.hpp
         ${GENERATED_DIR}/${component}.cpp)
    list(APPEND GENERATED_SOURCES ${GENERATED_DIR}/${component}.cpp)
endforeach ()
foreach (component IN LISTS GUIBENCH_COMPONENTS)
    list(APPEND GENERATED_OUTPUTS ${GENERATED_DIR}/${component}.g.hpp)
endforeach ()
set(GUIBENCH_DEV_FILES "")
foreach (component IN LISTS GUIBENCH_COMPONENTS)
    list(APPEND GUIBENCH_DEV_FILES ${CMAKE_CURRENT_SOURCE_DIR}/src/${component}.hpp
         ${CMAKE_CURRENT_SOURCE_DIR}/src/${component}.cpp)
    list(APPEND GENERATED_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/src/${component}.cpp)
endforeach ()
file(GLOB GUIBENCH_UI_INPUTS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/ui/*.tsx
     ${CMAKE_CURRENT_SOURCE_DIR}/ui/variant/*.tsx ${CMAKE_CURRENT_SOURCE_DIR}/ui/services.json)

add_custom_command(
    OUTPUT ${GENERATED_OUTPUTS} ${ADD_ON_OUTPUTS}
    COMMAND $<TARGET_FILE:tessera_codegen_cli> --write
            --line-directives=$<IF:$<CONFIG:Debug>,on,off>
            --out ${GENERATED_DIR}
            --dev-dir ${CMAKE_CURRENT_SOURCE_DIR}/src --namespace guibench --root ${CMAKE_CURRENT_SOURCE_DIR} ${APP_TSX}
    DEPENDS tessera_codegen_cli ${GUIBENCH_UI_INPUTS} ${GUIBENCH_DEV_FILES} ${TESSERA_PACKAGES_DIR}/tessera-ui ${ADD_ON_INPUTS}
    COMMENT "Generating the guibench components from ui/*.tsx"
    VERBATIM)

# The app, as a library of its own so the TestApp tests link exactly what the window links.
add_library(guibench_core STATIC
    src/model.cpp src/dashboard_service.cpp
    ${GENERATED_SOURCES})
add_executable(guibench src/main.cpp src/bench.cpp)
target_link_libraries(guibench PRIVATE guibench_core)

target_include_directories(guibench_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src ${GENERATED_DIR})
target_compile_features(guibench_core PUBLIC cxx_std_23)
if (COMMAND tessera_apply_add_ons)
    tessera_apply_add_ons(guibench_core)
endif ()

# The window path and the appfw modules the composition root uses. The Tessera:: names are the
# installed-SDK spelling of the same targets.
if (TARGET tessera_app_window)
    target_link_libraries(guibench_core PUBLIC tessera_app_window tessera_harness_image
        tessera_appfw_core)
else ()
    target_link_libraries(guibench_core PUBLIC Tessera::app_window Tessera::harness_image
        Tessera::appfw_core)
endif ()

if (MSVC)
    target_compile_options(guibench_core PUBLIC /W4 /permissive- /utf-8)
else ()
    target_compile_options(guibench_core PUBLIC -Wall -Wextra -Wpedantic)
endif ()
