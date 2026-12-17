// SPDX-License-Identifier: MIT

// The numeric type table (#1887): the accepted ISO spellings, their widths and kinds, and the names
// that are deliberately rejected.

#include "tessera/compiler/ir/numeric_types.hpp"

#include <cstdio>
#include <string_view>

namespace ir = tessera::compiler::ir;

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

void test_accepted_names() {
    for (const std::string_view name :
         {"int", "float", "double", "int8_t", "int16_t", "int32_t", "int64_t", "uint8_t",
          "uint16_t", "uint32_t", "uint64_t"}) {
        check(ir::is_numeric_type(name), "an ISO numeric name is accepted");
    }
    check(ir::numeric_types().size() == 11, "eleven numeric types");
}

void test_rejected_names() {
    for (const std::string_view name :
         {"number", "uint", "unsigned", "unsigned int", "long", "long long", "short", "u32",
          "uint32", "int64", "bigint", "char", "bool", "wchar_t", "size_t", "std::int32_t", ""}) {
        check(!ir::is_numeric_type(name), "a non-ISO or out of scope name is rejected");
    }
}

void test_widths_and_kinds() {
    const auto i = ir::find_numeric_type("int");
    check(i && i->bits == 32 && i->kind == ir::NumericKind::Signed && i->cpp == "int",
          "int is a 32 bit signed C++ int");
    const auto f = ir::find_numeric_type("float");
    check(f && f->bits == 32 && f->kind == ir::NumericKind::Floating, "float is 32 bit ISO");
    const auto d = ir::find_numeric_type("double");
    check(d && d->bits == 64 && !ir::is_integral(*d), "double is 64 bit floating");
    const auto u = ir::find_numeric_type("uint64_t");
    check(u && u->bits == 64 && u->kind == ir::NumericKind::Unsigned &&
              u->cpp == "std::uint64_t" && ir::is_integral(*u),
          "uint64_t is a 64 bit unsigned integer");
}

void test_unique_names() {
    const auto all = ir::numeric_types();
    for (std::size_t a = 0; a < all.size(); ++a) {
        for (std::size_t b = a + 1; b < all.size(); ++b) {
            check(all[a].name != all[b].name, "names are unique");
        }
    }
}

} // namespace

int main() {
    test_accepted_names();
    test_rejected_names();
    test_widths_and_kinds();
    test_unique_names();
    if (failures == 0) {
        std::puts("ir numeric types tests: ok");
    }
    return failures == 0 ? 0 : 1;
}
