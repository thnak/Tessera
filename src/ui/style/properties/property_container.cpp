// SPDX-License-Identifier: MIT

#include "property_container.hpp"
#include "tessera/detail/text_util.hpp"

#include <cctype>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::style {

using tessera::detail::lower;
using tessera::detail::trim;
namespace {

bool is_ident_start(char c) {
    return std::isalpha(static_cast<unsigned char>(c)) != 0 || c == '_' || c == '-' ||
           static_cast<unsigned char>(c) >= 0x80;
}

bool is_ident_char(char c) {
    return is_ident_start(c) || std::isdigit(static_cast<unsigned char>(c)) != 0;
}

// A `<custom-ident>` for a container name. The words CSS reserves for the container condition
// grammar (`and`, `not`, `or`) and the CSS-wide keywords cannot name a container.
bool is_container_ident(std::string_view word) {
    if (word.empty() || !is_ident_start(word.front())) {
        return false;
    }
    // A leading `-` must be followed by an identifier start (`-` and `--` alone are not idents).
    if (word.front() == '-' && (word.size() < 2 || !(is_ident_start(word[1]) || word[1] == '-'))) {
        return false;
    }
    for (const char c : word) {
        if (!is_ident_char(c)) {
            return false;
        }
    }
    const std::string folded = lower(word);
    return folded != "and" && folded != "not" && folded != "or" && folded != "none" &&
           folded != "initial" && folded != "inherit" && folded != "unset" && folded != "revert" &&
           folded != "default";
}

std::vector<std::string_view> words_of(std::string_view text) {
    std::vector<std::string_view> words;
    std::size_t pos = 0;
    while (pos < text.size()) {
        while (pos < text.size() && std::isspace(static_cast<unsigned char>(text[pos])) != 0) {
            ++pos;
        }
        const std::size_t start = pos;
        while (pos < text.size() && std::isspace(static_cast<unsigned char>(text[pos])) == 0) {
            ++pos;
        }
        if (pos > start) {
            words.push_back(text.substr(start, pos - start));
        }
    }
    return words;
}

} // namespace

PropertyExpansionResult expand_container_shorthand(const Declaration& declaration) {
    PropertyExpansionResult result;
    const auto reject = [&](std::string message) {
        result.declarations.clear();
        result.diagnostics.push_back(StyleDiagnostic{StyleDiagnosticKind::UnsupportedValue,
                                                     declaration.offset, "container",
                                                     std::move(message)});
        return result;
    };

    const std::string_view value = declaration.value;
    const std::size_t slash = value.find('/');
    if (slash != std::string_view::npos && value.find('/', slash + 1) != std::string_view::npos) {
        return reject("container takes <name> [/ <type>]: more than one slash");
    }
    const std::vector<std::string_view> names = words_of(value.substr(0, slash));
    if (names.empty()) {
        return reject("container needs a name (a custom identifier or none)");
    }
    std::string name_value;
    if (names.size() == 1 && lower(names.front()) == "none") {
        name_value = "none";
    } else {
        for (const std::string_view word : names) {
            if (!is_container_ident(word)) {
                return reject("container name `" + std::string(word) +
                              "` is not a valid custom identifier");
            }
            name_value += name_value.empty() ? std::string(word) : " " + std::string(word);
        }
    }

    std::string type_value = "normal";
    if (slash != std::string_view::npos) {
        const std::vector<std::string_view> types = words_of(value.substr(slash + 1));
        if (types.size() != 1) {
            return reject(
                "container type after the slash must be one of normal, size, inline-size");
        }
        type_value = lower(types.front());
        if (type_value != "normal" && type_value != "size" && type_value != "inline-size") {
            return reject("container type `" + std::string(types.front()) +
                          "` is not one of normal, size, inline-size");
        }
    }

    result.declarations.push_back(Declaration{"container-name", std::move(name_value),
                                              declaration.important, declaration.offset});
    result.declarations.push_back(Declaration{"container-type", std::move(type_value),
                                              declaration.important, declaration.offset});
    return result;
}

} // namespace tessera::ui::style
