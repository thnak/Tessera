// SPDX-License-Identifier: MIT
//
// `async` handlers and promise chains in the preview session (ADR-124, jsx-subset-v1-jsx.md
// section 12.3): a click starts a handler task, awaited calls go to a synchronous fake service,
// `await sleep` waits for the session clock, and a second click replaces or is ignored by the
// manifest's `idempotent` flag.

#include "scene_evaluate.hpp"
#include "scene_project.hpp"
#include "scene_session.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace cli = tessera::compiler::codegen::cli;
namespace ir = tessera::compiler::ir;
namespace ui = tessera::ui;
namespace eval = tessera::compiler::eval;

int failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "scene_async_handlers: " << message << "\n";
        ++failures;
    }
}

constexpr const char* kManifest = R"json({
  "version": 1,
  "services": [
    {
      "id": "demo.api",
      "name": "Api",
      "cpp": { "type": "demo::Api", "header": "demo/api.hpp" },
      "methods": [
        { "name": "load", "params": [{ "name": "key", "type": "string" }], "returns": "string",
          "async": true, "idempotent": true },
        { "name": "save", "params": [{ "name": "key", "type": "string" }], "returns": "string",
          "async": true }
      ]
    }
  ]
}
)json";

// In each component the Nth button is the Nth case below.
constexpr const char* kPanel = R"(
import { useState, useService, useResource } from "tessera";
export function Panel(): Node {
  const api = useService<Api>();
  const [out, setOut] = useState<string>("");
  const [done, setDone] = useState<int>(0);
  const ok = async () => {
    try {
      const a = await api.load("a");
      setOut(a);
    } catch (e) {
      setOut(e.message);
    } finally {
      setDone(done + 1);
    }
  };
  const tasked = async () => {
    try {
      const pending = api.load("t");
      const t = await pending;
      setOut(t);
    } catch (e) {
      setOut(e.message);
    }
  };
  return (
    <View>
      <Text>{out}</Text>
      <Button onClick={ok}>ok</Button>
      <Button onClick={() => api.load("bad").then(r => setOut(r)).catch(e => setOut(e.message))
                            .finally(() => setDone(done + 1))}>bad</Button>
      <Button onClick={() => api.load("x").then(r => api.load(r)).then(r => setOut(r))
                            .catch(e => setOut(e.message))}>chain</Button>
      <Button onClick={() => Promise.all([api.load("p"), api.load("q")])
                            .then(([p, q]) => setOut(`${p}+${q}`))
                            .catch(e => setOut(e.message))}>all</Button>
      <Button onClick={() => Promise.all([api.load("p"), api.load("bad")])
                            .then(([p, q]) => setOut(p))
                            .catch(e => setOut(e.message))}>allBad</Button>
      <Button onClick={() => Promise.race([api.load("r"), api.load("s")])
                            .then(first => setOut(first))
                            .catch(e => setOut(e.message))}>race</Button>
      <Button onClick={() => Promise.allSettled([api.load("p"), api.load("bad")])
                            .then(([p, q]) => setOut(`${p.ok ? p.value : p.error}|${q.ok ? q.value : q.error}`))}>settled</Button>
      <Button onClick={tasked}>tasked</Button>
    </View>
  );
}
// A component holds at most 8 async handlers and chains, so the slot policy has its own.
export function Slots(): Node {
  const api = useService<Api>();
  const [slow, setSlow] = useState<string>("");
  const [kept, setKept] = useState<string>("");
  const latest = async () => {
    setSlow("started");
    await sleep(100);
    try {
      const r = await api.load("late");
      setSlow(r);
    } catch (e) {
      setSlow(e.message);
    }
  };
  const once = async () => {
    await sleep(100);
    try {
      const r = await api.save("once");
      setKept(r);
    } catch (e) {
      setKept(e.message);
    }
  };
  return (
    <View>
      <Text>{slow}</Text>
      <Text>{kept}</Text>
      <Button onClick={latest}>latest</Button>
      <Button onClick={once}>once</Button>
    </View>
  );
}

// Decision 1.7: a resource keyed by `id`; `open` loads it after a sleep, `next` changes the key.
export function Folder(): Node {
  const api = useService<Api>();
  const [id, setId] = useState<string>("one");
  const [out, setOut] = useState<string>("idle");
  const feed = useResource(api.load, { key: id });
  const open = async () => {
    await sleep(100);
    try {
      const r = await api.load(id);
      setOut(r);
    } catch (e) {
      setOut(e.message);
    }
  };
  return (
    <View>
      <Text>{out}</Text>
      <Button onClick={open}>open</Button>
      <Button onClick={() => setId("two")}>next</Button>
    </View>
  );
}
// A handler's own values (the event's text, the row) are still there when the run resumes.
export function Rows(): Node {
  const api = useService<Api>();
  const [keys, setKeys] = useState<string[]>(["five"]);
  const [out, setOut] = useState<string>("");
  const rename = async (e: TextChangeEvent) => {
    await sleep(100);
    try {
      const r = await api.load(e.value);
      setOut(r);
    } catch (err) {
      setOut(err.message);
    }
  };
  return (
    <View>
      <Text>{out}</Text>
      <TextInput onChange={rename} />
      {keys.map(k => (
        <Button key={k} onClick={() => api.load(k).then(r => setOut(r))
            .catch(err => setOut(err.message))}>{k}</Button>
      ))}
    </View>
  );
}
)";

void collect_buttons(const ir::Node& node, std::vector<std::uint64_t>& out) {
    if ((node.kind == ir::NodeKind::Button || node.kind == ir::NodeKind::TextInput) &&
        !node.automation_id.empty()) {
        out.push_back(std::stoull(node.automation_id));
    }
    for (const auto& child : node.children) {
        collect_buttons(child, out);
    }
}

std::string cell(const ui::StateSnapshot& state, std::string_view name) {
    for (const ui::StateCell& item : state) {
        if (item.name != name) {
            continue;
        }
        if (const std::string* text = std::get_if<std::string>(&item.value)) {
            return *text;
        }
        if (const int* number = std::get_if<int>(&item.value)) {
            return std::to_string(*number);
        }
    }
    return "(missing)";
}

struct Rig {
    std::optional<cli::EvaluatedScene> scene;
    ui::style::CompiledStyleSheet sheet =
        ui::style::compile_stylesheet("View { display: flex; flex-direction: column; }\n"
                                      "Text { display: block; height: 16px; }\n"
                                      "Button { width: 120px; height: 16px; }\n");
    std::optional<cli::PreviewSession> session;
    std::vector<std::uint64_t> buttons;
    int saves = 0;

    explicit Rig(std::string_view component) {
        cli::ProjectInput input;
        const std::array<cli::ProjectFile, 1> sources{{{"ui/Panel.tsx", kPanel}}};
        input.sources = sources;
        input.entry = "ui/Panel.tsx";
        input.services_manifest = kManifest;
        auto evaluated = cli::evaluate_project(input, "preview", component);
        if (!evaluated) {
            expect(false, "the panel evaluates: " + evaluated.error().detail);
            return;
        }
        scene.emplace(std::move(*evaluated));
        collect_buttons(scene->selected().root, buttons);
        cli::PreviewSession::Options options;
        options.height = 640.0f;
        options.service_request =
            [this](
                std::string_view, std::string_view method,
                const std::vector<eval::Value>& args) -> std::expected<eval::Value, std::string> {
            const std::string key = args.empty() || args[0].as_string() == nullptr
                                        ? std::string()
                                        : *args[0].as_string();
            if (method == "save") {
                ++saves;
            }
            if (key == "bad") {
                return std::unexpected(std::string("boom"));
            }
            return eval::Value::of_string("<" + key + ">");
        };
        session.emplace(scene->module, scene->selected(), sheet, options);
    }

    std::string click(std::size_t index, std::string_view name = "state::out") {
        expect(index < buttons.size() && session->click(buttons[index]).found,
               "button " + std::to_string(index) + " is clickable");
        return cell(session->state(), name);
    }
};

void expect_text(const std::string& got, std::string_view want, std::string_view what) {
    expect(got == want,
           std::string(what) + ": got `" + got + "`, want `" + std::string(want) + "`");
}

void test_steps_errors_and_joins(Rig& rig) {
    expect_text(rig.click(0), "<a>", "try around an await");
    expect_text(cell(rig.session->state(), "state::done"), "1", "finally ran");
    expect_text(rig.click(1), "boom", "a rejected chain reaches .catch");
    expect_text(cell(rig.session->state(), "state::done"), "2", ".finally ran");
    expect_text(rig.click(2), "<<x>>", "each step receives the previous value");
    expect_text(rig.click(3), "<p>+<q>", "Promise.all binds the tuple");
    expect_text(rig.click(4), "boom", "Promise.all rejects with the failed child");
    expect_text(rig.click(5), "<r>", "Promise.race resolves to the first");
    expect_text(rig.click(6), "<p>|boom", "allSettled reports each member");
    expect_text(rig.click(7), "<t>", "await of a task local");
    expect(rig.session->pending_tasks() == 0 && rig.session->effect_failures().empty(),
           "every run ended without an uncaught failure");
}

// Decision 12: all-idempotent bodies replace their run; a non-idempotent one ignores the click.
void test_second_click_while_in_flight(Rig& rig) {
    expect_text(rig.click(0, "state::slow"), "started", "the body runs to its sleep");
    rig.session->advance(60);
    (void)rig.click(0, "state::slow");
    expect(rig.session->pending_tasks() == 1, "the second run replaced the first");
    rig.session->advance(60);
    expect_text(cell(rig.session->state(), "state::slow"), "started",
                "the replaced run never wakes");
    rig.session->advance(40);
    expect_text(cell(rig.session->state(), "state::slow"), "<late>", "the latest run finishes");

    (void)rig.click(1, "state::kept");
    rig.session->advance(60);
    (void)rig.click(1, "state::kept");
    rig.session->advance(40);
    expect_text(cell(rig.session->state(), "state::kept"), "<once>",
                "the first run finishes; the second click was ignored");
    expect(rig.saves == 1, "the non-idempotent call ran once");
    expect(rig.session->pending_tasks() == 0, "nothing is left");
}

void test_unmount_cancels(Rig& rig) {
    (void)rig.click(0, "state::slow");
    rig.session->cancel_effects();
    rig.session->advance(200);
    expect_text(cell(rig.session->state(), "state::slow"), "started",
                "a cancelled run never reaches its next setter");
    expect(rig.session->pending_tasks() == 0, "the run is gone");
}

// Decision 1.7: the answer for a key the component has left is dropped, one for the same key lands.
void test_a_changed_resource_key_drops_the_run(Rig& rig) {
    (void)rig.click(0);
    rig.session->advance(100);
    expect_text(cell(rig.session->state(), "state::out"), "<one>", "the same key lands");
    (void)rig.click(0);
    rig.session->advance(60);
    (void)rig.click(1);
    rig.session->advance(60);
    expect_text(cell(rig.session->state(), "state::id"), "two", "the key moved");
    expect_text(cell(rig.session->state(), "state::out"), "<one>", "the stale run is dropped");
    expect(rig.session->pending_tasks() == 0 && rig.session->effect_failures().empty(),
           "a dropped run is not a failure");
}

void test_a_run_keeps_its_parameters(Rig& rig) {
    (void)rig.click(0);
    cli::PreviewInput typed;
    typed.kind = cli::PreviewInput::Kind::Text;
    typed.text = "typed";
    expect(rig.session->dispatch(typed), "the text reaches the field");
    rig.session->advance(100);
    expect_text(cell(rig.session->state(), "state::out"), "<typed>", "the event's text survives");
    expect_text(rig.click(1), "<five>", "a chain reads its row");
}

} // namespace

int main() {
    Rig panel("Panel");
    Rig slots("Slots");
    Rig folder("Folder");
    Rig rows("Rows");
    if (panel.session && panel.session->built() && slots.session && slots.session->built() &&
        folder.session && folder.session->built() && rows.session && rows.session->built()) {
        test_steps_errors_and_joins(panel);
        test_second_click_while_in_flight(slots);
        test_unmount_cancels(slots);
        test_a_changed_resource_key_drops_the_run(folder);
        test_a_run_keeps_its_parameters(rows);
    } else {
        expect(false, "the components build");
    }
    if (failures != 0) {
        tessera::testing::err() << "scene_async_handlers: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "scene_async_handlers: ok\n";
    return 0;
}
