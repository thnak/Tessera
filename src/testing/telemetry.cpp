// SPDX-License-Identifier: MIT

#include "tessera/diagnostics/log.hpp"
#include "tessera/diagnostics/metrics.hpp"
#include "tessera/testing/telemetry.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>

#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

namespace tessera::testing {
namespace {

namespace diag = tessera::diagnostics;

// MSVC deprecates getenv and fopen (C4996, an error under /WX); the _s forms are its replacements.
std::string env_value(const char* name) {
#if defined(_WIN32)
    char* buffer = nullptr;
    std::size_t size = 0;
    if (_dupenv_s(&buffer, &size, name) != 0 || buffer == nullptr) {
        return {};
    }
    std::string value(buffer);
    std::free(buffer); // NOLINT(cppcoreguidelines-no-malloc,cppcoreguidelines-owning-memory)
    return value;
#else
    const char* value = std::getenv(name); // NOLINT(concurrency-mt-unsafe): read once at first use
    return value == nullptr ? std::string() : std::string(value);
#endif
}

std::FILE* open_append(const char* path) {
#if defined(_WIN32)
    std::FILE* file = nullptr;
    return fopen_s(&file, path, "ab") == 0 ? file : nullptr;
#else
    return std::fopen(path, "ab");
#endif
}

// Writes the record's message as one line; the message is already a complete JSON document.
class JsonLineSink final : public diag::LogSink {
public:
    explicit JsonLineSink(std::FILE* file)
        : file_(file) {}
    ~JsonLineSink() override {
        if (file_ != nullptr) {
            std::fclose(file_);
        }
    }

    void write(const diag::LogRecord& record) override {
        std::fwrite(record.message.data(), 1, record.message.size(), file_);
        std::fputc('\n', file_);
        std::fflush(file_);
    }

private:
    std::FILE* file_ = nullptr;
};

struct Telemetry {
    explicit Telemetry(std::FILE* file)
        : sink(file),
          start(std::chrono::steady_clock::now()) {
        // Paths never appear in a line, and a case name must reach the file exactly as written.
        logger.set_config(diag::LogConfig{.redact_paths = false});
        logger.add_sink(sink);
        cases_id = metrics.add_counter("cases");
        failures_id = metrics.add_counter("failures");
    }

    void emit(std::string_view event) {
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start);
        logger.log(diag::LogLevel::Info, diag::LogCategory::App,
                   format_telemetry_line(
                       event, current_case, metrics.value(cases_id), metrics.value(failures_id),
                       static_cast<std::uint64_t>(elapsed.count()), process_id()));
    }

    [[nodiscard]] static std::uint64_t process_id() {
#if defined(_WIN32)
        return static_cast<std::uint64_t>(_getpid());
#else
        return static_cast<std::uint64_t>(getpid());
#endif
    }

    JsonLineSink sink;
    diag::Logger logger;
    diag::MetricsRegistry metrics{8};
    std::size_t cases_id = 0;
    std::size_t failures_id = 0;
    std::chrono::steady_clock::time_point start;
    std::string current_case;
};

struct State {
    bool resolved = false;
    std::unique_ptr<Telemetry> telemetry;
};

State& state() {
    static State instance;
    return instance;
}

Telemetry* active() {
    State& s = state();
    if (!s.resolved) {
        s.resolved = true;
        const std::string path = env_value("TESSERA_TEST_TELEMETRY");
        if (!path.empty()) {
            if (std::FILE* file = open_append(path.c_str())) {
                s.telemetry = std::make_unique<Telemetry>(file);
            }
        }
    }
    return s.telemetry.get();
}

void append_escaped(std::string& out, std::string_view text) {
    constexpr std::string_view kHex = "0123456789abcdef";
    for (const char c : text) {
        const auto u = static_cast<unsigned char>(c);
        switch (c) {
        case '"':
            out.append("\\\"");
            break;
        case '\\':
            out.append("\\\\");
            break;
        case '\n':
            out.append("\\n");
            break;
        case '\r':
            out.append("\\r");
            break;
        case '\t':
            out.append("\\t");
            break;
        default:
            if (u < 0x20) {
                out.append("\\u00");
                out.push_back(kHex[u >> 4]);
                out.push_back(kHex[u & 0xf]);
            } else {
                out.push_back(c);
            }
        }
    }
}

} // namespace

std::string format_telemetry_line(std::string_view event, std::string_view case_name,
                                  std::uint64_t cases, std::uint64_t failures, std::uint64_t ms,
                                  std::uint64_t pid) {
    std::string line = "{\"event\":\"";
    append_escaped(line, event);
    line.append("\",\"case\":\"");
    append_escaped(line, case_name);
    line.append("\",\"cases\":").append(std::to_string(cases));
    line.append(",\"failures\":").append(std::to_string(failures));
    line.append(",\"ms\":").append(std::to_string(ms));
    line.append(",\"pid\":").append(std::to_string(pid));
    line.push_back('}');
    return line;
}

void telemetry_configure(const char* path) {
    State& s = state();
    s.resolved = true;
    s.telemetry.reset();
    if (path != nullptr && *path != '\0') {
        if (std::FILE* file = open_append(path)) {
            s.telemetry = std::make_unique<Telemetry>(file);
        }
    }
}

void telemetry_note_case(std::string_view name) {
    if (Telemetry* t = active()) {
        t->current_case.assign(name);
        t->metrics.increment(t->cases_id);
        t->emit("case");
    }
}

void telemetry_note_failure() {
    if (Telemetry* t = active()) {
        t->metrics.increment(t->failures_id);
        t->emit("failure");
    }
}

} // namespace tessera::testing
