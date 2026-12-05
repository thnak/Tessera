// SPDX-License-Identifier: MIT

// ADR-090: the browser timing and animation entry points have dedicated diagnostics that name the
// replacement, and the generic codes stay for everything else.

#include "rules_test_util.hpp"

namespace {

using namespace rules_test;

// A component whose handler body holds `statement`. The parser reports the call forms; the
// parse is expected to fail with exactly `expected` once.
void expect_parse_code(const std::string& statement, const std::string& expected,
                       const std::string& what) {
    const std::string source = "function A() {\n  const f = () => { " + statement +
                               " };\n  return <View onPress={f}/>;\n}\n";
    const auto parsed = jsx::parse_module(source);
    check_eq(codes(parsed), expected + ";", what);
    const std::string message = first_diag(parsed).message;
    check(message.find("ADR-090") != std::string::npos, what + ": message cites ADR-090");
    const std::string hint = first_diag(parsed).suggestion;
    check(hint.find("transition") != std::string::npos, what + ": hint names a replacement");
}

void test_bare_frame_call() {
    expect_parse_code("requestAnimationFrame(tick);", "TESSERA_REACT_TIMING_API",
                      "bare requestAnimationFrame");
    expect_parse_code("cancelAnimationFrame(id);", "TESSERA_REACT_TIMING_API",
                      "bare cancelAnimationFrame");
    expect_parse_code("requestIdleCallback(work);", "TESSERA_REACT_TIMING_API",
                      "bare requestIdleCallback");
}

void test_window_qualified_frame_call() {
    expect_parse_code("window.requestAnimationFrame(tick);", "TESSERA_REACT_TIMING_API",
                      "window.requestAnimationFrame");
}

void test_element_animate() {
    expect_parse_code("el.animate(frames, 200);", "TESSERA_REACT_WEB_ANIMATIONS_API", "el.animate");
    expect_parse_code("el.getAnimations();", "TESSERA_REACT_WEB_ANIMATIONS_API",
                      "el.getAnimations");
}

void test_per_frame_hooks() {
    for (const char* hook : {"useAnimationFrame", "useFrame", "useTick"}) {
        const auto fixture = analyze(component(std::string("  const t = ") + hook + "(tick);\n"));
        check(fixture->analyzed.diagnostics.size() == 1, std::string(hook) + ": one diagnostic");
        const auto diagnostic = fixture->analyzed.diagnostics.empty()
                                    ? jsx::Diagnostic{}
                                    : fixture->analyzed.diagnostics[0];
        check_eq(std::string(diagnostic.code), "TESSERA_REACT_TIMING_API",
                 std::string(hook) + ": dedicated code");
        check(diagnostic.message.find(hook) != std::string::npos, "names the hook");
    }
}

void test_other_forms_keep_their_codes() {
    const auto unknown = analyze(component("  const t = useNothing();\n"));
    check_eq(describe_all(*unknown).substr(0, 26), "TESSERA_REACT_UNKNOWN_HOOK",
             "an unknown hook keeps TESSERA_REACT_UNKNOWN_HOOK");
    const auto memo = analyze(component("  const m = useMemo(1);\n"));
    check_eq(describe_all(*memo).substr(0, 29), "TESSERA_REACT_UNSUPPORTED_API",
             "useMemo keeps TESSERA_REACT_UNSUPPORTED_API");
    // setTimeout is not flagged here: it is not always an animation driver, and a call the
    // handler rules cannot lower is reported by them as before.
    const auto timer = jsx::parse_module("function A() {\n  const f = () => { setTimeout(g, 100); "
                                         "};\n  return <View onPress={f}/>;\n}\n");
    check_eq(codes(timer), "", "setTimeout draws no timing diagnostic");
    const auto animated = jsx::parse_module(
        "function A() {\n  const f = () => { v.set(1); };\n  return <View onPress={f}/>;\n}\n");
    check_eq(codes(animated), "", "an unrelated method call is not flagged");
}

} // namespace

int main() {
    test_bare_frame_call();
    test_window_qualified_frame_call();
    test_element_animate();
    test_per_frame_hooks();
    test_other_forms_keep_their_codes();
    return finish("rules timing api tests");
}
