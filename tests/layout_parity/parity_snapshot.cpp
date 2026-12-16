// SPDX-License-Identifier: MIT

#include "parity_snapshot.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace tessera::layout_parity {

namespace {

std::string without_carriage_returns(std::string text) {
    text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());
    return text;
}

std::string first_difference(const std::string& expected, const std::string& actual) {
    std::istringstream want(expected);
    std::istringstream got(actual);
    std::string want_line;
    std::string got_line;
    for (std::size_t line = 1;; ++line) {
        const bool more_want = static_cast<bool>(std::getline(want, want_line));
        const bool more_got = static_cast<bool>(std::getline(got, got_line));
        if (!more_want && !more_got) {
            return "texts differ only in the final newline";
        }
        if (more_want != more_got || want_line != got_line) {
            return "line " + std::to_string(line) +
                   "\n    committed: " + (more_want ? want_line : "<end of file>") +
                   "\n    produced:  " + (more_got ? got_line : "<end of file>");
        }
    }
}

} // namespace

bool read_text_file(const std::string& path, std::string& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return false;
    }
    std::ostringstream all;
    all << in.rdbuf();
    out = all.str();
    return true;
}

bool check_text_file(const std::string& path, bool update, std::string_view text,
                     std::vector<std::string>& problems) {
    const std::filesystem::path file(path);
    if (update) {
        std::error_code ignored;
        std::filesystem::create_directories(file.parent_path(), ignored);
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        if (!out) {
            problems.push_back("cannot write " + path);
            return false;
        }
        return true;
    }
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        problems.push_back(path +
                           ": missing; run layout_parity_tests --update and commit the file");
        return false;
    }
    std::ostringstream committed;
    committed << in.rdbuf();
    const std::string expected = without_carriage_returns(committed.str());
    const std::string actual(text);
    if (expected == actual) {
        return true;
    }
    problems.push_back(path + ": differs from the committed snapshot at " +
                       first_difference(expected, actual));
    return false;
}

bool check_snapshot(const SnapshotOptions& options, const std::string& file, std::string_view text,
                    std::vector<std::string>& problems) {
    return check_text_file(options.directory + "/" + file + ".txt", options.update, text, problems);
}

} // namespace tessera::layout_parity
