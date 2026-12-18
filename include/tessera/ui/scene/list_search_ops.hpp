// SPDX-License-Identifier: MIT

#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <vector>

// Search and aggregate list operations (issue #1884), split from list_ops.hpp to keep that header
// within the source-size limit. Generated code reaches these through `list_ops.hpp`.
namespace tessera::ui {

// `list.findIndex(item => <bool>)` / `(item, index) => <bool>`: the zero-based index of the first
// element the predicate claims, or -1. The predicate is a callable taking one element (or the
// element and its `int32_t` position), so the generated lambda and the evaluator agree on the
// element order and the result type.
template<typename T, typename Predicate>
[[nodiscard]] std::int32_t find_index_list(const std::vector<T>& list, Predicate predicate) {
    for (std::size_t index = 0; index < list.size(); ++index) {
        if (predicate(list[index])) {
            return static_cast<std::int32_t>(index);
        }
    }
    return -1;
}

template<typename T, typename Predicate>
[[nodiscard]] std::int32_t find_index_list_indexed(const std::vector<T>& list,
                                                   Predicate predicate) {
    for (std::size_t index = 0; index < list.size(); ++index) {
        if (predicate(list[index], static_cast<std::int32_t>(index))) {
            return static_cast<std::int32_t>(index);
        }
    }
    return -1;
}

// `Math.max(...list)` / `max(...list)` and the `minOf` form: the largest or smallest numeric
// element. An empty list yields the element type's zero value. NaN follows `min`/`max`: the
// non-NaN operand wins, and two NaNs stay NaN.
template<typename T> [[nodiscard]] T max_of_list(const std::vector<T>& list) {
    static_assert(std::is_arithmetic_v<T>, "`maxOf` needs a numeric list");
    if (list.empty()) {
        return T{};
    }
    T best = list.front();
    for (std::size_t i = 1; i < list.size(); ++i) {
        const T& item = list[i];
        if constexpr (std::is_floating_point_v<T>) {
            if (std::isnan(best)) {
                best = item;
                continue;
            }
            if (std::isnan(item)) {
                continue;
            }
        }
        if (item > best) {
            best = item;
        }
    }
    return best;
}

template<typename T> [[nodiscard]] T min_of_list(const std::vector<T>& list) {
    static_assert(std::is_arithmetic_v<T>, "`minOf` needs a numeric list");
    if (list.empty()) {
        return T{};
    }
    T best = list.front();
    for (std::size_t i = 1; i < list.size(); ++i) {
        const T& item = list[i];
        if constexpr (std::is_floating_point_v<T>) {
            if (std::isnan(best)) {
                best = item;
                continue;
            }
            if (std::isnan(item)) {
                continue;
            }
        }
        if (item < best) {
            best = item;
        }
    }
    return best;
}

} // namespace tessera::ui
