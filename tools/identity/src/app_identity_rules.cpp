// SPDX-License-Identifier: MIT

// The pure string rules of the app identity (docs/specs/app-identity-v1.md): the application id,
// the default names, the category table, SemVer. No JSON, no filesystem.

#include "app_identity.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace tessera::identity {
namespace {

// Android turns the application id into a Java package, so a keyword cannot be a segment.
constexpr std::array<std::string_view, 53> kJavaKeywords{
    "abstract", "assert", "boolean",    "break",     "byte",       "case",      "catch",
    "char",     "class",  "const",      "continue",  "default",    "do",        "double",
    "else",     "enum",   "extends",    "final",     "finally",    "float",     "for",
    "goto",     "if",     "implements", "import",    "instanceof", "int",       "interface",
    "long",     "native", "new",        "package",   "private",    "protected", "public",
    "return",   "short",  "static",     "strictfp",  "super",      "switch",    "synchronized",
    "this",     "throw",  "throws",     "transient", "try",        "void",      "volatile",
    "while",    "true",   "false",      "null"};

constexpr std::array<CategoryInfo, 13> kCategories{{
    {"AudioVideo", "entertainment", "video", "public.app-category.video"},
    {"Audio", "music", "audio", "public.app-category.music"},
    {"Video", "entertainment", "video", "public.app-category.video"},
    {"Development", "productivity", "productivity", "public.app-category.developer-tools"},
    {"Education", "education", "", "public.app-category.education"},
    {"Game", "games", "game", "public.app-category.games"},
    {"Graphics", "photo", "image", "public.app-category.graphics-design"},
    {"Network", "utilities", "", "public.app-category.utilities"},
    {"Office", "productivity", "productivity", "public.app-category.productivity"},
    {"Science", "education", "", "public.app-category.education"},
    {"Settings", "utilities", "", "public.app-category.utilities"},
    {"System", "utilities", "", "public.app-category.utilities"},
    {"Utility", "utilities", "", "public.app-category.utilities"},
}};

bool lower_alpha(char c) {
    return c >= 'a' && c <= 'z';
}
bool segment_char(char c) {
    return lower_alpha(c) || (c >= '0' && c <= '9') || c == '_';
}

bool read_number(std::string_view text, std::size_t& pos, std::uint32_t& out) {
    const std::size_t start = pos;
    while (pos < text.size() && text[pos] >= '0' && text[pos] <= '9') {
        ++pos;
    }
    if (pos == start || pos - start > 9 || (text[start] == '0' && pos - start > 1)) {
        return false;
    }
    std::from_chars(text.data() + start, text.data() + pos, out);
    return true;
}

} // namespace

bool has_errors(const std::vector<Diagnostic>& diagnostics) noexcept {
    return std::any_of(diagnostics.begin(), diagnostics.end(),
                       [](const Diagnostic& d) { return d.severity == Severity::Error; });
}

std::string format_diagnostic(const Diagnostic& diagnostic) {
    std::string text = diagnostic.severity == Severity::Error ? "error " : "warning ";
    text += diagnostic.code + ": " + diagnostic.field + ": " + diagnostic.message;
    return text;
}

bool is_icon_size(std::uint32_t size) noexcept {
    return std::find(kIconSizes.begin(), kIconSizes.end(), size) != kIconSizes.end();
}

bool is_valid_app_id(std::string_view id, std::string* why) {
    const auto fail = [&](std::string message) {
        if (why != nullptr) {
            *why = std::move(message);
        }
        return false;
    };
    if (id.empty() || id.size() > 155) {
        return fail("must be 1 to 155 characters");
    }
    std::size_t segments = 0;
    std::size_t start = 0;
    while (start <= id.size()) {
        std::size_t end = id.find('.', start);
        if (end == std::string_view::npos) {
            end = id.size();
        }
        const std::string_view segment = id.substr(start, end - start);
        if (segment.empty() || !lower_alpha(segment.front()) ||
            !std::all_of(segment.begin(), segment.end(), segment_char)) {
            return fail("every dot-separated segment must match [a-z][a-z0-9_]* (lowercase, "
                        "starting with a letter; no hyphen, no uppercase, no empty segment)");
        }
        if (std::find(kJavaKeywords.begin(), kJavaKeywords.end(), segment) != kJavaKeywords.end()) {
            return fail("segment `" + std::string(segment) +
                        "` is a Java keyword, which Android cannot use in a package name");
        }
        ++segments;
        start = end + 1;
    }
    if (segments < 2) {
        return fail("must be reverse-DNS with at least two segments, such as com.example.app");
    }
    return true;
}

std::string default_display_name(std::string_view app_name) {
    std::string name;
    bool word_start = true;
    for (const char c : app_name) {
        if (c == '-') {
            name += ' ';
            word_start = true;
            continue;
        }
        name += (word_start && lower_alpha(c)) ? static_cast<char>(c - 'a' + 'A') : c;
        word_start = false;
    }
    return name;
}

std::string default_app_id(std::string_view ns) {
    return "com.example." + std::string(ns);
}

std::size_t code_point_count(std::string_view text) noexcept {
    return static_cast<std::size_t>(std::count_if(text.begin(), text.end(), [](char c) {
        return (static_cast<unsigned char>(c) & 0xC0U) != 0x80U;
    }));
}

bool has_control_character(std::string_view text) noexcept {
    return std::any_of(text.begin(), text.end(), [](char c) {
        const auto u = static_cast<unsigned char>(c);
        return u < 0x20U || u == 0x7FU;
    });
}

bool parse_semver(std::string_view text, Version& out) {
    std::size_t pos = 0;
    Version version;
    const auto expect_dot = [&]() {
        if (pos >= text.size() || text[pos] != '.') {
            return false;
        }
        ++pos;
        return true;
    };
    if (!read_number(text, pos, version.major) || !expect_dot() ||
        !read_number(text, pos, version.minor) || !expect_dot() ||
        !read_number(text, pos, version.patch)) {
        return false;
    }
    // Pre-release and build metadata are accepted as written; only the numeric core is checked.
    if (pos < text.size()) {
        if (text[pos] != '-' && text[pos] != '+') {
            return false;
        }
        const std::string_view tail = text.substr(pos + 1);
        if (tail.empty() || !std::all_of(tail.begin(), tail.end(), [](char c) {
                return segment_char(c) || c == '.' || c == '-' || c == '+' ||
                       (c >= 'A' && c <= 'Z');
            })) {
            return false;
        }
    }
    version.text = std::string(text);
    out = std::move(version);
    return true;
}

const CategoryInfo* find_category(std::string_view name) noexcept {
    for (const CategoryInfo& info : kCategories) {
        if (info.name == name) {
            return &info;
        }
    }
    return nullptr;
}

std::string category_names() {
    std::string names;
    for (const CategoryInfo& info : kCategories) {
        names += names.empty() ? "" : ", ";
        names += info.name;
    }
    return names;
}

} // namespace tessera::identity
