// SPDX-License-Identifier: MIT

#pragma once

#include <chrono>
#include <filesystem>
#include <span>
#include <string>

// One child process run for a tool that delegates to another of the repository's binaries (the
// `screenshot` tool and `tessera_preview`). The program and every argument are passed as they are:
// no shell is involved on any platform, so no argument can be read as a command.
namespace tessera::mcp {

enum class ChildOutcome {
    Exited,      // ran to the end; `exit_code` is its status
    Crashed,     // ended by a signal or an exception; `exit_code` names it
    TimedOut,    // still running at the deadline, then killed
    StartFailed, // never started; `output` says why
};

struct ChildResult {
    ChildOutcome outcome = ChildOutcome::StartFailed;
    long long exit_code = 0;
    // The last `kChildOutputBytes` of the child's stdout and stderr together.
    std::string output;
};

inline constexpr std::size_t kChildOutputBytes = 4096;

// Runs `program` with `arguments` and waits for it, at most `timeout`. The child's stdin is the
// null device and its stdout is captured: neither is ever the server's own, which carry the
// protocol.
[[nodiscard]] ChildResult run_child(const std::filesystem::path& program,
                                    std::span<const std::filesystem::path> arguments,
                                    std::chrono::milliseconds timeout);

// The running executable's own path, or empty where it cannot be read.
[[nodiscard]] std::filesystem::path current_executable_path();

} // namespace tessera::mcp
