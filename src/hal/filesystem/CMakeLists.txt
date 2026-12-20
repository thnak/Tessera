# SPDX-License-Identifier: MIT
#
# The file-system HAL seam (ADR-020; ADR-050 AF7, issue #179). It owns the two primitives an atomic
# write cannot portably fake in C++:
#
#   * `replace(from, to)` - an *atomic* replace of an existing target. On Windows this is
#     `MoveFileEx(..., MOVEFILE_REPLACE_EXISTING)`; the C runtime `rename()` fails when the target
#     exists, and `std::filesystem::rename` is not specified to replace at all, so neither is used.
#     On POSIX it is `rename(2)`, which is atomic within a file system and replaces atomically.
#   * `flush(path)` / `flush_directory(path)` - `FlushFileBuffers` on Windows, `fsync` on POSIX,
#     including the directory flush that makes the new directory entry durable.
#
# Everything else (read/write/remove/list) is portable enough to be the same code on both lanes, but
# it lives here too because these are the calls the "never block the UI thread" rule is about: they
# are only ever legal from an `IoTaskExecutor` worker.

add_library(tessera_hal_filesystem STATIC
    filesystem.cpp)

# OS priority hints for the background I/O lane (issue #1859, ADR-147 decision 3). A small target of
# its own because both the file-system backend (per-handle FileIoPriorityHintInfo) and the runtime's
# background workers (thread class) use it, and neither should pull the other in.
add_library(tessera_hal_io_priority STATIC
    ${PROJECT_SOURCE_DIR}/src/hal/io_priority/io_priority.cpp)

target_include_directories(tessera_hal_io_priority PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_hal_io_priority PUBLIC cxx_std_23)

target_include_directories(tessera_hal_filesystem PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_link_libraries(tessera_hal_filesystem PRIVATE tessera_hal_io_priority)

# The private header that names the three platform primitives (replace/flush/flush-directory). The
# platform TUs live in src/platform/{windows,linux}, so they need this directory on the include path.
target_include_directories(tessera_hal_filesystem PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR})

target_compile_features(tessera_hal_filesystem PUBLIC cxx_std_23)

if (WIN32)
    target_sources(tessera_hal_filesystem PRIVATE
        ${PROJECT_SOURCE_DIR}/src/platform/windows/filesystem_win32.cpp)
else()
    target_sources(tessera_hal_filesystem PRIVATE
        ${PROJECT_SOURCE_DIR}/src/platform/linux/filesystem_posix.cpp)
    # ADR-147 decision 2 (issue #1859): the io_uring arm. Raw syscalls against the stable kernel
    # UAPI, so there is no liburing dependency; the runtime probe falls back to the bounded-chunk
    # loop on kernels or seccomp policies without it. Android and non-Linux POSIX keep the
    # fallback (recorded as not applicable in docs/design/disk-saturation.md).
    if (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT ANDROID)
        target_sources(tessera_hal_filesystem PRIVATE
            ${PROJECT_SOURCE_DIR}/src/platform/linux/io_uring_file.cpp)
        target_compile_definitions(tessera_hal_filesystem PRIVATE TESSERA_HAS_IO_URING=1)
    endif()
endif()
