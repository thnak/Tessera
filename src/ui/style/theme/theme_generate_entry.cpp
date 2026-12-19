// SPDX-License-Identifier: MIT

#include "tessera/ui/style/theme/theme_generate.hpp"
#include "theme_generate_entry.h"

#include <cstdlib>
#include <cstring>
#include <string>

namespace {

namespace style = tessera::ui::style;

std::string& error_slot() {
    static std::string slot;
    return slot;
}

// The caller is JavaScript, which cannot receive or free a std::string; a null return is an error
// the page reports, not a crash.
char* duplicate_out(const std::string& text) {
    char* out = static_cast<char*>(std::malloc(text.size() + 1));
    if (out == nullptr) {
        return nullptr;
    }
    std::memcpy(out, text.c_str(), text.size() + 1);
    return out;
}

} // namespace

extern "C" {

const char* tessera_theme_generate(const char* seed, const char* id_prefix) {
    error_slot().clear();
    if (seed == nullptr) {
        error_slot() = "TESSERA_THEME_SEED: no seed color";
        return nullptr;
    }
    style::ThemeGenerateOptions options;
    if (id_prefix != nullptr && *id_prefix != '\0') {
        options.id_prefix = id_prefix;
    }
    const auto asset = style::generate_instrument_theme(seed, options);
    if (!asset) {
        error_slot() = std::string(style::theme_generate_error_code_name(asset.error().code)) +
                       ": " + asset.error().message;
        return nullptr;
    }
    const char* out = duplicate_out(style::format_theme_asset(*asset));
    if (out == nullptr) {
        error_slot() = "TESSERA_THEME_SEED: out of memory";
    }
    return out;
}

const char* tessera_theme_last_error() {
    return error_slot().c_str();
}

void tessera_free(const char* text) {
    std::free(const_cast<char*>(text));
}
}
