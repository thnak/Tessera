// SPDX-License-Identifier: MIT

#pragma once

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <system_error>

// The tiny check harness shared by the app identity tests (tools/identity): a failure prints and is
// counted, the process exit code is the count, so a test binary needs no framework.
namespace identity_test {

inline int g_failures = 0;

inline void check(bool condition, const std::string& what) {
    if (!condition) {
        ++g_failures;
        std::fprintf(stderr, "FAIL: %s\n", what.c_str());
    }
}

inline bool contains(std::string_view text, std::string_view needle) {
    return text.find(needle) != std::string_view::npos;
}

inline std::string read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

inline void write_file(const std::filesystem::path& path, std::string_view bytes) {
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

inline std::filesystem::path fresh_dir(const std::filesystem::path& path) {
    std::error_code error;
    std::filesystem::remove_all(path, error);
    std::filesystem::create_directories(path, error);
    return path;
}

// Compares `bytes` with the golden `name` under TESSERA_IDENTITY_GOLDEN_DIR. With `update` the
// golden is rewritten instead (run the test binary with --update-goldens, review the diff).
inline void check_golden(std::string_view name, const std::string& bytes, bool update) {
    const std::filesystem::path path =
        std::filesystem::path(TESSERA_IDENTITY_GOLDEN_DIR) / std::string(name);
    if (update) {
        write_file(path, bytes);
        return;
    }
    const std::string expected = read_file(path);
    check(!expected.empty() && expected == bytes, "golden matches: " + std::string(name));
}

inline std::string hex_dump(std::string_view bytes) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        const auto u = static_cast<unsigned char>(bytes[i]);
        out += kHex[u >> 4U];
        out += kHex[u & 0xFU];
        out += (i % 16 == 15 || i + 1 == bytes.size()) ? '\n' : ' ';
    }
    return out;
}

} // namespace identity_test
