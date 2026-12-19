// SPDX-License-Identifier: MIT
//
// The shared generator write helper: an identical result must leave the file (and its mtime)
// alone, a different one must replace it atomically, and a failure must leave the old bytes.

#include "tessera/detail/write_if_changed.hpp"
#include "tessera/testing/err_stream.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>

namespace {

namespace fs = std::filesystem;
using tessera::detail::WriteResult;

int g_failures = 0;

void check(bool condition, const char* what) {
    if (!condition) {
        tessera::testing::err() << "write_if_changed: FAIL " << what << "\n";
        ++g_failures;
    }
}

std::string slurp(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

bool no_temp_files(const fs::path& dir) {
    for (const fs::directory_entry& entry : fs::directory_iterator(dir)) {
        if (entry.path().filename().string().find(".tessera-tmp") != std::string::npos) {
            return false;
        }
    }
    return true;
}

void test_write_then_skip(const fs::path& dir) {
    const fs::path target = dir / "out.g.hpp";
    check(tessera::detail::write_if_changed(target, "alpha") == WriteResult::Written,
          "a missing file is written");
    check(slurp(target) == "alpha", "the written bytes are the input");

    // Age the file so an accidental rewrite shows as a newer mtime (no wall clock is read).
    const auto old_time = fs::file_time_type::clock::now() - std::chrono::hours(1);
    fs::last_write_time(target, old_time);
    check(tessera::detail::write_if_changed(target, "alpha") == WriteResult::Unchanged,
          "identical bytes are reported unchanged");
    check(fs::last_write_time(target) == old_time, "identical bytes do not move the mtime");

    check(tessera::detail::write_if_changed(target, "alpha2") == WriteResult::Written,
          "a longer text replaces the file");
    check(slurp(target) == "alpha2", "the replacement bytes are on disk");
    check(tessera::detail::write_if_changed(target, "alph") == WriteResult::Written,
          "a shorter text replaces the file");
    check(slurp(target) == "alph", "no tail of the old text remains");
    check(tessera::detail::write_if_changed(target, "alpH") == WriteResult::Written,
          "a same-length different text replaces the file");
    check(slurp(target) == "alpH", "same-length replacement is on disk");
    check(no_temp_files(dir), "no temp file is left behind");
}

void test_empty_and_binary(const fs::path& dir) {
    const fs::path target = dir / "empty.txt";
    check(tessera::detail::write_if_changed(target, "") == WriteResult::Written,
          "an empty file is created");
    check(tessera::detail::write_if_changed(target, "") == WriteResult::Unchanged,
          "an empty file compares equal to empty text");
    const std::string binary("a\0b\r\n", 5);
    check(tessera::detail::write_if_changed(target, binary) == WriteResult::Written,
          "text with NUL and CRLF is written");
    check(slurp(target) == binary, "bytes round-trip with no newline translation");
    check(tessera::detail::write_if_changed(target, binary) == WriteResult::Unchanged,
          "binary text compares equal");
}

void test_failure_keeps_old_bytes(const fs::path& dir) {
    const fs::path missing_parent = dir / "no-such-dir" / "out.txt";
    check(tessera::detail::write_if_changed(missing_parent, "x") == WriteResult::Failed,
          "a missing parent directory is a failure, not a silent mkdir");
    check(!fs::exists(dir / "no-such-dir"), "the helper creates no directories");

    // A directory in the target's place cannot be replaced by a file.
    const fs::path blocked = dir / "blocked";
    fs::create_directories(blocked / "child");
    check(tessera::detail::write_if_changed(blocked, "x") == WriteResult::Failed,
          "a directory at the target path is a failure");
    check(fs::is_directory(blocked), "the failed write left the directory alone");
    check(no_temp_files(dir), "a failed rename removes its temp file");
}

} // namespace

int main() {
    std::error_code error;
    const fs::path dir = fs::temp_directory_path(error) / "tessera_write_if_changed_tests";
    fs::remove_all(dir, error);
    fs::create_directories(dir, error);
    test_write_then_skip(dir);
    test_empty_and_binary(dir);
    test_failure_keeps_old_bytes(dir);
    fs::remove_all(dir, error);
    return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
