// SPDX-License-Identifier: MIT
//
// The budget side of cold_path_probe (Campaign Phase 2): the flat-JSON loader and the <= checks
// against tests/golden/perf/cold_path_budget.json. Split out of cold_path_probe.cpp, which is at
// its size limit. The counting globals stay extern in the .cpp (the replaced operator new lives
// there), exactly as chart_scale_probe splits its shared declarations.

#pragma once

#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>

namespace cold_path {

// A flat JSON object of numbers: "key": number, ... Enough for a budget file, no parser library
// (chart_scale_probe's loader, copied line for line where it matters). The file must stay flat
// numbers: a string value would be misread as a key spanning to the value's closing quote.
inline std::map<std::string, double> load_budget(const char* path) {
    std::map<std::string, double> budget;
#ifdef _WIN32
    FILE* file = nullptr; // fopen is C4996 (fatal) under MSVC; fopen_s is the checked form
    if (fopen_s(&file, path, "rb") != 0) {
        file = nullptr;
    }
#else
    FILE* file = std::fopen(path, "rb");
#endif
    if (file == nullptr) {
        return budget;
    }
    std::string text;
    char buffer[4096];
    std::size_t read = 0;
    while ((read = std::fread(buffer, 1, sizeof(buffer), file)) > 0) {
        text.append(buffer, read);
    }
    std::fclose(file);
    std::size_t at = 0;
    while (true) {
        const std::size_t key_begin = text.find('"', at);
        if (key_begin == std::string::npos) {
            break;
        }
        const std::size_t key_end = text.find('"', key_begin + 1);
        const std::size_t colon = key_end == std::string::npos ? key_end : text.find(':', key_end);
        if (key_end == std::string::npos || colon == std::string::npos) {
            break;
        }
        char* end = nullptr;
        const double value = std::strtod(text.c_str() + colon + 1, &end);
        if (end == text.c_str() + colon + 1) {
            at = key_end + 1;
            continue;
        }
        budget[text.substr(key_begin + 1, key_end - key_begin - 1)] = value;
        at = static_cast<std::size_t>(end - text.c_str());
    }
    return budget;
}

// The gate state: null budget = print-only mode (no path argument).
inline bool g_ok = true;
inline const std::map<std::string, double>* g_budget = nullptr;

inline void check_le(const std::string& key, double actual) {
    if (g_budget == nullptr) {
        return;
    }
    const auto found = g_budget->find(key);
    if (found == g_budget->end()) {
        std::fprintf(stderr, "cold_path_probe: budget key %s missing from the JSON\n", key.c_str());
        g_ok = false;
        return;
    }
    if (actual > found->second) {
        std::fprintf(stderr, "cold_path_probe: %s measured %.0f exceeds budget %.0f\n", key.c_str(),
                     actual, found->second);
        g_ok = false;
    }
}

inline void check_true(bool condition, const char* what) {
    if (!condition) {
        std::fprintf(stderr, "cold_path_probe: FAIL %s\n", what);
        g_ok = false;
    }
}

// The lane whose allocation/byte keys apply (alloc_budget.json's rule: block counts are
// lane-varying; semantic counters share one exact key).
// libc++ (the macOS lane) is its own lane: its vector growth policy is not libstdc++'s, so the same
// frames move a different number of bytes (the structural insert frame, +29% on x86-64 Linux).
#if defined(_MSC_VER)
inline constexpr const char* kLane = "msvc";
#elif defined(_LIBCPP_VERSION)
inline constexpr const char* kLane = "libcxx";
#else
inline constexpr const char* kLane = "gcc";
#endif

} // namespace cold_path
