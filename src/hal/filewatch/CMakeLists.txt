# SPDX-License-Identifier: MIT
#
# The config change seams (ADR-020; issue #1898, docs/design/config.md): the file/directory watch
# and the persisted-environment read. A leaf library: it links only OS libraries, and an app that does not adopt `tessera_appfw_config` links
# none of it.

add_library(tessera_hal_filewatch STATIC)

if (WIN32)
    target_sources(tessera_hal_filewatch PRIVATE
        ${PROJECT_SOURCE_DIR}/src/platform/windows/file_watcher_win32.cpp
        ${PROJECT_SOURCE_DIR}/src/platform/windows/environment_registry_win32.cpp)
    target_link_libraries(tessera_hal_filewatch PRIVATE advapi32)
elseif (CMAKE_SYSTEM_NAME STREQUAL "Linux" OR ANDROID)
    target_sources(tessera_hal_filewatch PRIVATE
        ${PROJECT_SOURCE_DIR}/src/platform/linux/file_watcher_inotify.cpp
        environment_registry_null.cpp)
    find_package(Threads REQUIRED)
    target_link_libraries(tessera_hal_filewatch PRIVATE Threads::Threads)
else ()
    target_sources(tessera_hal_filewatch PRIVATE file_watcher_null.cpp environment_registry_null.cpp)
endif ()

target_include_directories(tessera_hal_filewatch PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_hal_filewatch PUBLIC cxx_std_23)
