// SPDX-License-Identifier: MIT

#include "common.hpp"

#include <cstdlib>
#include <fstream>
#include <iterator>
#include <system_error>

namespace tessera::packaging {

namespace fs = std::filesystem;

Result<std::string> read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::unexpected("cannot read " + path.generic_string());
    }
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

Result<void> write_file(const fs::path& path, std::string_view bytes, std::uint32_t mode) {
    std::error_code error;
    if (!path.parent_path().empty()) {
        fs::create_directories(path.parent_path(), error);
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    out.close();
    if (error || !out) {
        return std::unexpected("cannot write " + path.generic_string());
    }
    if ((mode & 0111U) != 0U) {
        fs::permissions(path,
                        fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec,
                        fs::perm_options::add, error);
        if (error) {
            return std::unexpected("cannot make " + path.generic_string() + " executable");
        }
    }
    return {};
}

Result<void> write_tree(const fs::path& root, const Tree& tree) {
    for (const Entry& entry : tree) {
        const Result<void> written =
            write_file(root / fs::path(entry.path), entry.data, entry.mode);
        if (!written) {
            return written;
        }
    }
    return {};
}

void append_under(Tree& out, std::string_view prefix, const Tree& tree) {
    for (const Entry& entry : tree) {
        out.push_back(Entry{std::string(prefix) + "/" + entry.path, entry.data, entry.mode});
    }
}

std::string quote_argument(const fs::path& path) {
    const std::string text = path.string();
#if defined(_WIN32)
    return "\"" + text + "\""; // a Windows path cannot hold a double quote
#else
    std::string quoted = "'";
    for (const char c : text) {
        if (c == '\'') {
            quoted += "'\\''";
        } else {
            quoted += c;
        }
    }
    return quoted + "'";
#endif
}

bool run_command(const std::string& command) {
#if defined(_WIN32)
    // cmd.exe strips one pair of outer quotes, which a quoted program path needs.
    const std::string wrapped = "\"" + command + "\"";
    return std::system(wrapped.c_str()) == 0;
#else
    return std::system(command.c_str()) == 0;
#endif
}

std::string environment(const char* name) {
    const char* value = std::getenv(name);
    return value == nullptr ? std::string() : std::string(value);
}

fs::path find_program(std::string_view name) {
#if defined(_WIN32)
    constexpr char kSeparator = ';';
    const std::string file = std::string(name) + ".exe";
#else
    constexpr char kSeparator = ':';
    const std::string file(name);
#endif
    const std::string path = environment("PATH");
    std::size_t begin = 0;
    while (begin <= path.size()) {
        std::size_t end = path.find(kSeparator, begin);
        if (end == std::string::npos) {
            end = path.size();
        }
        if (end > begin) {
            const fs::path candidate = fs::path(path.substr(begin, end - begin)) / file;
            std::error_code error;
            if (fs::is_regular_file(candidate, error)) {
                return candidate;
            }
        }
        begin = end + 1;
    }
    return {};
}

} // namespace tessera::packaging
