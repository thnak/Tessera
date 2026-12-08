// SPDX-License-Identifier: MIT

// The fix-it for a bare `number` (ADR-111 item 5, `TESSERA_JSX_TYPE_NUMBER`). The front end has no
// type inference, so the hint reads the *name* the type is written for: `count: number` is almost
// always a whole number and `price: number` almost always a measure. The wording says "likely", so
// a port author treats it as a codemod suggestion and decides, and a name with no signal gets the
// neutral hint it had before. Kept in its own file so the word lists are data a reader can edit.

#include "parser_internal.hpp"

#include <array>
#include <cctype>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx {
namespace {

constexpr std::array<std::string_view, 29> kWholeWords = {
    "count",  "index",   "idx",      "id",  "page",     "pages", "size", "length",
    "total",  "num",     "number",   "age", "year",     "rows",  "cols", "limit",
    "offset", "port",    "step",     "qty", "quantity", "level", "rank", "position",
    "pos",    "retries", "attempts", "tab", "line"};

constexpr std::array<std::string_view, 21> kMeasureWords = {
    "price", "amount",   "ratio",     "rate",  "percent", "progress",    "opacity",
    "scale", "width",    "height",    "score", "weight",  "temperature", "lat",
    "lng",   "latitude", "longitude", "x",     "y",       "zoom",        "duration"};

// `pageSize` -> {"page", "size"}, `row_count` -> {"row", "count"}, `ID` -> {"id"}.
std::vector<std::string> split_words(std::string_view name) {
    std::vector<std::string> words;
    std::string current;
    for (std::size_t i = 0; i < name.size(); ++i) {
        const unsigned char ch = static_cast<unsigned char>(name[i]);
        const bool boundary = ch == '_' || ch == '-' ||
                              (std::isupper(ch) != 0 && i > 0 &&
                               std::islower(static_cast<unsigned char>(name[i - 1])) != 0);
        if (boundary && !current.empty()) {
            words.push_back(std::move(current));
            current.clear();
        }
        if (ch != '_' && ch != '-') {
            current.push_back(static_cast<char>(std::tolower(ch)));
        }
    }
    if (!current.empty()) {
        words.push_back(std::move(current));
    }
    return words;
}

template<std::size_t N>
bool has_word(const std::vector<std::string>& words, const std::array<std::string_view, N>& list) {
    for (const std::string& word : words) {
        for (const std::string_view entry : list) {
            // A plural (`ids`, `counts`) names the same kind of value as its singular.
            if (word == entry || (word.size() == entry.size() + 1 && word.back() == 's' &&
                                  std::string_view(word).starts_with(entry))) {
                return true;
            }
        }
    }
    return false;
}

} // namespace

std::string number_type_hint(std::string_view name) {
    constexpr std::string_view kNeutral =
        "write `int` for a whole number (a count, index or id) or `float` for a measure";
    if (name.empty()) {
        return std::string(kNeutral);
    }
    const std::vector<std::string> words = split_words(name);
    // A measure word wins: `itemWidth` is a measure although a trailing `size` alone is whole.
    if (has_word(words, kMeasureWords)) {
        return "`" + std::string(name) + "` is likely a measure: write `float`";
    }
    if (has_word(words, kWholeWords)) {
        return "`" + std::string(name) + "` is likely a whole number: write `int`";
    }
    return std::string(kNeutral) + " (`" + std::string(name) + "` gives no hint)";
}

} // namespace tessera::compiler::jsx
