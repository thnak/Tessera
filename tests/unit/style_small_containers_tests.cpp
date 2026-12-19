// SPDX-License-Identifier: MIT

// `InlineList` (the class names of a captured node) and `StableVector` (the captured entries): the
// two small containers that took the per-node allocations out of a style capture. They pin the two
// promises the callers rely on: an `InlineList` is one contiguous range whether or not it spilled,
// and a `StableVector` element never moves once appended.

#include "tessera/foundation/value/inline_list.hpp"
#include "tessera/foundation/value/stable_vector.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string_view>
#include <vector>

namespace {

using tessera::ui::style::InlineList;
using tessera::ui::style::StableVector;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "style_small_containers: " << message << "\n";
        ++failures;
    }
}

std::vector<std::string_view> as_vector(const InlineList<std::string_view, 3>& list) {
    return {list.begin(), list.end()};
}

void test_inline_list() {
    InlineList<std::string_view, 3> list;
    check(list.empty() && list.size() == 0 && list.begin() == list.end(), "starts empty");
    list.push_back("a");
    list.push_back("b");
    list.push_back("c");
    check(list.size() == 3 && list.front() == "a" && list.back() == "c", "holds three inline");
    const std::string_view* inline_begin = list.begin();
    list.push_back("d");
    check(list.size() == 4 && list.back() == "d" && list[0] == "a" && list[3] == "d",
          "spills past the inline capacity with every element intact");
    check(list.begin() != inline_begin, "a spilled list is read from its heap range");
    check((as_vector(list) == std::vector<std::string_view>{"a", "b", "c", "d"}),
          "iteration is one contiguous range in order");
    list.clear();
    check(list.empty(), "clear empties a spilled list");
    list.push_back("x");
    check(list.size() == 1 && list.front() == "x", "a cleared list is reusable inline");
    list = {"p", "q"};
    check(list.size() == 2 && list[1] == "q", "assigns from a braced list");
    list = std::vector<std::string_view>{"1", "2", "3", "4", "5"};
    check(list.size() == 5 && list[4] == "5", "assigns from a vector, spilling");
    list.emplace_back("6");
    check(list.size() == 6 && list.back() == "6", "emplace_back appends");
    const InlineList<std::string_view, 3> copy = list;
    check(as_vector(copy) == as_vector(list), "a copy has the same elements");
}

void test_stable_vector() {
    StableVector<int, 4> values;
    check(values.size() == 0, "starts empty");
    std::vector<int*> addresses;
    for (int i = 0; i < 11; ++i) {
        int& slot = values.emplace_back();
        slot = i * 10;
        addresses.push_back(&slot);
    }
    check(values.size() == 11, "counts every append");
    bool same = true;
    for (int i = 0; i < 11; ++i) {
        same = same &&
               &values[static_cast<std::size_t>(i)] == addresses[static_cast<std::size_t>(i)] &&
               values[static_cast<std::size_t>(i)] == i * 10;
    }
    check(same, "an element keeps its address and value as more are appended across chunks");
    check(&values.back() == addresses.back(), "back is the last append");
}

} // namespace

int main() {
    test_inline_list();
    test_stable_vector();
    return failures == 0 ? 0 : 1;
}
