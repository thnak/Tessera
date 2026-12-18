// SPDX-License-Identifier: MIT

// Timers in an effect body (ADR-104, docs/specs/jsx-subset-v1-jsx.md section 9.4): which
// `setTimeout` / `setInterval` / `clearTimeout` / `clearInterval` forms keep an effect an inline
// handler (no `// Note: bind::<id>` region), and which push it back to needing one.

#include "rules_test_util.hpp"

namespace {

using namespace rules_test;

const std::string kHooks = "  const [count, setCount] = useState<int>(0);\n"
                           "  const [name, setName] = useState(\"a\");\n"
                           "  const tick = () => setCount(count + 1);\n"
                           "  // Note: bind::native_tick\n"
                           "  const native = () => { setCount(0); };\n";

// True when the one effect of `body` analyses cleanly and needs no native region.
bool inline_effect(const std::string& body, const std::string& deps = "[]") {
    const auto fixture =
        analyze(component(kHooks + "  useEffect(() => { " + body + " }, " + deps + ");\n"));
    check_eq(describe_all(*fixture), "", "no diagnostic for: " + body);
    const auto& effects = fixture->analyzed.components[0].effects;
    return effects.size() == 1 && effects[0].inline_body;
}

bool needs_native_region(const std::string& body, const std::string& deps = "[]") {
    const auto fixture =
        analyze(component(kHooks + "  useEffect(() => { " + body + " }, " + deps + ");\n"));
    const auto& effects = fixture->analyzed.components[0].effects;
    return effects.size() == 1 && !effects[0].inline_body;
}

void test_timer_forms_are_inline() {
    check(inline_effect("setTimeout(() => setName(\"x\"), 500);"), "a one-shot with an arrow");
    check(inline_effect("setInterval(() => { setName(\"x\"); setCount(1); }, 1000);"),
          "an interval with a block arrow");
    check(inline_effect("setInterval(tick, 1000);"), "the name of an inline handler");
    check(inline_effect("setTimeout(() => setName(\"x\"), count * 10);", "[count]"),
          "a delay that reads state is a dependency of the effect");
    check(inline_effect("const t = setTimeout(() => setName(\"x\"), 500); clearTimeout(t);"),
          "a handle stored and cleared in the body");
    check(inline_effect("const t = setInterval(tick, 1000); return () => clearInterval(t);"),
          "the idiomatic cleanup of a stored handle");
    check(inline_effect("setTimeout(() => setName(\"x\"), 500); setCount(0);"),
          "a timer beside a setter call");
    check(inline_effect("setInterval(tick, 1000, { keepAlive: true });"),
          "an interval with the keepAlive option");
    check(inline_effect("setTimeout(() => setName(\"x\"), 500, { keepAlive: false });"),
          "a one-shot with an explicit false option");
}

void test_other_forms_need_a_region() {
    check(needs_native_region("setTimeout(() => { log(count); }, 500);", "[count]"),
          "a callback that is not setter calls");
    check(needs_native_region("setTimeout(native, 500);"), "a native handler as the callback");
    check(needs_native_region("setTimeout(() => setName(\"x\"));"), "no delay");
    check(needs_native_region("setTimeout(() => setName(\"x\"), 5, 6);"), "an extra argument");
    check(needs_native_region("clearTimeout(t);"), "a clear of a handle nobody stored");
    check(needs_native_region("const t = setTimeout(tick, 5); clearTimeout(u);"),
          "a clear of another name");
    check(needs_native_region("setTimeout(() => setInterval(tick, 5), 500);"),
          "a timer started inside a timer callback");
    check(needs_native_region("setTimeout((e) => setName(\"x\"), 500);"),
          "a callback that takes a parameter");
    check(needs_native_region("window.setTimeout(tick, 500);"), "a member call");
}

void test_invalid_option_is_named() {
    const auto fixture = analyze(component(
        kHooks + "  useEffect(() => { setInterval(tick, 1000, { keepAlive: 1 }); }, []);\n"));
    bool named = false;
    for (const auto& diagnostic : fixture->analyzed.diagnostics) {
        named = named || (diagnostic.code == "TESSERA_IR_UNSUPPORTED" &&
                          diagnostic.message.find("keepAlive") != std::string::npos);
    }
    check(named, "a malformed timer option is TESSERA_IR_UNSUPPORTED, not a bind:: request");
}

// A handler named like the global shadows it, so the call is a handler call, which an inline
// effect does not accept: the effect needs its native region.
void test_shadowing() {
    const auto fixture = analyze(component("  const [count, setCount] = useState<int>(0);\n"
                                           "  const tick = () => setCount(count + 1);\n"
                                           "  const setTimeout = () => setCount(0);\n"
                                           "  useEffect(() => { setTimeout(tick, 5); }, []);\n"));
    check(!fixture->analyzed.components[0].effects[0].inline_body,
          "a local `setTimeout` is not the global timer");
}

} // namespace

int main() {
    test_timer_forms_are_inline();
    test_other_forms_need_a_region();
    test_invalid_option_is_named();
    test_shadowing();
    return finish("rules timer tests");
}
