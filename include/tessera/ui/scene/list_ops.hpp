// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/color_ops.hpp"
// `qr_path` is the pure call `qrPath`, which generated code reaches through this header.
#include "tessera/ui/qr/qr_code.hpp"
#include "tessera/ui/scene/list_search_ops.hpp"
#include "tessera/ui/scene/regex_ops.hpp"
#include "tessera/ui/scene/string_map.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

// The list operations of the pure-expression allowlist (ADR-066 item 3,
// docs/specs/ir-v1-expr.md section 4.2). Generated code calls these instead of writing the loops
// inline, so the generated C++ and the IR evaluator share one definition of each rule: a bound is
// clamped rather than an error, and a predicate sees one element at a time.
namespace tessera::ui {

// `list.filter(item => <bool>)`: the elements the predicate keeps, in order. The predicate is a
// callable taking one element, so the generated lambda and a hand-written one are the same thing.
template<typename T, typename Predicate>
[[nodiscard]] std::vector<T> filter_list(const std::vector<T>& list, Predicate predicate) {
    std::vector<T> kept;
    kept.reserve(list.size());
    for (const T& item : list) {
        if (predicate(item)) {
            kept.push_back(item);
        }
    }
    return kept;
}

// `list.slice(start[, end])`: the elements in `[start, end)`, with both bounds clamped to the list
// as in JavaScript, so a negative or oversized bound is not an error. `end` defaults to the size.
[[nodiscard]] inline std::vector<std::int32_t> slice_bounds(std::int64_t start, std::int64_t end,
                                                            std::int64_t size) {
    const std::int64_t from = std::clamp<std::int64_t>(start, 0, size);
    const std::int64_t to = std::clamp<std::int64_t>(end, from, size);
    return {static_cast<std::int32_t>(from), static_cast<std::int32_t>(to)};
}

template<typename T>
[[nodiscard]] std::vector<T> slice_list(const std::vector<T>& list, std::int64_t start) {
    const std::vector<std::int32_t> bounds = slice_bounds(
        start, static_cast<std::int64_t>(list.size()), static_cast<std::int64_t>(list.size()));
    return std::vector<T>(list.begin() + bounds[0], list.begin() + bounds[1]);
}

template<typename T>
[[nodiscard]] std::vector<T> slice_list(const std::vector<T>& list, std::int64_t start,
                                        std::int64_t end) {
    const std::vector<std::int32_t> bounds =
        slice_bounds(start, end, static_cast<std::int64_t>(list.size()));
    return std::vector<T>(list.begin() + bounds[0], list.begin() + bounds[1]);
}

// `list[i]` (issue #1610, ADR-134): the element at `index`, or the element type's zero value (`0`,
// `""`, `false`, a default record) when the index is outside the list, so the read is total. The
// zero is one static per element type, so neither the hit nor the miss allocates. A list of
// `bool` returns by value (`std::vector<bool>` has no element references).
template<typename T>
[[nodiscard]] std::conditional_t<std::is_same_v<T, bool>, bool, const T&>
list_at(const std::vector<T>& list, std::int64_t index) {
    if constexpr (std::is_same_v<T, bool>) {
        return index >= 0 && static_cast<std::uint64_t>(index) < list.size() &&
               list[static_cast<std::size_t>(index)];
    } else {
        static const T zero{};
        if (index < 0 || static_cast<std::uint64_t>(index) >= list.size()) {
            return zero;
        }
        return list[static_cast<std::size_t>(index)];
    }
}

// `list[i] ?? fallback` (ADR-134): the element, or `fallback` converted to the element type when
// the index is outside the list. Returns a copy: the fallback is a value the caller wrote.
template<typename T, typename F>
[[nodiscard]] T list_at_or(const std::vector<T>& list, std::int64_t index, const F& fallback) {
    if (index < 0 || static_cast<std::uint64_t>(index) >= list.size()) {
        return static_cast<T>(fallback);
    }
    return list[static_cast<std::size_t>(index)];
}

// `list[i]?.member ?? fallback` (ADR-134): `read` picks the member from the element; outside the
// list the fallback is the result.
template<typename T, typename Read, typename F>
[[nodiscard]] auto list_member_or(const std::vector<T>& list, std::int64_t index, Read read,
                                  const F& fallback)
    -> std::remove_cvref_t<decltype(read(std::declval<const T&>()))> {
    using Member = std::remove_cvref_t<decltype(read(std::declval<const T&>()))>;
    if (index < 0 || static_cast<std::uint64_t>(index) >= list.size()) {
        return static_cast<Member>(fallback);
    }
    return read(list[static_cast<std::size_t>(index)]);
}

// `list.map(item => <value>)` in a value position (issue #1533): the element expression evaluated
// once per element, in order. The result's element type is the lambda's return type, deduced by
// CTAD; a `const char*` literal return becomes `std::string` elements through the deduction, as
// the evaluator's string elements are `std::string` values.
template<typename T, typename F> [[nodiscard]] auto map_list(const std::vector<T>& list, F&& f) {
    using U = std::decay_t<decltype(f(std::declval<const T&>()))>;
    std::vector<U> out;
    out.reserve(list.size());
    for (const T& item : list) {
        out.push_back(f(item));
    }
    return out;
}

// `list.map((item, index) => <value>)` (issue #1533): the index form. The index is the element's
// position as an `int32_t`, the evaluator's index value.
template<typename T, typename F>
[[nodiscard]] auto map_list_indexed(const std::vector<T>& list, F&& f) {
    using U = std::decay_t<decltype(f(std::declval<const T&>(), std::declval<std::int32_t>()))>;
    std::vector<U> out;
    out.reserve(list.size());
    for (std::size_t index = 0; index < list.size(); ++index) {
        out.push_back(f(list[index], static_cast<std::int32_t>(index)));
    }
    return out;
}

// `list.reduce((acc, item) => <value>, init)` (issue #1533): a left fold. The accumulator starts
// at `init` (the initial argument is required, so an empty list yields it) and each element
// replaces it with the fold's value. The accumulator type is deduced from the initial value; the
// fold must return it (an `int` fold over a `double` initial converts as a C++ assignment would).
template<typename T, typename A, typename F>
[[nodiscard]] A reduce_list(const std::vector<T>& list, A acc, F&& fold) {
    for (const T& item : list) {
        acc = fold(acc, item);
    }
    return acc;
}

// `compare(a, b)` (issue #1625): -1, 0 or 1 with the total order `list.sort` uses. Numbers compare
// by value with NaN last, strings byte-wise (locale-independent), bools false < true. A pair that
// is not two scalars of one kind does not compile, like any other ill-typed call.
template<typename A, typename B> [[nodiscard]] int compare_values(A a, B b) {
    if constexpr (std::is_convertible_v<A, std::string> && std::is_convertible_v<B, std::string>) {
        const std::string left = a;
        const std::string right = b;
        const int order = left.compare(right);
        return order < 0 ? -1 : (order > 0 ? 1 : 0);
    } else if constexpr (std::is_same_v<A, bool> && std::is_same_v<B, bool>) {
        if (a == b) {
            return 0;
        }
        return a ? 1 : -1;
    } else {
        using Common = std::common_type_t<A, B>;
        const Common left = static_cast<Common>(a);
        const Common right = static_cast<Common>(b);
        if constexpr (std::is_floating_point_v<Common>) {
            if (std::isnan(left) || std::isnan(right)) {
                if (std::isnan(left) && std::isnan(right)) {
                    return 0;
                }
                return std::isnan(left) ? 1 : -1;
            }
        }
        if (left < right) {
            return -1;
        }
        return right < left ? 1 : 0;
    }
}

// `list.sort()` (issue #1625): a new list in the element type's default order, stably sorted. The
// source is not mutated, unlike JS `Array.prototype.sort`. `compare_values` keeps NaN a total order
// (`operator<` alone is not one, and `std::stable_sort` with a non-order is undefined behavior).
template<typename T> [[nodiscard]] std::vector<T> sorted_list(const std::vector<T>& list) {
    std::vector<T> out = list;
    std::stable_sort(out.begin(), out.end(),
                     [](const T& a, const T& b) { return compare_values(a, b) < 0; });
    return out;
}

// `list.sort((a, b) => <bool>)` (issue #1625): a new list stably sorted by the strict-less
// predicate, the same contract as `std::sort`'s comparator.
template<typename T, typename Less>
[[nodiscard]] std::vector<T> sort_list(const std::vector<T>& list, Less less) {
    std::vector<T> out = list;
    std::stable_sort(out.begin(), out.end(), less);
    return out;
}

// `list.sortBy(item => <key>)` (issue #1625): a new list stably sorted by a key expression. The
// key is evaluated once per element (decorate-sort-undecorate), not once per comparison, and keys
// compare with `compare_values` (byte-wise for `std::string`, so locale-independent, NaN last).
template<typename T, typename Key>
[[nodiscard]] std::vector<T> sort_by(const std::vector<T>& list, Key key) {
    std::vector<std::pair<Key, T>> decorated;
    decorated.reserve(list.size());
    for (const T& item : list) {
        decorated.emplace_back(key(item), item);
    }
    std::stable_sort(decorated.begin(), decorated.end(),
                     [](const std::pair<Key, T>& a, const std::pair<Key, T>& b) {
                         return compare_values(a.first, b.first) < 0;
                     });
    std::vector<T> out;
    out.reserve(decorated.size());
    for (auto& entry : decorated) {
        out.push_back(std::move(entry.second));
    }
    return out;
}

// `[...a, x, ...b]` (ADR-111 item 3). A spread part is a vector; an element part is wrapped by
// `list_items`, so the two are told apart by type. The result's element type is the first vector
// part's, and an element converts to it as a C++ assignment would (`int` to `double`, a literal to
// `std::string`).
template<typename T> struct ListItems {
    std::vector<T> values;
};

template<typename... Args> [[nodiscard]] auto list_items(Args&&... items) {
    return ListItems<std::common_type_t<std::decay_t<Args>...>>{
        {std::common_type_t<std::decay_t<Args>...>(std::forward<Args>(items))...}};
}

namespace list_detail {
template<typename... Parts> struct FirstElement;
template<typename T, typename... Rest> struct FirstElement<std::vector<T>, Rest...> {
    using type = T;
};
template<typename T, typename... Rest>
struct FirstElement<ListItems<T>, Rest...> : FirstElement<Rest...> {};

template<typename T, typename U> void append_part(std::vector<T>& out, const std::vector<U>& list) {
    for (const U& item : list) {
        out.push_back(static_cast<T>(item));
    }
}

template<typename T, typename U> void append_part(std::vector<T>& out, const ListItems<U>& items) {
    for (const U& item : items.values) {
        out.push_back(static_cast<T>(item));
    }
}
} // namespace list_detail

template<typename... Parts> [[nodiscard]] auto concat_list(const Parts&... parts) {
    using T = typename list_detail::FirstElement<Parts...>::type;
    std::vector<T> out;
    (list_detail::append_part(out, parts), ...);
    return out;
}

// `new Set(list)` (ADR-111 item 4): the first of each equal element, in order. Equality is `==`,
// the rule `includes` uses, so the IR evaluator and generated code agree.
template<typename T> [[nodiscard]] std::vector<T> unique_list(const std::vector<T>& list) {
    std::vector<T> kept;
    for (const T& item : list) {
        if (std::find(kept.begin(), kept.end(), item) == kept.end()) {
            kept.push_back(item);
        }
    }
    return kept;
}

// The total string methods of ADR-066 item 3. Each is ASCII-only and locale-independent, so the
// generated code and the IR evaluator produce the same bytes for the same input.
[[nodiscard]] inline std::string string_trim(const std::string& text) {
    const auto space = [](char c) {
        return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
    };
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && space(text[begin])) {
        ++begin;
    }
    while (end > begin && space(text[end - 1])) {
        --end;
    }
    return text.substr(begin, end - begin);
}

[[nodiscard]] inline std::string string_toUpperCase(const std::string& text) {
    std::string out = text;
    for (char& c : out) {
        const auto byte = static_cast<unsigned char>(c);
        if (byte >= 'a' && byte <= 'z') {
            c = static_cast<char>(byte - 'a' + 'A');
        }
    }
    return out;
}

[[nodiscard]] inline std::string string_toLowerCase(const std::string& text) {
    std::string out = text;
    for (char& c : out) {
        const auto byte = static_cast<unsigned char>(c);
        if (byte >= 'A' && byte <= 'Z') {
            c = static_cast<char>(byte - 'A' + 'a');
        }
    }
    return out;
}

[[nodiscard]] inline bool string_startsWith(const std::string& text, const std::string& prefix) {
    return text.starts_with(prefix);
}

[[nodiscard]] inline bool string_endsWith(const std::string& text, const std::string& suffix) {
    return text.ends_with(suffix);
}

// `text.includes(part)`: byte-wise substring test; the empty string is in every string, as in
// JavaScript. Case folding is the author's call (`toLowerCase` on both sides).
[[nodiscard]] inline bool string_includes(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

// `list.includes(element)` (ADR-111): membership by `==`. The IR evaluator compares numbers by
// value too, so the two agree. A `const char*` element converts to the list's element type.
template<typename T, typename U>
[[nodiscard]] bool string_includes(const std::vector<T>& list, const U& element) {
    for (const T& item : list) {
        if (item == element) {
            return true;
        }
    }
    return false;
}

// `length(text)`: the number of Unicode code points, saturating at the `int` maximum. A UTF-8
// continuation byte (`10xxxxxx`) never starts a code point, so the count is one per
// non-continuation byte. The IR evaluator counts the same way, so the two agree byte for byte.
[[nodiscard]] inline std::int32_t length_of(std::string_view text) {
    std::int64_t count = 0;
    for (const char c : text) {
        count += (static_cast<unsigned char>(c) & 0xC0U) != 0x80U ? 1 : 0;
    }
    return static_cast<std::int32_t>(
        std::min<std::int64_t>(count, std::numeric_limits<std::int32_t>::max()));
}

// `length(list)`: the element count, saturating at the `int` maximum like the string form.
template<typename T> [[nodiscard]] std::int32_t length_of(const std::vector<T>& list) {
    return static_cast<std::int32_t>(std::min<std::int64_t>(
        static_cast<std::int64_t>(list.size()), std::numeric_limits<std::int32_t>::max()));
}

// The exact-match overloads that keep a `std::string` and a `const char*` literal from being
// ambiguous between the two forms above. Both measure the same way a view does.
[[nodiscard]] inline std::int32_t length_of(const std::string& text) {
    return length_of(std::string_view(text));
}

[[nodiscard]] inline std::int32_t length_of(const char* text) {
    return length_of(std::string_view(text));
}

// `text.slice(start[, end])`: the bytes in `[start, end)`, clamped by `slice_bounds` exactly as
// the list form clamps. The unit is the byte of the UTF-8 text, not a code point and not
// JavaScript's UTF-16 code unit, so a bound inside a multi-byte character returns the raw bytes;
// a negative bound clamps to zero rather than counting from the end. The IR evaluator's `slice`
// implements the same byte rule, so generated code and the designer agree.
[[nodiscard]] inline std::string string_slice(std::string_view text, std::int64_t start) {
    const std::vector<std::int32_t> bounds = slice_bounds(
        start, static_cast<std::int64_t>(text.size()), static_cast<std::int64_t>(text.size()));
    return std::string(text.substr(static_cast<std::size_t>(bounds[0]),
                                   static_cast<std::size_t>(bounds[1] - bounds[0])));
}

[[nodiscard]] inline std::string string_slice(std::string_view text, std::int64_t start,
                                              std::int64_t end) {
    const std::vector<std::int32_t> bounds =
        slice_bounds(start, end, static_cast<std::int64_t>(text.size()));
    return std::string(text.substr(static_cast<std::size_t>(bounds[0]),
                                   static_cast<std::size_t>(bounds[1] - bounds[0])));
}

// `n.toFixed(d)`: `d` decimals, ties away from zero, no thousands separator. `d` is clamped to
// 0..20, and a non-finite value prints as `NaN`/`Infinity`/`-Infinity`, which is what the IR
// evaluator's `formatNumber` does.
[[nodiscard]] inline std::string string_toFixed(double value, std::int32_t decimals) {
    const std::int32_t digits = std::clamp<std::int32_t>(decimals, 0, 20);
    if (std::isnan(value)) {
        return "NaN";
    }
    if (std::isinf(value)) {
        return value < 0 ? "-Infinity" : "Infinity";
    }
    char buffer[512];
    const auto result =
        std::to_chars(buffer, buffer + sizeof(buffer), value, std::chars_format::fixed, digits);
    if (result.ec != std::errc{}) {
        return {};
    }
    return std::string(buffer, result.ptr);
}

// Issue #803: the strict whole-string number parse behind `parseIntOr`/`parseFloatOr`. The text is
// trimmed, then must be *entirely* a number: an optional sign and decimal digits, with a single
// decimal point for the float form, or the fallback wins. No leading scan (JavaScript
// `parseInt` would read `12` out of `12abc`), no exponent, no hex: those are unparseable
// text, not numbers in another notation. Out of range saturates rather than falling back,
// because the string *is* a number and the fallback is for the not-a-number case. Inline and
// shared with the IR evaluator, like every helper here, so the generated C++ and the evaluator
// agree byte for byte.
//
// The character scan happens before `from_chars` because `from_chars` for a float accepts an
// exponent (`1e3`) and for an integer rejects a leading `+` (`+13`), neither of which is this
// rule. The scan decides *what is a number*; `from_chars` only converts the already-validated
// digits.
template<typename T> [[nodiscard]] inline T parse_number_or(std::string_view text, T fallback) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    const auto space = [](char c) {
        return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
    };
    while (begin < end && space(text[begin])) {
        ++begin;
    }
    while (end > begin && space(text[end - 1])) {
        --end;
    }
    const std::string_view body = text.substr(begin, end - begin);
    if (body.empty()) {
        return fallback;
    }
    std::size_t at = 0;
    bool negative = false;
    if (body[at] == '+' || body[at] == '-') {
        // One optional sign, consumed here: `from_chars` accepts `-` for integers but not `+`, and
        // `chars_format::fixed` accepts neither, so both forms parse from the digits alone and the
        // sign is applied to the value.
        negative = body[at] == '-';
        ++at;
    }
    std::size_t digits = 0;
    bool point = false;
    for (; at < body.size(); ++at) {
        const char c = body[at];
        if (c >= '0' && c <= '9') {
            ++digits;
            continue;
        }
        if (c == '.' && !point) {
            point = true;
            continue;
        }
        return fallback; // anything else: unparseable text, not a number in another notation
    }
    if (digits == 0) {
        return fallback; // a sign alone, or a bare point, is not a number
    }
    // `from_chars` over the validated digits. The float overload takes the format and the integer
    // one does not, so `if constexpr` dispatches; `fixed`, not `general`, because `general` would
    // accept the exponent this rule rejects. The integral path parses wide and clamps, because
    // out of range **saturates** (the string *is* a number) and a direct `T` parse reports
    // out-of-range as an error instead.
    const char* const digits_first = body.data() + (negative || body[0] == '+' ? 1 : 0);
    const char* const digits_last = body.data() + body.size();
    if constexpr (std::is_integral_v<T>) {
        std::int64_t wide = 0;
        const auto [ptr, ec] = std::from_chars(digits_first, digits_last, wide, 10);
        if (ec == std::errc::result_out_of_range) {
            // The digits are a number, so the value saturates in the sign's direction.
            return negative ? std::numeric_limits<T>::min() : std::numeric_limits<T>::max();
        }
        if (ec != std::errc{} || ptr != digits_last) {
            return fallback;
        }
        const std::int64_t signed_value = negative ? -wide : wide;
        return static_cast<T>(std::clamp(signed_value,
                                         static_cast<std::int64_t>(std::numeric_limits<T>::min()),
                                         static_cast<std::int64_t>(std::numeric_limits<T>::max())));
    } else {
        // `fixed`, not `general`: `general` would accept the exponent this rule rejects.
        T parsed{};
        const auto [ptr, ec] =
            std::from_chars(digits_first, digits_last, parsed, std::chars_format::fixed);
        if (ec != std::errc{} || ptr != digits_last) {
            return fallback;
        }
        return negative ? static_cast<T>(-parsed) : parsed;
    }
}

} // namespace tessera::ui
