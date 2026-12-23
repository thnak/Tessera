// SPDX-License-Identifier: MIT
//
// The result path of a service call and the explicit-network rule of the generative-UI spike
// (ADR-122, issue #1566). A handler has no await (jsx-subset-v1-jsx.md section 12.2), so a call's
// result reaches TSX through `const r = await svc.method(args)` in a `useAsyncEffect`: the instance
// runs the lowered `Await` actions, the broker answers under the grant, the per-frame budget and
// the call log, and a state setter puts the value into the tree. Also pinned: a `fetch` nothing
// consumes is a diagnostic, and a `useState` initializer that reads a prop types without `<T>`.
// Deterministic: the service is an in-memory ledger and time is the instance's own clock.

#include "genui_service.hpp"
#include "genui_spike_support.hpp"
#include "tessera/compiler/services/manifest_types.hpp"

#include <expected>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace {

using namespace genui_test;
namespace eval = tessera::compiler::eval;
namespace services = tessera::compiler::services;

services::ServicesManifest manifest() {
    services::ManifestService ledger;
    ledger.id = "demo.ledger";
    ledger.name = "Ledger";
    ledger.cpp_type = "demo::Ledger";
    ledger.header = "demo/ledger.hpp";
    ledger.methods.push_back({"totalFor", {{"customer", "string"}}, "int", true});
    services::ServicesManifest out;
    out.services.push_back(std::move(ledger));
    return out;
}

class Ledger final : public gs::HostService {
public:
    [[nodiscard]] std::optional<eval::Value> read(std::string_view) const override {
        return std::nullopt;
    }
    [[nodiscard]] std::uint64_t version(std::string_view) const override {
        return 1;
    }
    std::expected<eval::Value, std::string> call(std::string_view method,
                                                 const std::vector<eval::Value>& args) override {
        if (method != "totalFor" || args.size() != 1 || args[0].as_string() == nullptr) {
            return std::unexpected("bad call");
        }
        const std::map<std::string, int> totals{{"Ada", 42}, {"Grace", 7}};
        const auto found = totals.find(*args[0].as_string());
        if (found == totals.end()) {
            return std::unexpected("no such customer");
        }
        return eval::Value::of_int(found->second);
    }
};

constexpr std::string_view kLookup =
    R"tsx(import { useService, useState, useAsyncEffect } from "tessera";
import { Button } from "tessera-ui/Button";
export function Lookup() {
  const ledger = useService<Ledger>();
  const [customer, setCustomer] = useState<string>("");
  const [total, setTotal] = useState<int>(0);
  const [status, setStatus] = useState<string>("idle");
  useAsyncEffect(async () => {
    try {
      const t = await ledger.totalFor(customer);
      setTotal(t);
      setStatus("done");
    } catch (e) {
      setStatus(e);
    }
  }, [customer]);
  return (
    <View>
      <Text>{`Total: ${total}`}</Text>
      <Text>{status}</Text>
      <Button label="Ask Ada" onPress={() => setCustomer("Ada")}><Text>Ada</Text></Button>
      <Button label="Ask Grace" onPress={() => setCustomer("Grace")}><Text>Grace</Text></Button>
      <Button label="Ask Zed" onPress={() => setCustomer("Zed")}><Text>Zed</Text></Button>
    </View>
  );
}
)tsx";

struct Rig {
    services::ServicesManifest granted = manifest();
    Ledger ledger;
    gs::Grant grant;
    std::unique_ptr<gs::ServiceBroker> broker;
    std::unique_ptr<gs::Instance> instance;

    explicit Rig(std::string_view source = kLookup, std::size_t max_calls = 8,
                 bool grant_method = true, std::string component = {}) {
        if (grant_method) {
            grant.methods["demo.ledger"].insert("totalFor");
        }
        grant.max_calls_per_frame = max_calls;
        broker = std::make_unique<gs::ServiceBroker>("conversation-1/message-9", grant);
        broker->register_service("demo.ledger", ledger);
        gs::CompileOptions options;
        options.grant = &granted;
        options.component = component;
        auto unit = gs::compile(source, gs::repository_package(), options);
        check(unit.has_value(),
              "the source compiles against the granted manifest: " +
                  (unit ? std::string() : unit.error().code + " " + unit.error().detail));
        if (!unit) {
            return;
        }
        gs::Instance::Options instance_options;
        instance_options.channel = broker.get();
        instance = std::make_unique<gs::Instance>(*unit, style(), instance_options);
        const auto built = instance->build();
        check(!built, "the first build succeeds: " + (built ? built->detail : std::string()));
        check(!instance->settle(), "the first frame settles");
    }
};

void test_an_awaited_call_returns_its_result_to_the_effect() {
    Rig rig;
    if (!rig.instance) {
        return;
    }
    gs::Instance& view = *rig.instance;
    // The mount run asked for customer "" and the service refused: the catch received its text.
    check(has_text(view, "no such customer") && has_text(view, "Total: 0"),
          "the mount run reports the service error through the catch");
    check(rig.broker->log().size() == 1 && rig.broker->log()[0].allowed &&
              !rig.broker->log()[0].error.empty(),
          "the failed call is in the log with the service's error");
    check(!view.click("Ask Ada").error, "a press changes the effect's dependency");
    check(has_text(view, "Total: 42") && has_text(view, "done"),
          "the effect re-ran, awaited the call and set state from its result");
    const auto& log = rig.broker->log();
    check(log.size() == 2 && log[1].allowed && log[1].service == "demo.ledger" &&
              log[1].method == "totalFor" && log[1].args.size() == 1 &&
              log[1].instance == "conversation-1/message-9" && log[1].result.has_value() &&
              log[1].result->as_int() != nullptr && *log[1].result->as_int() == 42,
          "the call is logged with the instance, the method, its argument and the result");
    check(view.pending_tasks() == 0 && view.effect_failures().empty(), "the run ended cleanly");
    check(!view.click("Ask Grace").error && has_text(view, "Total: 7"),
          "a second dependency change runs the effect again");
    check(!view.click("Ask Zed").error && has_text(view, "no such customer") &&
              has_text(view, "Total: 7"),
          "an error leaves the previous total and shows the error text");
    check(view.effect_runs() == 4, "each dependency change started exactly one run");
}

void test_a_method_that_is_not_granted_is_refused_at_run_time() {
    Rig rig(kLookup, 8, false);
    if (!rig.instance) {
        return;
    }
    check(has_text(*rig.instance, "method totalFor is not granted"),
          "the catch receives the broker's refusal");
    const auto& log = rig.broker->log();
    check(log.size() == 1 && !log[0].allowed && log[0].refusal == "method totalFor is not granted",
          "the refusal is logged");
}

void test_the_per_frame_budget_covers_awaited_calls() {
    constexpr std::string_view twice =
        R"tsx(import { useService, useState, useAsyncEffect } from "tessera";
export function Twice() {
  const ledger = useService<Ledger>();
  const [status, setStatus] = useState<string>("idle");
  useAsyncEffect(async () => {
    try {
      const a = await ledger.totalFor("Ada");
      const b = await ledger.totalFor("Grace");
      setStatus("both");
    } catch (e) {
      setStatus(e);
    }
  }, []);
  return <Text>{status}</Text>;
}
)tsx";
    Rig one(twice, 1);
    if (!one.instance) {
        return;
    }
    check(has_text(*one.instance, "the per-frame call budget is spent"),
          "the second call of a frame with a budget of one is refused");
    Rig two(twice, 2);
    if (two.instance) {
        check(has_text(*two.instance, "both"), "a budget of two lets both calls through");
    }
}

void test_an_error_nothing_catches_is_reported_to_the_host() {
    constexpr std::string_view bare =
        R"tsx(import { useService, useState, useAsyncEffect } from "tessera";
export function Bare() {
  const ledger = useService<Ledger>();
  const [total, setTotal] = useState<int>(5);
  useAsyncEffect(async () => {
    const t = await ledger.totalFor("Zed");
    setTotal(t);
  }, []);
  return <Text>{`Total: ${total}`}</Text>;
}
)tsx";
    Rig rig(bare);
    if (!rig.instance) {
        return;
    }
    check(has_text(*rig.instance, "Total: 5"), "the setter after the failed await never ran");
    check(rig.instance->effect_failures().size() == 1 &&
              rig.instance->effect_failures()[0] == "no such customer",
          "the failure is kept for the host, not thrown into the frame");
    check(rig.instance->pending_tasks() == 0, "the failed run is gone");
}

void test_sleep_is_a_step_boundary_and_a_new_dependency_cancels_the_run() {
    constexpr std::string_view slow = R"tsx(import { useState, useAsyncEffect } from "tessera";
import { Button } from "tessera-ui/Button";
export function Slow() {
  const [who, setWho] = useState<string>("nobody");
  const [status, setStatus] = useState<string>("idle");
  useAsyncEffect(async () => {
    setStatus("saving");
    await sleep(100);
    setStatus(`saved ${who}`);
  }, [who]);
  return (
    <View>
      <Text>{status}</Text>
      <Button label="Pick Ada" onPress={() => setWho("Ada")}><Text>Ada</Text></Button>
    </View>
  );
}
)tsx";
    Rig rig(slow);
    if (!rig.instance) {
        return;
    }
    gs::Instance& view = *rig.instance;
    check(has_text(view, "saving") && view.pending_tasks() == 1,
          "the run goes up to its first await and waits there");
    view.advance(60);
    check(!view.settle() && has_text(view, "saving"), "60 ms in, the delay has not elapsed");
    check(!view.click("Pick Ada").error && view.pending_tasks() == 1,
          "a changed dependency cancels the first run and starts a second");
    view.advance(99);
    check(!view.settle() && has_text(view, "saving"), "the second run waits its own 100 ms");
    view.advance(1);
    check(!view.settle() && has_text(view, "saved Ada") && view.pending_tasks() == 0,
          "the second run finishes and the cancelled one never wrote");
    // Unmount: a run in flight is cancelled and its setter never runs.
    Rig fresh(slow);
    if (fresh.instance) {
        check(fresh.instance->pending_tasks() == 1, "a fresh instance has its mount run waiting");
        fresh.instance->cancel_effects();
        fresh.instance->advance(500);
        check(!fresh.instance->settle() && fresh.instance->pending_tasks() == 0 &&
                  has_text(*fresh.instance, "saving") && !has_text(*fresh.instance, "saved nobody"),
              "after cancel_effects the waiting run never resumes");
    }
}

// ADR-075 / ADR-122: the app's `fetch` form is refused in generated code, which reaches no network.
void test_a_fetch_chain_is_refused_in_generated_code() {
    const Sandbox box = make("import { useState, useAsyncEffect } from \"tessera\";\n"
                             "export default function A() {\n"
                             "  const [s, setS] = useState<string>(\"\");\n"
                             "  useAsyncEffect(async () => {\n"
                             "    fetch(\"https://a.example\").then(r => r.text())\n"
                             "      .then(t => setS(t)).catch(() => setS(\"x\"));\n"
                             "  }, []);\n"
                             "  return <Text>{s}</Text>;\n"
                             "}\n");
    check(!box.ok() && box.error.code == "GENUI_ANALYZE" &&
              box.error.detail.find("TESSERA_JSX_FETCH_FORM") != std::string::npos,
          "a fetch chain is refused: " + box.error.detail);
}

void test_a_network_call_nothing_consumes_is_a_diagnostic() {
    const auto policy = [](const std::string& body, const std::string& what, bool expect) {
        const std::string source =
            "import { useEffect, useAsyncEffect, useState } from \"tessera\";\n" + body;
        const Sandbox box = make(source);
        const bool got = !box.ok() && box.error.code == "GENUI_NETWORK_UNCONSUMED";
        check(got == expect,
              what + ": got " + (box.ok() ? "ok" : box.error.code + " " + box.error.detail));
        if (expect && got) {
            check(box.error.detail.find("TESSERA_JSX_ASYNC_UNCONSUMED") != std::string::npos &&
                      box.error.detail.find("explicit") != std::string::npos,
                  what + ": the detail names the analyzer code and the rule");
        }
    };
    policy("export function A() { const r = fetch(\"x\"); return <View/>; }", "an unused local",
           true);
    policy("export function A() { return <Text>{fetch(\"x\")}</Text>; }", "a JSX child", true);
    policy("export function A() { useEffect(() => { fetch(\"x\"); }, []); return <View/>; }",
           "a bare call in an effect", true);
    policy(
        "export function A() { useEffect(() => { const r = fetch(\"x\"); }, []); return <View/>; }",
        "an unused local in an effect", true);
    policy("export function A() { const r = fetch(\"x\"); r.then((v) => v); return <View/>; }",
           "a local that a chain reads", false);
    policy("export function A() { useEffect(() => { fetch(\"x\").then((r) => r).catch((e) => e); "
           "}, []);"
           " return <View/>; }",
           "a then/catch chain in an effect", false);
    policy("export function A() { const [s, setS] = useState<string>(\"a\");"
           " useAsyncEffect(async () => { const r = await fetch(\"x\"); setS(\"b\"); }, []);"
           " return <Text>{s}</Text>; }",
           "an await in an async effect", false);
    policy("export function A() { const x = 1 + 2; return <View/>; }", "no network call at all",
           false);
}

void test_a_state_initializer_that_reads_a_prop_types_without_the_type_argument() {
    constexpr std::string_view typed = R"tsx(import { useState } from "tessera";
function Toggle({ initial }: { initial: boolean }) {
  const [on, setOn] = useState(initial);
  return <Text>{on ? "on" : "off"}</Text>;
}
export function A() { return <Toggle initial={true} />; }
)tsx";
    const Sandbox box = make(typed);
    check(box.ok(),
          "a prop-typed initializer without <T> compiles and builds: " + box.error.detail);
    if (box.ok()) {
        check(has_text(*box.instance, "on"),
              "and it starts at the caller's value (component-model-v1.md section 4)");
    }
    // The initializer must be a declared prop: a name that is neither a prop nor a literal still
    // needs the type argument.
    const Sandbox loose = make(R"tsx(import { useState } from "tessera";
export function A() { const [n, setN] = useState(missing); return <Text>{n}</Text>; }
)tsx");
    check(!loose.ok(), "an initializer that is not a prop and not a literal still needs <T>");
    // The spec text asks for `<T>` on a number literal; the lowering infers int or float from the
    // spelling instead and has always accepted it (`initial_literal_type`). Pinned as it is, and
    // listed in the design note as a spec-versus-code difference.
    const Sandbox number = make(R"tsx(import { useState } from "tessera";
export function A() { const [n, setN] = useState(0); return <Text>{`${n}`}</Text>; }
)tsx");
    check(number.ok(), "a number literal without <T> infers int today");
}

// ADR-124 in the sandbox: an `async` handler runs as a task, and its awaited call goes through
// the same broker (grant, budget, log). The `Button` hands it over as a callback prop.
void test_an_async_handler_runs_as_a_task() {
    constexpr std::string_view asking =
        R"tsx(import { useService, useState } from "tessera";
import { Button } from "tessera-ui/Button";
export function Ask() {
  const ledger = useService<Ledger>();
  const [who, setWho] = useState<string>("Ada");
  const [line, setLine] = useState<string>("unasked");
  const ask = async () => {
    try {
      const t = await ledger.totalFor(who);
      setLine(`${who}: ${t}`);
      setWho("Zed");
    } catch (e) {
      setLine(e.message);
    }
  };
  return (
    <View>
      <Text>{line}</Text>
      <Button label="Ask" onPress={ask}><Text>Ask</Text></Button>
    </View>
  );
}
)tsx";
    Rig rig(asking);
    if (!rig.instance) {
        return;
    }
    gs::Instance& view = *rig.instance;
    check(!view.click("Ask").error && has_text(view, "Ada: 42"),
          "the awaited result reaches state");
    check(!view.click("Ask").error && has_text(view, "no such customer"),
          "a second run catches the service's error");
    check(rig.broker->log().size() == 2 && view.pending_tasks() == 0 &&
              view.effect_failures().empty(),
          "both calls are in the broker's log and both runs ended");
}

// The run belongs to the instance whose handler started it: a child component's sleep resumes on
// the child's own state.
void test_a_child_handler_task_resumes_on_its_own_state() {
    constexpr std::string_view nested = R"tsx(import { useState } from "tessera";
import { Button } from "tessera-ui/Button";
function Blink() {
  const [line, setLine] = useState<string>("off");
  const blink = async () => {
    setLine("waiting");
    await sleep(100);
    setLine("on");
  };
  return (
    <View>
      <Text>{line}</Text>
      <Button label="Blink" onPress={blink}><Text>Blink</Text></Button>
    </View>
  );
}
export function Board() {
  return (
    <View>
      <Text>board</Text>
      <Blink />
    </View>
  );
}
)tsx";
    Rig rig(nested, 8, true, "Board");
    if (!rig.instance) {
        return;
    }
    gs::Instance& view = *rig.instance;
    check(!view.click("Blink").error && !view.settle() && has_text(view, "waiting") &&
              view.pending_tasks() == 1,
          "the child's handler waits at its sleep");
    view.advance(100);
    check(!view.settle() && has_text(view, "on") && view.pending_tasks() == 0,
          "the wake writes the child's state");
}

} // namespace

int main() {
    test_an_awaited_call_returns_its_result_to_the_effect();
    test_a_method_that_is_not_granted_is_refused_at_run_time();
    test_the_per_frame_budget_covers_awaited_calls();
    test_an_error_nothing_catches_is_reported_to_the_host();
    test_sleep_is_a_step_boundary_and_a_new_dependency_cancels_the_run();
    test_an_async_handler_runs_as_a_task();
    test_a_child_handler_task_resumes_on_its_own_state();
    test_a_fetch_chain_is_refused_in_generated_code();
    test_a_network_call_nothing_consumes_is_a_diagnostic();
    test_a_state_initializer_that_reads_a_prop_types_without_the_type_argument();
    return finish("genui_spike_effects_tests");
}
