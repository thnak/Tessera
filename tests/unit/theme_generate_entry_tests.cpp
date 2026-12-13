// SPDX-License-Identifier: MIT

// The theme generator's C ABI (issue #1017): the page's seed action gets the bytes the CLI writes,
// and a failure is a null plus a sentence, never a crash.

#include "tessera/testing/err_stream.hpp"
#include "theme_generate_entry.h"

#include <fstream>
#include <sstream>
#include <string>

namespace {

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "theme_generate_entry: " << message << "\n";
        ++failures;
    }
}

std::string read_text(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    tessera::testing::TextBuilder text;
    text << file.rdbuf();
    return text.str();
}

} // namespace

int main() {
    const std::string golden =
        read_text(std::string(TESSERA_THEME_GOLDEN_DIR) + "/blue.theme.json");
    check(!golden.empty(), "the golden is readable");

    const char* blue = tessera_theme_generate("#0000ff", nullptr);
    check(blue != nullptr, "a valid seed generates");
    if (blue != nullptr) {
        check(golden == blue, "the text equals the CLI golden for #0000ff");
        tessera_free(blue);
    }

    const char* empty_prefix = tessera_theme_generate("#0000ff", "");
    check(empty_prefix != nullptr && golden == empty_prefix, "an empty prefix is the default");
    tessera_free(empty_prefix);

    const char* named = tessera_theme_generate("#ff6a00", "brand");
    check(named != nullptr, "a named prefix generates");
    if (named != nullptr) {
        const std::string text = named;
        check(text.find("\"brand-light\"") != std::string::npos &&
                  text.find("\"brand-high-contrast\"") != std::string::npos &&
                  text.find("instrument-") == std::string::npos,
              "the prefix names every theme");
        tessera_free(named);
    }

    check(tessera_theme_generate("not a color", nullptr) == nullptr, "a bad seed is null");
    check(std::string(tessera_theme_last_error()).starts_with("TESSERA_THEME_SEED: "),
          "the error names the seed code");
    check(tessera_theme_generate("#0000ff", "Bad Prefix") == nullptr, "a bad prefix is null");
    check(std::string(tessera_theme_last_error()).starts_with("TESSERA_THEME_ID_PREFIX: "),
          "the error names the prefix code");
    check(tessera_theme_generate(nullptr, nullptr) == nullptr, "no seed is null");
    const char* again = tessera_theme_generate("#0000ff", nullptr);
    check(again != nullptr && std::string(tessera_theme_last_error()).empty(),
          "a success clears the error");
    tessera_free(again);
    tessera_free(nullptr);

    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "theme_generate_entry: ok\n";
    return 0;
}
