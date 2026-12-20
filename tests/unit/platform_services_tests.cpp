// SPDX-License-Identifier: MIT
//
// The window-less OS service slots (ADR-142 landing 5): `ManualPlatform::clipboard()` is the one
// process clipboard, and the default tray/notification slots return null while reporting the
// unsupported path once per platform instance.

#include "tessera/hal/manual_platform.hpp"
#include "tessera/runtime/clock.hpp"

#include <cstdio>
#include <string>
#include <string_view>

#if defined(_WIN32)
#include <io.h>
#else
#include <unistd.h>
#endif

namespace {

int g_failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "platform_services: %s\n", message);
        ++g_failures;
    }
}

std::size_t count_occurrences(std::string_view text, std::string_view needle) {
    std::size_t count = 0;
    for (std::size_t at = text.find(needle); at != std::string_view::npos;
         at = text.find(needle, at + needle.size())) {
        ++count;
    }
    return count;
}

// MSVC deprecates tmpfile (C4996, an error under /WX); tmpfile_s is its replacement.
std::FILE* open_tmpfile() {
#if defined(_WIN32)
    std::FILE* file = nullptr;
    return tmpfile_s(&file) == 0 ? file : nullptr;
#else
    return std::tmpfile();
#endif
}

struct CapturedStderr {
    CapturedStderr()
        : file(open_tmpfile()) {
        if (file == nullptr) {
            return;
        }
        std::fflush(stderr);
#if defined(_WIN32)
        saved = _dup(_fileno(stderr));
        (void)_dup2(_fileno(file), _fileno(stderr));
#else
        saved = dup(fileno(stderr));
        (void)dup2(fileno(file), fileno(stderr));
#endif
    }

    ~CapturedStderr() {
        restore();
        if (file != nullptr) {
            std::fclose(file);
        }
    }

    std::string finish() {
        restore();
        if (file == nullptr) {
            return {};
        }
        std::rewind(file);
        std::string text;
        char buffer[512];
        while (const std::size_t got = std::fread(buffer, 1, sizeof buffer, file)) {
            text.append(buffer, got);
        }
        return text;
    }

    std::FILE* file = nullptr;

private:
    void restore() {
        if (saved < 0 || restored) {
            return;
        }
        std::fflush(stderr);
#if defined(_WIN32)
        (void)_dup2(saved, _fileno(stderr));
        (void)_close(saved);
#else
        (void)dup2(saved, fileno(stderr));
        (void)close(saved);
#endif
        saved = -1;
        restored = true;
    }

    int saved = -1;
    bool restored = false;
};

void default_services_report_once() {
    tessera::runtime::ManualClock clock;
    tessera::hal::ManualPlatform platform(clock);

    std::string captured;
    {
        CapturedStderr capture;
        expect(platform.tray() == nullptr, "tray defaults to null");
        expect(platform.tray() == nullptr, "tray keeps returning null");
        expect(platform.notifications() == nullptr, "notifications default to null");
        expect(platform.notifications() == nullptr, "notifications keep returning null");
        captured = capture.finish();
    }
    expect(count_occurrences(captured, "TESSERA_PLATFORM_UNSUPPORTED: tray ") == 1,
           "the unsupported tray path is reported once");
    expect(count_occurrences(captured, "TESSERA_PLATFORM_UNSUPPORTED: notifications ") == 1,
           "the unsupported notifications path is reported once");

    std::string captured_again;
    {
        CapturedStderr capture;
        expect(platform.tray() == nullptr && platform.notifications() == nullptr,
               "later probes still return null");
        captured_again = capture.finish();
    }
    expect(captured_again.empty(), "a later probe does not report the unsupported path again");
}

void clipboard_is_the_process_service() {
    tessera::runtime::ManualClock clock;
    tessera::hal::ManualPlatform platform(clock);
    tessera::hal::Clipboard& first = platform.clipboard();
    tessera::hal::Clipboard& second = platform.clipboard();
    expect(&first == &second, "clipboard returns the one process service");
    expect(first.write_text("service").has_value(), "the platform clipboard accepts a write");
    const auto read = first.read_text();
    expect(read.has_value() && *read == "service", "the platform clipboard round-trips");
}

} // namespace

int main() {
    default_services_report_once();
    clipboard_is_the_process_service();
    if (g_failures != 0) {
        std::fprintf(stderr, "platform_services: %d failure(s)\n", g_failures);
        return 1;
    }
    return 0;
}
