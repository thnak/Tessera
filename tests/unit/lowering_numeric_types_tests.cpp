// SPDX-License-Identifier: MIT

// The ISO numeric types in state hooks (#1887 slice 2): the written names lower to one IR type
// each, `useState(-1)` infers `int`, and `number`, `uint` and the multi-word spellings stay
// rejected.

#include "lowering_hooks_test_util.hpp"

namespace {

using namespace lowering_hooks_test;

void test_iso_names_lower() {
    const auto fixture = parse(component("  const [a, setA] = useState<int8_t>(1);\n"
                                         "  const [b, setB] = useState<uint32_t>(2);\n"
                                         "  const [c, setC] = useState<int64_t>(3);\n"
                                         "  const [d, setD] = useState<double>(0.5);\n"
                                         "  const [e, setE] = useState<uint8_t[]>(props.bytes);\n",
                                         "<View/>", "props: P"));
    const auto result = lower(*fixture);
    check(result.has_value(),
          "ISO numeric state types lower: " + describe_errors(*fixture, result));
    if (!result || result->state.size() != 5) {
        return;
    }
    check_eq(result->state[0].type, "int8_t", "int8_t is its own IR type");
    check_eq(result->state[1].type, "uint32_t", "uint32_t is its own IR type");
    check_eq(result->state[2].type, "int64_t", "int64_t is its own IR type");
    check_eq(result->state[3].type, "double", "double is its own IR type");
    check_eq(result->state[4].type, "list<uint8_t>", "an array of a numeric type wraps it");
}

void test_negative_literal_infers() {
    const auto fixture = parse(component("  const [n, setN] = useState(-1);\n"
                                         "  const [r, setR] = useState(-0.5);\n"));
    const auto result = lower(*fixture);
    check(result.has_value(), "a signed literal lowers: " + describe_errors(*fixture, result));
    if (!result || result->state.size() != 2) {
        return;
    }
    check_eq(result->state[0].type, "int", "useState(-1) infers int");
    check_eq(result->state[1].type, "double", "useState(-0.5) infers double");
}

} // namespace

int main() {
    test_iso_names_lower();
    test_negative_literal_infers();
    return finish("lowering numeric types tests");
}
