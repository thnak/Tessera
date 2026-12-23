# SPDX-License-Identifier: MIT
#
# The file/directory watch HAL seam (ADR-020; issue #1898, docs/design/config.md). A leaf library:
# it links only the OS thread library, and an app that does not adopt `tessera_appfw_config` links
# none of it.

add_library(tessera_hal_filewatch STATIC)

if (WIN32)
    target_sources(tessera_hal_filewatch PRIVATE
        ${PROJECT_SOURCE_DIR}/src/platform/windows/file_watcher_win32.cpp)
elseif (CMAKE_SYSTEM_NAME STREQUAL "Linux" OR ANDROID)
    target_sources(tessera_hal_filewatch PRIVATE
        ${PROJECT_SOURCE_DIR}/src/platform/linux/file_watcher_inotify.cpp)
    find_package(Threads REQUIRED)
    target_link_libraries(tessera_hal_filewatch PRIVATE Threads::Threads)
else ()
    target_sources(tessera_hal_filewatch PRIVATE file_watcher_null.cpp)
endif ()

target_include_directories(tessera_hal_filewatch PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_hal_filewatch PUBLIC cxx_std_23)
