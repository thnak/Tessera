// SPDX-License-Identifier: MIT

#include "child_process.hpp"

#include <system_error>
#include <vector>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#include <mach-o/dyld.h>
#endif

#if defined(TESSERA_NO_SUBPROCESS) || defined(__EMSCRIPTEN__) ||                                   \
    (defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
#define TESSERA_MCP_CHILD_NONE 1
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace tessera::mcp {
namespace {

#if !defined(TESSERA_MCP_CHILD_NONE)
// Keeps the tail only, so a chatty child cannot grow the server without bound.
void keep_tail(std::string& out, const char* bytes, std::size_t count) {
    out.append(bytes, count);
    if (out.size() > kChildOutputBytes) {
        out.erase(0, out.size() - kChildOutputBytes);
    }
}

constexpr std::chrono::milliseconds kPollSlice{10};
#endif

} // namespace

#if defined(TESSERA_MCP_CHILD_NONE)

ChildResult run_child(const std::filesystem::path&, std::span<const std::filesystem::path>,
                      std::chrono::milliseconds) {
    return ChildResult{ChildOutcome::StartFailed, 0, "this platform cannot start processes"};
}

std::filesystem::path current_executable_path() {
    return {};
}

#elif defined(_WIN32)

namespace {

// One argument quoted the way the C runtime of the child splits its command line: backslashes are
// literal except before a quote, where each is doubled.
void append_quoted(std::wstring& line, const std::wstring& argument) {
    if (!line.empty()) {
        line += L' ';
    }
    line += L'"';
    std::size_t slashes = 0;
    for (const wchar_t c : argument) {
        if (c == L'\\') {
            ++slashes;
            continue;
        }
        line.append(c == L'"' ? slashes * 2 + 1 : slashes, L'\\');
        slashes = 0;
        line += c;
    }
    line.append(slashes * 2, L'\\');
    line += L'"';
}

class Handle {
public:
    Handle() = default;
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    ~Handle() {
        close();
    }
    void close() noexcept {
        if (value != nullptr && value != INVALID_HANDLE_VALUE) {
            CloseHandle(value);
        }
        value = nullptr;
    }
    HANDLE value = nullptr;
};

void drain(HANDLE pipe, std::string& out) {
    char buffer[1024];
    DWORD available = 0;
    while (PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr) != 0 && available > 0) {
        DWORD read = 0;
        if (ReadFile(pipe, buffer, static_cast<DWORD>(sizeof buffer), &read, nullptr) == 0 ||
            read == 0) {
            return;
        }
        keep_tail(out, buffer, read);
    }
}

ChildResult start_failure() {
    return ChildResult{ChildOutcome::StartFailed, 0,
                       "Windows error " + std::to_string(GetLastError())};
}

} // namespace

ChildResult run_child(const std::filesystem::path& program,
                      std::span<const std::filesystem::path> arguments,
                      std::chrono::milliseconds timeout) {
    std::wstring line;
    append_quoted(line, program.wstring());
    for (const std::filesystem::path& argument : arguments) {
        append_quoted(line, argument.wstring());
    }

    SECURITY_ATTRIBUTES inherit{static_cast<DWORD>(sizeof(SECURITY_ATTRIBUTES)), nullptr, TRUE};
    Handle read_end;
    Handle write_end;
    Handle null_input;
    if (CreatePipe(&read_end.value, &write_end.value, &inherit, 0) == 0 ||
        SetHandleInformation(read_end.value, HANDLE_FLAG_INHERIT, 0) == 0) {
        return start_failure();
    }
    null_input.value = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                   &inherit, OPEN_EXISTING, 0, nullptr);
    if (null_input.value == INVALID_HANDLE_VALUE) {
        return start_failure();
    }

    // Only these two handles cross into the child, never the server's protocol streams.
    HANDLE inherited[] = {null_input.value, write_end.value};
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<unsigned char> storage(size);
    auto* attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
    if (InitializeProcThreadAttributeList(attributes, 1, 0, &size) == 0) {
        return start_failure();
    }
    if (UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited,
                                  sizeof inherited, nullptr, nullptr) == 0) {
        DeleteProcThreadAttributeList(attributes);
        return start_failure();
    }

    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = static_cast<DWORD>(sizeof startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = null_input.value;
    startup.StartupInfo.hStdOutput = write_end.value;
    startup.StartupInfo.hStdError = write_end.value;
    startup.lpAttributeList = attributes;
    PROCESS_INFORMATION info{};
    const BOOL started = CreateProcessW(program.wstring().c_str(), line.data(), nullptr, nullptr,
                                        TRUE, CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT,
                                        nullptr, nullptr, &startup.StartupInfo, &info);
    DeleteProcThreadAttributeList(attributes);
    if (started == 0) {
        return start_failure();
    }
    Handle process;
    Handle thread;
    process.value = info.hProcess;
    thread.value = info.hThread;
    write_end.close();

    ChildResult result;
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    for (;;) {
        drain(read_end.value, result.output);
        if (WaitForSingleObject(process.value, static_cast<DWORD>(kPollSlice.count())) ==
            WAIT_OBJECT_0) {
            break;
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            TerminateProcess(process.value, 1);
            WaitForSingleObject(process.value, INFINITE);
            drain(read_end.value, result.output);
            result.outcome = ChildOutcome::TimedOut;
            return result;
        }
    }
    drain(read_end.value, result.output);
    DWORD code = 0;
    GetExitCodeProcess(process.value, &code);
    result.exit_code = static_cast<long long>(code);
    // An unhandled exception ends a process with its NTSTATUS, which has the two top bits set.
    result.outcome = code >= 0xC0000000U ? ChildOutcome::Crashed : ChildOutcome::Exited;
    return result;
}

std::filesystem::path current_executable_path() {
    std::wstring buffer(32768, L'\0');
    const DWORD length =
        GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (length == 0 || length >= buffer.size()) {
        return {};
    }
    buffer.resize(length);
    return std::filesystem::path(buffer);
}

#else

namespace {

class Fd {
public:
    Fd() = default;
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    ~Fd() {
        close();
    }
    void close() noexcept {
        if (value >= 0) {
            ::close(value);
        }
        value = -1;
    }
    int value = -1;
};

// Reads what is there without waiting; false once every writer closed the pipe.
bool drain(int fd, std::string& out) {
    char buffer[1024];
    for (;;) {
        const ssize_t count = ::read(fd, buffer, sizeof buffer);
        if (count > 0) {
            keep_tail(out, buffer, static_cast<std::size_t>(count));
        } else if (count == 0) {
            return false;
        } else if (errno != EINTR) {
            return true;
        }
    }
}

} // namespace

ChildResult run_child(const std::filesystem::path& program,
                      std::span<const std::filesystem::path> arguments,
                      std::chrono::milliseconds timeout) {
    std::vector<std::string> storage;
    storage.reserve(arguments.size() + 1);
    storage.push_back(program.string());
    for (const std::filesystem::path& argument : arguments) {
        storage.push_back(argument.string());
    }
    std::vector<char*> argv;
    argv.reserve(storage.size() + 1);
    for (std::string& argument : storage) {
        argv.push_back(argument.data());
    }
    argv.push_back(nullptr);

    int ends[2] = {-1, -1};
    if (::pipe(ends) != 0) {
        return ChildResult{ChildOutcome::StartFailed, 0, std::strerror(errno)};
    }
    Fd read_end;
    Fd write_end;
    read_end.value = ends[0];
    write_end.value = ends[1];
    // The server is single-threaded, so setting the flags after `pipe` races nothing.
    ::fcntl(read_end.value, F_SETFD, FD_CLOEXEC);
    ::fcntl(write_end.value, F_SETFD, FD_CLOEXEC);
    ::fcntl(read_end.value, F_SETFL, O_NONBLOCK);

    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_adddup2(&actions, write_end.value, STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&actions, write_end.value, STDERR_FILENO);
    pid_t pid = -1;
    const int error = ::posix_spawn(&pid, argv[0], &actions, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    if (error != 0) {
        return ChildResult{ChildOutcome::StartFailed, 0, std::strerror(error)};
    }
    write_end.close();

    ChildResult result;
    bool open = true;
    int status = 0;
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    for (;;) {
        pollfd descriptor{open ? read_end.value : -1, POLLIN, 0};
        ::poll(&descriptor, 1, static_cast<int>(kPollSlice.count()));
        if (open) {
            open = drain(read_end.value, result.output);
        }
        const pid_t done = ::waitpid(pid, &status, WNOHANG);
        if (done == pid) {
            break;
        }
        if (done < 0 && errno != EINTR) {
            result.output = std::strerror(errno);
            return result;
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            ::kill(pid, SIGKILL);
            while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
            }
            result.outcome = ChildOutcome::TimedOut;
            return result;
        }
    }
    if (open) {
        (void)drain(read_end.value, result.output);
    }
    if (WIFEXITED(status)) {
        result.outcome = ChildOutcome::Exited;
        result.exit_code = WEXITSTATUS(status);
    } else {
        result.outcome = ChildOutcome::Crashed;
        result.exit_code = WIFSIGNALED(status) ? WTERMSIG(status) : 0;
    }
    return result;
}

std::filesystem::path current_executable_path() {
#if defined(__APPLE__)
    char buffer[4096];
    auto size = static_cast<std::uint32_t>(sizeof buffer);
    if (_NSGetExecutablePath(buffer, &size) != 0) {
        return {};
    }
    return std::filesystem::path(buffer);
#else
    std::error_code error;
    std::filesystem::path self = std::filesystem::read_symlink("/proc/self/exe", error);
    return error ? std::filesystem::path() : self;
#endif
}

#endif

} // namespace tessera::mcp
