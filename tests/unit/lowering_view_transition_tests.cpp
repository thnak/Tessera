// SPDX-License-Identifier: MIT

// `startViewTransition(update, options)` in a handler lowers to one `viewTransition` action holding
// the update, and declares the implicit `ViewTransitionHost` requirement (ADR-151).

#include "lowering_hooks_test_util.hpp"

namespace {

using namespace lowering_hooks_test;

const std::string kHooks = "  const [count, setCount] = useState<int>(0);\n"
                           "  const [mode, setMode] = useState<int>(0);\n";

std::string handler_source(const std::string& call) {
    return component(kHooks + "  const swap = () => { " + call + " };\n");
}

const ir::Action* first_action(const lowering::LoweredHooks& hooks) {
    for (const ir::Handler& handler : hooks.handlers) {
        if (!handler.actions.empty()) {
            return &handler.actions.front();
        }
    }
    return nullptr;
}

void test_options_and_update_lower() {
    const auto fixture = parse(
        handler_source("startViewTransition(() => { setCount(count + 1); setMode(1); }, "
                       "{ effect: \"circle-reveal\", origin: \"pointer\", duration: \"slow\", "
                       "easing: \"ease-out\", reducedMotion: \"crossfade\" });"));
    const auto lowered = lower(*fixture);
    check(lowered.has_value(), "the transition lowers");
    if (!lowered) {
        return;
    }
    const ir::Action* action = first_action(*lowered);
    check(action != nullptr && action->kind == ir::ActionKind::ViewTransition,
          "one viewTransition action");
    if (action == nullptr) {
        return;
    }
    check_eq(action->method, "circle-reveal", "the effect");
    check_eq(action->target, "pointer", "the origin");
    check(action->duration_ms && *action->duration_ms == 320.0, "the slow token is 320 ms");
    check_eq(action->easing, "ease-out", "the easing");
    check_eq(action->callee, "crossfade", "the reduced-motion choice");
    check(action->then_actions.size() == 2 && action->then_actions[0].kind == ir::ActionKind::Set &&
              action->then_actions[1].kind == ir::ActionKind::Set,
          "the update holds the two setters");
    check(lowered->services.size() == 1 && lowered->services[0].id == "svc::view_transition_host" &&
              lowered->services[0].type == "tessera::appfw::ViewTransitionHost" &&
              lowered->services[0].header == "tessera/appfw/view_transition_host.hpp" &&
              lowered->services[0].registry_id == "tessera.view_transitions",
          "the ViewTransitionHost requirement is declared");
}

void test_defaults_write_nothing() {
    const auto lowered = lower(*parse(handler_source("startViewTransition(() => setCount(1));")));
    check(lowered.has_value(), "a bare transition lowers");
    if (!lowered) {
        return;
    }
    const ir::Action* action = first_action(*lowered);
    check(action != nullptr && action->kind == ir::ActionKind::ViewTransition &&
              action->method.empty() && action->target.empty() && !action->duration_ms &&
              action->easing.empty() && action->callee.empty(),
          "unset options stay empty so the host applies the spec defaults");
}

void test_numeric_duration() {
    const auto lowered = lower(
        *parse(handler_source("startViewTransition(() => { setCount(2); }, { duration: 450 });")));
    const ir::Action* action = lowered ? first_action(*lowered) : nullptr;
    check(action != nullptr && action->duration_ms && *action->duration_ms == 450.0,
          "a number is milliseconds");
}

void test_bad_forms_are_diagnosed() {
    const char* const bad[] = {
        "startViewTransition(() => { setCount(1); }, { effect: \"spin\" });",
        "startViewTransition(() => { setCount(1); }, { duration: -5 });",
        "startViewTransition(() => { setCount(1); }, { colour: \"red\" });",
        "startViewTransition(() => { setCount(1); }, { effect: mode });",
        "startViewTransition(setCount, {});",
    };
    for (const char* source : bad) {
        const auto fixture = parse_raw(handler_source(source));
        const auto lowered =
            fixture->analyzed.has_errors() ? decltype(lower(*fixture)){} : lower(*fixture);
        check(fixture->analyzed.has_errors() || !lowered.has_value(),
              std::string("is rejected: ") + source);
    }
}

void test_no_transition_no_host() {
    const auto lowered = lower(*parse(handler_source("setCount(count + 1);")));
    check(lowered.has_value() && lowered->services.empty(), "no call, no requirement");
}

} // namespace

int main() {
    test_options_and_update_lower();
    test_defaults_write_nothing();
    test_numeric_duration();
    test_bad_forms_are_diagnosed();
    test_no_transition_no_host();
    return finish("lowering view transition tests");
}
