// SPDX-License-Identifier: MIT

// The stable entry point of an installed app (docs/specs/packaging-v1.md section 2). It starts the
// executable of the slot named by `current`, with that slot as the working directory so the app
// finds its resources from any place it was started. In an install that updates itself (a slot has
// updater.json) the updater's `launch_boot` picks the slot first: it applies a consented update and
// rolls a twice-failed one back (updates-and-distribution-v1.md section 6.5).

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

#include "tessera/appfw/update/install_settings.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

namespace {

namespace fs = std::filesystem;

// The slot directory to run: `<root>/slots/<name>` for the name in `<root>/current`, which is "a"
// or "b". Empty when the file is missing or says anything else.
fs::path active_slot(const fs::path& root) {
    std::ifstream in(root / "current", std::ios::binary);
    std::string name;
    in >> name;
    if (name != "a" && name != "b") {
        return {};
    }
    return root / "slots" / name;
}

std::string utf8(const fs::path& path) {
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}

fs::path from_utf8(const std::string& text) {
    return fs::path(std::u8string(text.begin(), text.end()));
}

// The slot to start: what `current` names, or what the updater switched to.
fs::path boot_slot(const fs::path& root) {
    namespace update = tessera::appfw::update;
    const fs::path named = active_slot(root);
    if (named.empty()) {
        return named;
    }
    const auto files = tessera::hal::create_native_file_system();
    const auto host = update::native_update_host();
    const std::string base = utf8(root);
    const auto settings = update::find_install_settings(*files, *host, base);
    if (!settings) {
        return named;
    }
    const auto info = update::launch_boot(settings->install, *files, *host);
    return info ? from_utf8(info->slot_dir) : named;
}

} // namespace

#if defined(_WIN32)

int WINAPI wWinMain(HINSTANCE, HINSTANCE, wchar_t*, int) {
    std::wstring self(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, self.data(), static_cast<DWORD>(self.size()));
    if (length == 0 || length >= self.size()) {
        return 127;
    }
    self.resize(length);
    const fs::path path(self);
    const fs::path slot = boot_slot(path.parent_path());
    const fs::path app = slot / path.filename();
    std::error_code error;
    if (slot.empty() || !fs::is_regular_file(app, error)) {
        MessageBoxW(nullptr, L"The installation is incomplete. Reinstall the application.",
                    path.stem().c_str(), MB_OK | MB_ICONERROR);
        return 127;
    }
    SetEnvironmentVariableW(L"TESSERA_LAUNCH_CWD", fs::current_path(error).c_str());
    std::wstring command = GetCommandLineW();
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    // The app is a console-subsystem program: no console window of its own.
    if (!CreateProcessW(app.c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                        nullptr, slot.c_str(), &startup, &process)) {
        return 126;
    }
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return static_cast<int>(code);
}

#else

int main(int, char** argv) {
    std::error_code error;
    const fs::path self = fs::read_symlink("/proc/self/exe", error);
    if (error) {
        std::perror("launcher: /proc/self/exe");
        return 127;
    }
    const fs::path slot = boot_slot(self.parent_path());
    const fs::path app = slot / self.filename();
    if (slot.empty() || !fs::is_regular_file(app, error)) {
        std::fprintf(stderr, "%s: the installation is incomplete; reinstall it\n",
                     self.filename().c_str());
        return 127;
    }
    ::setenv("TESSERA_LAUNCH_CWD", fs::current_path(error).c_str(), 1);
    if (::chdir(slot.c_str()) != 0) {
        std::perror("launcher: chdir");
        return 126;
    }
    ::execv(app.c_str(), argv);
    std::perror("launcher: exec");
    return 126;
}

#endif
