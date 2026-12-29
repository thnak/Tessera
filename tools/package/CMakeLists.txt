# SPDX-License-Identifier: MIT

# `tessera package` (docs/specs/packaging-v1.md): turns a built app into installable artifacts.
# A build-host tool; the launcher is the one program here that ships inside a package.
add_executable(tessera_launcher launcher/launcher.cpp)
target_compile_features(tessera_launcher PRIVATE cxx_std_23)
# Apply and rollback of updates: the launcher's half of the updater, which has no network code.
target_link_libraries(tessera_launcher PRIVATE tessera_appfw_update_launch)
if (WIN32)
    set_target_properties(tessera_launcher PROPERTIES WIN32_EXECUTABLE TRUE)
endif ()

add_library(tessera_packager STATIC
    src/archive.cpp
    src/common.cpp
    src/driver.cpp
    src/install_scripts.cpp
    src/linux_desktop.cpp
    src/linux_formats.cpp
    src/msi.cpp
    src/msix.cpp
    src/package_config.cpp
    src/payload.cpp)

target_include_directories(tessera_packager PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src
    PRIVATE ${PROJECT_SOURCE_DIR}/tools/identity/src)
target_compile_features(tessera_packager PUBLIC cxx_std_23)
target_link_libraries(tessera_packager
    PUBLIC tessera_app_identity
    PRIVATE tessera_automation tessera_stb tessera_appfw_update_publish
    tessera_appfw_update_launch)
# Build-tree fallbacks: an installed tool finds the launcher and the license files beside itself.
target_compile_definitions(tessera_packager PRIVATE
    TESSERA_SOURCE_ROOT="${PROJECT_SOURCE_DIR}"
    TESSERA_LAUNCHER_PATH="$<TARGET_FILE:tessera_launcher>")
if (MSVC)
    target_compile_definitions(tessera_packager PRIVATE _CRT_SECURE_NO_WARNINGS)
endif ()
add_dependencies(tessera_packager tessera_launcher)

add_executable(tessera_package_cli src/main.cpp)
target_link_libraries(tessera_package_cli PRIVATE tessera_packager)
set_target_properties(tessera_package_cli PROPERTIES OUTPUT_NAME tessera_package)

if (TESSERA_BUILD_TESTS)
    add_executable(package_tests ${PROJECT_SOURCE_DIR}/tests/unit/package_tests.cpp)
    target_link_libraries(package_tests PRIVATE tessera_packager tessera_stb)
    add_test(NAME package_unit COMMAND package_tests)
endif ()

# The same command as `tessera package` of the harness CLI.
if (TARGET tessera_harness_cli)
    target_link_libraries(tessera_harness_cli PRIVATE tessera_packager)
    target_compile_definitions(tessera_harness_cli PRIVATE TESSERA_HAS_PACKAGER)
endif ()
