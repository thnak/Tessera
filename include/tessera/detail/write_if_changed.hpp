// SPDX-License-Identifier: MIT
//
// Write a generated file only when its bytes change.
//
// A generator that rewrites an unchanged output moves the file's mtime, and ninja then recompiles
// and relinks everything downstream even though nothing differs (the command is `restat`, but
// restat only prunes when the output did not move). Every build-time generator writes through this
// one helper so an identical result is a no-op: edit `tessera_codegen`, regenerate seventy
// outputs, and only the ones whose text really changed reach the compiler.
//
// A changed file is written to a sibling temp file and renamed over the target, so a reader (or a
// crashed generator) never sees a half-written header. The helper creates no directories: that
// stays a deliberate step of the caller, which knows whether a missing parent is an error.

#pragma once

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <string>
#include <string_view>
#include <system_error>

#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

namespace tessera::detail {

enum class WriteResult : unsigned char {
    Written,   // the target was missing or different and now holds the new bytes
    Unchanged, // the target already held exactly these bytes: not touched
    Failed,    // the target could not be read-compared or replaced; it is left as it was
};

// True when `path` exists, is a regular file and holds exactly `bytes`.
[[nodiscard]] inline bool file_holds(const std::filesystem::path& path, std::string_view bytes) {
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error) || error) {
        return false;
    }
    const std::uintmax_t size = std::filesystem::file_size(path, error);
    if (error || size != bytes.size()) {
        return false;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return false;
    }
    const std::string current((std::istreambuf_iterator<char>(in)),
                              std::istreambuf_iterator<char>());
    return current == bytes;
}

[[nodiscard]] inline long process_id() {
#if defined(_WIN32)
    return static_cast<long>(_getpid());
#else
    return static_cast<long>(::getpid());
#endif
}

// Atomic, content-compared write. Not `[[nodiscard]]`: the test emitters that ignore the result
// were already ignoring a failed `ofstream`, and a generator that cares checks `Failed`.
inline WriteResult write_if_changed(const std::filesystem::path& path, std::string_view bytes) {
    if (file_holds(path, bytes)) {
        return WriteResult::Unchanged;
    }
    // Two generators may share one output directory (and the same `automation.manifest.json`), and
    // ninja runs them in parallel: the temp name carries the process id so they never share one.
    std::filesystem::path temporary = path;
    temporary += ".tessera-tmp-" + std::to_string(process_id());
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) {
            return WriteResult::Failed;
        }
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        out.flush();
        if (!out) {
            out.close();
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            return WriteResult::Failed;
        }
    }
    std::error_code error;
    std::filesystem::rename(temporary, path, error);
    if (error) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        return WriteResult::Failed;
    }
    return WriteResult::Written;
}

} // namespace tessera::detail
