// SPDX-License-Identifier: MIT

// Timers in an inline effect lower to `startTimer` / `clearTimer` actions (ADR-104, issue #1526):
// one `timer::<n>` per call site, the callback an inline handler, and the `TimerHost` requirement
// the generated component resolves at mount.

#include "lowering_hooks_test_util.hpp"

namespace {

using namespace lowering_hooks_test;

const std::string kHooks = "  const [count, setCount] = useState<int>(0);\n"
                           "  const tick = () => setCount(count + 1);\n";

std::string effect_source(const std::string& body, const std::string& deps) {
    return component(kHooks + "  useEffect(() => { " + body + " }, " + deps + ");\n");
}

std::string actions_text(const ir::Handler& handler) {
    std::string out;
    for (const ir::Action& action : handler.actions) {
        out += (out.empty() ? "" : " ") +
               std::string(action.kind == ir::ActionKind::StartTimer   ? "start"
                           : action.kind == ir::ActionKind::ClearTimer ? "clear"
                                                                       : "other") +
               "(" + action.target + "," + action.method + "," + action.callback + "," +
               (action.value ? expr_text(action.value.get()) : std::string("-")) + ")";
    }
    return out;
}

const ir::Handler* handler_of(const lowering::LoweredHooks& hooks, const std::string& id) {
    for (const ir::Handler& handler : hooks.handlers) {
        if (handler.id == id) {
            return &handler;
        }
    }
    return nullptr;
}

void test_arrow_callback() {
    const auto fixture =
        parse(effect_source("setInterval(() => setCount(count + 1), 1000);", "[count]"));
    const auto lowered = lower(*fixture);
    check(lowered.has_value(), "the effect lowers");
    if (!lowered) {
        return;
    }
    check(lowered->effects.size() == 1, "one effect");
    check_eq(lowered->effects[0].id, "effect::inline1", "an inline effect");
    // The callback is lowered while the effect's body is, so it takes the next handler number
    // after the declared `tick`, and the effect's own handler follows.
    const ir::Handler* callback = handler_of(*lowered, "handler::2");
    check(callback != nullptr && callback->actions.size() == 1 &&
              callback->actions[0].kind == ir::ActionKind::Set,
          "the callback is an inline handler that sets the state");
    const ir::Handler* body = handler_of(*lowered, lowered->effects[0].handler);
    check(body != nullptr, "the effect body is a handler");
    if (body != nullptr) {
        check_eq(actions_text(*body),
                 "start(timer::1,interval,handler::2,{\"kind\":\"literal\",\"value\":1000})",
                 "one interval start");
    }
    check(lowered->services.size() == 1 && lowered->services[0].id == "svc::timer_host" &&
              lowered->services[0].type == "tessera::appfw::TimerHost" &&
              lowered->services[0].header == "tessera/appfw/timer_host.hpp" &&
              lowered->services[0].registry_id == "tessera.timers",
          "the TimerHost requirement is declared");
}

void test_named_callback_and_handle() {
    const auto fixture = parse(effect_source(
        "const t = setTimeout(tick, 250); setInterval(tick, 1000); return () => clearTimeout(t);",
        "[]"));
    const auto lowered = lower(*fixture);
    check(lowered.has_value(), "the effect lowers");
    if (!lowered) {
        return;
    }
    const ir::Handler* body = handler_of(*lowered, lowered->effects[0].handler);
    check(body != nullptr, "the effect body is a handler");
    if (body != nullptr) {
        check_eq(actions_text(*body),
                 "start(timer::1,timeout,handler::1,{\"kind\":\"literal\",\"value\":250}) "
                 "start(timer::2,interval,handler::1,{\"kind\":\"literal\",\"value\":1000})",
                 "the declared handler is the callback and each call site has its own id");
    }
    const ir::Handler* cleanup = handler_of(*lowered, lowered->effects[0].cleanup);
    check(cleanup != nullptr, "the cleanup is a handler");
    if (cleanup != nullptr) {
        check_eq(actions_text(*cleanup), "clear(timer::1,,,-)",
                 "the cleanup clears the call site the handle names");
    }
    check(lowered->services.size() == 1, "the host is required once, not per timer");
}

void test_delay_expression() {
    const auto fixture = parse(effect_source("setTimeout(tick, count * 10);", "[count]"));
    const auto lowered = lower(*fixture);
    check(lowered.has_value(), "the effect lowers");
    if (!lowered) {
        return;
    }
    const ir::Handler* body = handler_of(*lowered, lowered->effects[0].handler);
    check(body != nullptr && body->actions.size() == 1 && body->actions[0].value != nullptr,
          "the delay is a pure expression");
    check_eq(lowered->effects[0].deps.empty() ? std::string() : lowered->effects[0].deps[0],
             "state::count", "and its reads are the effect's dependencies");
}

void test_keep_alive_option_sets_the_flag() {
    const auto fixture = parse(effect_source(
        "const t = setTimeout(tick, 250, { keepAlive: true }); "
        "setInterval(tick, 1000, { keepAlive: false }); return () => clearTimeout(t);",
        "[]"));
    const auto lowered = lower(*fixture);
    check(lowered.has_value(), "the effect lowers");
    if (!lowered) {
        return;
    }
    const ir::Handler* body = handler_of(*lowered, lowered->effects[0].handler);
    check(body != nullptr && body->actions.size() == 2, "two timer starts");
    if (body != nullptr && body->actions.size() == 2) {
        check(body->actions[0].kind == ir::ActionKind::StartTimer && body->actions[0].keep_alive,
              "the timeout carries keepAlive");
        check(body->actions[1].kind == ir::ActionKind::StartTimer && !body->actions[1].keep_alive,
              "false lowers as the default");
    }
}

void test_invalid_option_is_diagnosed() {
    const auto fixture =
        parse_raw(effect_source("setInterval(tick, 1000, { keepAlive: 1 });", "[]"));
    bool found = false;
    for (const jsx::Diagnostic& diagnostic : fixture->analyzed.diagnostics) {
        found = found || (diagnostic.code == "TESSERA_IR_UNSUPPORTED" &&
                          diagnostic.message.find("keepAlive") != std::string::npos);
    }
    check(found, "a malformed option is named by TESSERA_IR_UNSUPPORTED");
}

void test_no_timer_no_host() {
    const auto fixture = parse(effect_source("setCount(1);", "[]"));
    const auto lowered = lower(*fixture);
    check(lowered.has_value() && lowered->services.empty(),
          "an effect without a timer requires no host");
}

void test_interval_below_clamp_warns() {
    const auto fixture = parse(effect_source("setInterval(tick, 10);", "[]"));
    const auto lowered = lower(*fixture);
    check(lowered.has_value(), "a short interval still lowers");
    if (!lowered) {
        return;
    }
    check(lowered->warnings.size() == 1, "one warning");
    if (!lowered->warnings.empty()) {
        check_eq(std::string(lowered->warnings[0].code), "TESSERA_JSX_TIMER_INTERVAL_CLAMPED",
                 "the code");
    }
    const auto fine = lower(*parse(effect_source("setInterval(tick, 1000);", "[]")));
    check(fine.has_value() && fine->warnings.empty(), "a delay at or above the clamp is silent");
    const auto timeout = lower(*parse(effect_source("setTimeout(tick, 10);", "[]")));
    check(timeout.has_value() && timeout->warnings.empty(), "a timeout is not clamped");
}

} // namespace

int main() {
    test_interval_below_clamp_warns();
    test_arrow_callback();
    test_named_callback_and_handle();
    test_delay_expression();
    test_keep_alive_option_sets_the_flag();
    test_invalid_option_is_diagnosed();
    test_no_timer_no_host();
    return finish("lowering timer tests");
}
