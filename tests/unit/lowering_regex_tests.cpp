// SPDX-License-Identifier: MIT

// Issue #1884: `/pattern/.test(text)` lowers to the pure `regexTest(pattern, text)` call with the
// pattern as a string literal; a regex literal anywhere else has no IR form and is refused.

#include "lowering_hooks_test_util.hpp"

#include <string>
#include <string_view>

namespace {

using namespace lowering_hooks_test;

std::string component_with_predicate(std::string_view body) {
    std::string source = "function A({ rows }: { rows: string[] }) {\n"
                         "  const [items, setItems] = useState<string[]>([]);\n"
                         "  const act = () => {\n";
    source += body;
    source += "  };\n"
              "  return <View onClick={act} />;\n"
              "}";
    return source;
}

void test_regex_test_lowers_to_regex_test_call() {
    const auto fixture =
        parse(component_with_predicate("    setItems(rows.filter(r => /^[a-z]+$/.test(r)));\n"));
    const auto lowered = lower(*fixture);
    check(lowered.has_value(), "the handler lowers: " + describe_errors(*fixture, lowered));
    if (!lowered) {
        return;
    }
    const std::string text = describe(*lowered);
    check(text.find("\"callee\":\"regexTest\"") != std::string::npos,
          "the call lowers to regexTest: " + text);
    check(text.find("\"value\":\"^[a-z]+$\"") != std::string::npos,
          "the pattern is the first literal argument: " + text);
    check(text.find("\"id\":\"r\"") != std::string::npos,
          "the text argument is the predicate item");
}

void test_regex_outside_test_is_rejected() {
    const auto value = parse(component_with_predicate("    setItems(rows.filter(r => /a/));\n"));
    const auto lowered = lower(*value);
    check(!lowered.has_value(), "a bare regex literal is not a pure expression");
    check_eq(first_code(lowered), "TESSERA_IR_UNSUPPORTED", "the code");

    const auto method =
        parse(component_with_predicate("    setItems(rows.filter(r => r.test(r)));\n"));
    const auto method_lowered = lower(*method);
    check(!method_lowered.has_value(), "`.test` on a non-regex receiver is refused");
    check_eq(first_code(method_lowered), "TESSERA_IR_UNSUPPORTED", "the code");

    const auto arity =
        parse(component_with_predicate("    setItems(rows.filter(r => /a/.test()));\n"));
    const auto arity_lowered = lower(*arity);
    check(!arity_lowered.has_value(), "`.test` needs one argument");
    check_eq(first_code(arity_lowered), "TESSERA_IR_MALFORMED", "the arity code");
}

} // namespace

int main() {
    test_regex_test_lowers_to_regex_test_call();
    test_regex_outside_test_is_rejected();
    return finish("lowering regex tests");
}
