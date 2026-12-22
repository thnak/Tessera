// SPDX-License-Identifier: MIT
//
// The timer sugar of the shim pass (ADR-104 section 6, issue #1526): `useTimeout`, `useInterval`
// and `useDebouncedValue` lower to the timer forms of an effect, so they add no IR kind. `useNow`
// (issue #1611) is a float cell plus the `now` start of an effect.

#include "shim_router_test_support.hpp"

#include <string>
#include <string_view>

namespace {

using namespace shim_test;

constexpr std::string_view kTessera = "import { useState } from \"tessera\";\n";

const ir::Action* find_action(const ir::Component& component, ir::ActionKind kind) {
    for (const ir::Handler& handler : component.handlers) {
        for (const ir::Action& action : handler.actions) {
            if (action.kind == kind) {
                return &action;
            }
        }
    }
    return nullptr;
}

void test_use_timeout_is_a_one_shot_effect() {
    Lowered lowered(app(kTessera,
                        "  const [open, setOpen] = useState<bool>(true);\n"
                        "  useTimeout(() => setOpen(false), 3000);\n",
                        "<View />"));
    check(lowered.nav != nullptr, "the component lowers");
    if (lowered.nav == nullptr) {
        return;
    }
    check(lowered.nav->effects.size() == 1, "one effect");
    check(lowered.nav->effects[0].deps.empty(), "a literal delay has no dependency");
    const ir::Action* start = find_action(*lowered.nav, ir::ActionKind::StartTimer);
    check(start != nullptr && start->method == "timeout", "a timeout start");
    check(lowered.nav->services.size() == 1 &&
              lowered.nav->services[0].registry_id == "tessera.timers",
          "the TimerHost requirement is declared");
}

void test_use_interval_restarts_when_the_delay_changes() {
    Lowered lowered(app(kTessera,
                        "  const [count, setCount] = useState<int>(0);\n"
                        "  const [period, setPeriod] = useState<int>(1000);\n"
                        "  const tick = () => setCount(count + 1);\n"
                        "  useInterval(tick, period);\n",
                        "<View onClick={() => setPeriod(500)} />"));
    check(lowered.nav != nullptr, "the component lowers");
    if (lowered.nav == nullptr) {
        return;
    }
    check(lowered.nav->effects.size() == 1 && lowered.nav->effects[0].deps.size() == 1 &&
              lowered.nav->effects[0].deps[0] == "state::period",
          "the effect depends on the delay");
    const ir::Action* start = find_action(*lowered.nav, ir::ActionKind::StartTimer);
    check(start != nullptr && start->method == "interval", "an interval start");
    check(start != nullptr && start->latest_callback, "that runs the latest callback");
}

// What the callback reads is no dependency: the timer runs the callback of the latest render
// (state-updates-v1 section 4). A plain timer keeps the exact list.
void test_callback_reads_are_not_dependencies() {
    constexpr std::string_view kState = "  const [n, setN] = useState<int>(0);\n"
                                        "  const [period, setPeriod] = useState<int>(1000);\n"
                                        "  const twice = n * 2;\n";
    constexpr std::string_view kRoot = "<View onClick={() => setPeriod(500)} />";
    for (const char* hook : {"useInterval", "useTimeout"}) {
        Lowered lowered(
            app(kTessera, std::string(kState) + "  " + hook + "(() => setN(n + twice), period);\n",
                kRoot));
        check(lowered.nav != nullptr, "an arrow that reads state lowers");
        if (lowered.nav == nullptr) {
            continue;
        }
        check(lowered.nav->effects.size() == 1 && lowered.nav->effects[0].deps.size() == 1 &&
                  lowered.nav->effects[0].deps[0] == "state::period",
              "only the delay re-arms the timer");
        const ir::Action* start = find_action(*lowered.nav, ir::ActionKind::StartTimer);
        check(start != nullptr && start->latest_callback, "the start is marked");
    }
    expect_code("a plain interval lists what its callback reads",
                app(kTessera,
                    std::string(kState) +
                        "  useEffect(() => { setInterval(() => setN(n + 1), 1000); }, []);\n",
                    kRoot),
                "TESSERA_REACT_EFFECT_DEPS");
}

void test_use_debounced_value_is_a_cell_and_a_restarting_timeout() {
    Lowered lowered(app(kTessera,
                        "  const [query, setQuery] = useState<string>(\"\");\n"
                        "  const settled = useDebouncedValue<string>(query, 300);\n",
                        "<View onClick={() => setQuery(\"x\")}><Text>{settled}</Text></View>"));
    check(lowered.nav != nullptr, "the component lowers");
    if (lowered.nav == nullptr) {
        return;
    }
    check(lowered.nav->effects.size() == 1 && lowered.nav->effects[0].deps.size() == 1 &&
              lowered.nav->effects[0].deps[0] == "state::query",
          "a change of the source restarts the timer");
    const ir::Action* start = find_action(*lowered.nav, ir::ActionKind::StartTimer);
    check(start != nullptr && start->method == "timeout" && !start->latest_callback,
          "a plain timeout start: a change of the source restarts it");
    check(find_action(*lowered.nav, ir::ActionKind::Set) != nullptr,
          "the timeout copies the value into the cell");
}

const ir::State* find_state(const ir::Component& component, const std::string& id) {
    for (const ir::State& state : component.state) {
        if (state.id == id) {
            return &state;
        }
    }
    return nullptr;
}

void test_use_now_is_a_float_cell_and_a_clock_start() {
    Lowered lowered(app(kTessera,
                        "  const [period, setPeriod] = useState<int>(1000);\n"
                        "  const now = useNow(period);\n",
                        "<View onClick={() => setPeriod(0)}><Text>{now}</Text></View>"));
    check(lowered.nav != nullptr, "the component lowers");
    if (lowered.nav == nullptr) {
        return;
    }
    check(lowered.nav->effects.size() == 1 && lowered.nav->effects[0].deps.size() == 1 &&
              lowered.nav->effects[0].deps[0] == "state::period",
          "a change of the period re-runs the clock");
    const ir::Action* start = find_action(*lowered.nav, ir::ActionKind::StartTimer);
    check(start != nullptr && start->method == "now" && start->callback.empty(),
          "a `now` start without a callback");
    const ir::State* cell = start != nullptr ? find_state(*lowered.nav, start->result) : nullptr;
    check(cell != nullptr && cell->type == "double", "it writes a double state cell");
    check(lowered.nav->services.size() == 1 &&
              lowered.nav->services[0].registry_id == "tessera.timers",
          "the TimerHost requirement is declared");
}

void test_use_now_period_expression_reads_are_dependencies() {
    Lowered lowered(app(kTessera,
                        "  const [on, setOn] = useState<bool>(false);\n"
                        "  const now = useNow(on ? 1000 : 0);\n",
                        "<View onClick={() => setOn(true)}><Text>{now}</Text></View>"));
    check(lowered.nav != nullptr && lowered.nav->effects.size() == 1 &&
              lowered.nav->effects[0].deps.size() == 1 &&
              lowered.nav->effects[0].deps[0] == "state::on",
          "the state the period reads starts and stops the clock");
}

void test_use_now_literal_period_and_clamp() {
    Lowered once(app(kTessera, "  const now = useNow(0);\n", "<Text>{now}</Text>"));
    check(once.nav != nullptr && once.nav->effects.size() == 1 && once.nav->effects[0].deps.empty(),
          "a literal period has no dependency");
    check(once.result && once.result->warnings.empty(), "a period of 0 reads once, unclamped");
    Lowered fast(app(kTessera, "  const now = useNow(10);\n", "<Text>{now}</Text>"));
    bool clamped = false;
    if (fast.result) {
        for (const lowering::LoweringWarning& warning : fast.result->warnings) {
            clamped = clamped || warning.diagnostic.code ==
                                     std::string_view("TESSERA_JSX_TIMER_INTERVAL_CLAMPED");
        }
    }
    check(clamped, "a literal period below 50 ms warns that it is clamped");
}

void test_keep_alive_option_is_forwarded_to_the_timer() {
    Lowered interval(app(kTessera,
                         "  const [period, setPeriod] = useState<int>(1000);\n"
                         "  const tick = () => setPeriod(period + 1);\n"
                         "  useInterval(tick, period, { keepAlive: true });\n",
                         "<View onClick={() => setPeriod(500)} />"));
    check(interval.nav != nullptr, "the keep-alive interval lowers");
    if (interval.nav != nullptr) {
        const ir::Action* start = find_action(*interval.nav, ir::ActionKind::StartTimer);
        check(start != nullptr && start->method == "interval" && start->keep_alive,
              "the interval carries the keep-alive option");
        check(interval.nav->effects.size() == 1 && interval.nav->effects[0].deps.size() == 1,
              "the option is not a dependency");
    }

    Lowered timeout(app(kTessera,
                        "  const [open, setOpen] = useState<bool>(true);\n"
                        "  useTimeout(() => setOpen(false), 3000, { keepAlive: true });\n",
                        "<View />"));
    check(timeout.nav != nullptr, "the keep-alive timeout lowers");
    if (timeout.nav != nullptr) {
        const ir::Action* start = find_action(*timeout.nav, ir::ActionKind::StartTimer);
        check(start != nullptr && start->method == "timeout" && start->keep_alive,
              "the timeout carries the keep-alive option");
    }

    Lowered debounce(app(kTessera,
                         "  const [query, setQuery] = useState<string>(\"\");\n"
                         "  const settled = useDebouncedValue<string>(query, 300, "
                         "{ keepAlive: true });\n",
                         "<View onClick={() => setQuery(\"x\")}><Text>{settled}</Text></View>"));
    check(debounce.nav != nullptr, "the keep-alive debounce lowers");
    if (debounce.nav != nullptr) {
        const ir::Action* start = find_action(*debounce.nav, ir::ActionKind::StartTimer);
        check(start != nullptr && start->keep_alive, "the debounce timeout carries the option");
    }

    Lowered now(app(kTessera,
                    "  const [period, setPeriod] = useState<int>(1000);\n"
                    "  const now = useNow(period, { keepAlive: true });\n",
                    "<View onClick={() => setPeriod(0)}><Text>{now}</Text></View>"));
    check(now.nav != nullptr, "the keep-alive clock lowers");
    if (now.nav != nullptr) {
        const ir::Action* start = find_action(*now.nav, ir::ActionKind::StartTimer);
        check(start != nullptr && start->method == "now" && start->keep_alive,
              "the clock carries the keep-alive option");
    }

    Lowered off(app(kTessera,
                    "  const [period, setPeriod] = useState<int>(1000);\n"
                    "  const tick = () => setPeriod(period + 1);\n"
                    "  useInterval(tick, period, { keepAlive: false });\n",
                    "<View onClick={() => setPeriod(500)} />"));
    check(off.nav != nullptr, "an explicit false lowers");
    if (off.nav != nullptr) {
        const ir::Action* start = find_action(*off.nav, ir::ActionKind::StartTimer);
        check(start != nullptr && !start->keep_alive, "false is the default");
    }
}

void test_rejected_forms() {
    const auto with = [](std::string_view call) {
        return app(kTessera, "  const [n, setN] = useState<int>(0);\n" + std::string(call),
                   "<View />");
    };
    expect_code("no delay", with("  useTimeout(() => setN(1));\n"), "TESSERA_SHIM_FORM");
    expect_code("a compound delay", with("  useInterval(() => setN(1), n + 1);\n"),
                "TESSERA_SHIM_FORM");
    expect_code("a bound timeout", with("  const t = useTimeout(() => setN(1), 10);\n"),
                "TESSERA_SHIM_FORM");
    expect_code("a debounce without a type", with("  const d = useDebouncedValue(n, 10);\n"),
                "TESSERA_SHIM_FORM");
    expect_code("a debounce of an expression",
                with("  const d = useDebouncedValue<int>(n + 1, 10);\n"), "TESSERA_SHIM_FORM");
    expect_code("useNow without a period", with("  const now = useNow();\n"), "TESSERA_SHIM_FORM");
    expect_code("useNow of an arrow", with("  const now = useNow(() => 1000);\n"),
                "TESSERA_SHIM_FORM");
    expect_code("an unbound useNow", with("  useNow(1000);\n"), "TESSERA_SHIM_FORM");
    expect_code("a non-boolean keepAlive",
                with("  useInterval(() => setN(1), 10, { keepAlive: n });\n"), "TESSERA_SHIM_FORM");
    expect_code("an unknown timer option",
                with("  useInterval(() => setN(1), 10, { alive: true });\n"), "TESSERA_SHIM_FORM");
    expect_code("a debounce keepAlive that is not a literal",
                with("  const d = useDebouncedValue<int>(n, 10, { keepAlive: 1 });\n"),
                "TESSERA_SHIM_FORM");
    expect_code("a useNow keepAlive that is not a boolean",
                with("  const now = useNow(1000, { keepAlive: n });\n"), "TESSERA_SHIM_FORM");
}

} // namespace

int main() {
    test_use_timeout_is_a_one_shot_effect();
    test_use_interval_restarts_when_the_delay_changes();
    test_callback_reads_are_not_dependencies();
    test_use_debounced_value_is_a_cell_and_a_restarting_timeout();
    test_use_now_is_a_float_cell_and_a_clock_start();
    test_use_now_period_expression_reads_are_dependencies();
    test_use_now_literal_period_and_clamp();
    test_keep_alive_option_is_forwarded_to_the_timer();
    test_rejected_forms();
    return finish("shim_timer_sugar");
}
