// SPDX-License-Identifier: MIT
//
// `environment` hook lowering (docs/specs/jsx-subset-v1.md section 7.1, issue #692): a TSX
// `useBreakpoint()`/`useTheme()` call becomes an IR `environment[]` entry with the provider, the
// type and whether it is writable, and the component carries it.

#include "lowering_hooks_test_util.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string>
#include <string_view>

namespace {

namespace ir = tessera::compiler::ir;
namespace lowering = tessera::compiler::lowering;

using lowering_hooks_test::Fixture;
using lowering_hooks_test::lower;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

std::string describe(const lowering::HookLoweringResult& result) {
    if (result) {
        return {};
    }
    std::string out;
    for (const auto& diagnostic : result.error()) {
        out += std::string(diagnostic.code) + ": " + diagnostic.message + "; ";
    }
    return out;
}

void test_breakpoint_lowers() {
    const Fixture fixture("function A() {\n"
                          "  const bp = useBreakpoint();\n"
                          "  return <View/>;\n"
                          "}\n");
    const auto result = lower(fixture);
    check(result.has_value(), "useBreakpoint lowers: " + describe(result));
    if (!result) {
        return;
    }
    check(result->environment.size() == 1, "one environment entry");
    if (result->environment.size() != 1) {
        return;
    }
    const ir::Environment& env = result->environment.front();
    check(env.id == "env::bp", "the id is env::<name>");
    check(env.name == "bp", "the name is the local binding");
    check(env.provider == "breakpoint", "the provider comes from the manifest");
    check(env.type == "string", "the type comes from the manifest");
    check(!env.writable, "useBreakpoint is read-only");
}

void test_reduced_motion_lowers() {
    const Fixture fixture("function A() {\n"
                          "  const reduced = useReducedMotion();\n"
                          "  return <View/>;\n"
                          "}\n");
    const auto result = lower(fixture);
    check(result.has_value(), "useReducedMotion lowers: " + describe(result));
    if (!result || result->environment.size() != 1) {
        check(false, "one environment entry for useReducedMotion");
        return;
    }
    const ir::Environment& env = result->environment.front();
    check(env.id == "env::reduced", "the id is env::<name>");
    check(env.provider == "reduced_motion", "the provider comes from the manifest");
    check(env.type == "bool", "the type comes from the manifest (#1316)");
    check(!env.writable, "useReducedMotion is read-only");
}

void test_theme_state_is_writable() {
    const Fixture fixture("function A() {\n"
                          "  const [theme, setTheme] = useThemeState();\n"
                          "  return <View/>;\n"
                          "}\n");
    const auto result = lower(fixture);
    check(result.has_value(), "useThemeState lowers: " + describe(result));
    if (!result) {
        return;
    }
    check(result->environment.size() == 1, "one environment entry");
    if (result->environment.size() != 1) {
        return;
    }
    check(result->environment.front().writable, "useThemeState is writable");
    check(result->environment.front().provider == "theme", "the provider is theme");
}

// #1236: `setTheme(v)` is a `set` on `env::<name>` when the hook is writable. Any pure string
// expression is a valid value -- a literal and a ternary alike -- and the call is accepted inside
// an `if` branch, where it used to be dropped silently.
void test_theme_setter_call_lowers_to_env_set() {
    struct Case {
        const char* body;
        const char* label;
    };
    const Case cases[] = {
        {"setTheme(\"instrument-dark\")", "a literal argument"},
        {"setTheme(dark ? \"instrument-light\" : \"instrument-dark\")", "a ternary argument"},
    };
    for (const Case& item : cases) {
        const Fixture fixture(std::string("function A() {\n"
                                          "  const [theme, setTheme] = useThemeState();\n"
                                          "  const dark = theme === \"instrument-dark\";\n"
                                          "  const flip = () => ") +
                              item.body + ";\n  return <View onClick={flip}/>;\n}\n");
        const auto result = lower(fixture);
        check(result.has_value(),
              std::string("a theme setter call lowers (") + item.label + "): " + describe(result));
        if (!result || result->handlers.empty()) {
            check(false, "the setter call produced a handler");
            continue;
        }
        const ir::Handler& handler = result->handlers.front();
        check(handler.actions.size() == 1, "one action from the one setter call");
        if (handler.actions.size() != 1) {
            continue;
        }
        const ir::Action& action = handler.actions.front();
        check(action.kind == ir::ActionKind::Set, "the action is a set");
        check(action.target == "env::theme", "the target is the writable environment value");
        const bool value_is_conditional =
            action.value && action.value->kind == (std::string(item.label) == "a ternary argument"
                                                       ? ir::ExprKind::Conditional
                                                       : ir::ExprKind::Literal);
        check(value_is_conditional, "the argument is the written expression");
    }
    const Fixture branch("function A() {\n"
                         "  const [theme, setTheme] = useThemeState();\n"
                         "  const [on, setOn] = useState<bool>(false);\n"
                         "  const flip = () => {\n"
                         "    if (on) {\n"
                         "      setOn(false);\n"
                         "      setTheme(\"instrument-light\");\n"
                         "    }\n"
                         "  };\n"
                         "  return <View onClick={flip}/>;\n}\n");
    const auto lowered = lower(branch);
    check(lowered.has_value(),
          "a theme setter call in an if branch lowers instead of being dropped: " +
              describe(lowered));
}

void test_a_bare_statement_is_a_form_error() {
    // An environment value nobody reads is dead code, and the IR has no id for it.
    const Fixture fixture("function A() {\n"
                          "  useBreakpoint();\n"
                          "  return <View/>;\n"
                          "}\n");
    check(!fixture.analyzed.diagnostics.empty(), "a bare environment call is diagnosed");
    if (!fixture.analyzed.diagnostics.empty()) {
        check(fixture.analyzed.diagnostics.front().code == "TESSERA_REACT_HOOK_FORM",
              "the diagnostic is a form error");
    }
}

} // namespace

int main() {
    test_breakpoint_lowers();
    test_reduced_motion_lowers();
    test_theme_state_is_writable();
    test_theme_setter_call_lowers_to_env_set();
    test_a_bare_statement_is_a_form_error();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    return 0;
}
