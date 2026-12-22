// SPDX-License-Identifier: MIT

#pragma once

#include "genui_compile.hpp"
#include "genui_registry.hpp"
#include "genui_types.hpp"
#include "scene_build.hpp"
#include "scene_layout.hpp"
#include "scene_stylesheet.hpp"
#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/ui/automation/snapshot.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cstddef>
#include <deque>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::genui_spike {

namespace cli = tessera::compiler::codegen::cli;
namespace eval = tessera::compiler::eval;
namespace ui = tessera::ui;

// The host-level stylesheet every sandbox shares (ADR-122 decision 9: compiled once, resolved once
// per viewport, never per message). Empty `sheets` is the preview's built-in sheet.
class HostStyle {
public:
    [[nodiscard]] static std::shared_ptr<const HostStyle>
    create(std::span<const cli::SheetUse> sheets, float width, float height);
    [[nodiscard]] const ui::style::CompiledStyleSheet& sheet() const {
        return *sheet_;
    }
    [[nodiscard]] float width() const noexcept {
        return width_;
    }
    [[nodiscard]] float height() const noexcept {
        return height_;
    }

private:
    HostStyle() = default;
    cli::PreparedPreviewSheets prepared_;
    std::optional<ui::style::CompiledStyleSheet> sheet_;
    float width_ = 0.0f;
    float height_ = 0.0f;
};

class Instance;

// What the host installs to model services (ADR-122 decision 5). `on_call` is the evaluator's
// `callService` sink, `sync` runs at a frame boundary and may publish plain values into the
// instance.
class ServiceChannel {
public:
    virtual ~ServiceChannel() = default;
    virtual void on_call(Instance& instance, const std::string& target, const std::string& method,
                         const std::vector<eval::Value>& args) = 0;
    virtual void sync(Instance& instance) = 0;
    // An awaited call (`const r = await api.load(id)` in a `useAsyncEffect`, jsx-subset-v1-jsx.md
    // section 12.2): the result the effect binds to its local, or the refusal or error text that
    // the effect's `catch` receives. Same grant, call budget and log as `on_call`.
    [[nodiscard]] virtual std::expected<eval::Value, std::string>
    request(Instance& instance, const std::string& target, const std::string& method,
            const std::vector<eval::Value>& args) = 0;
};

// The state of one instance: the root scope and the scopes of the component instances (tessera-ui
// components keep their own cells). It is the state cache's value (ADR-122 decision 9).
struct State {
    eval::Scope scope;
    cli::InstanceScopes instances;

    [[nodiscard]] std::size_t bytes() const;
    [[nodiscard]] bool operator==(const State& other) const;
};

[[nodiscard]] std::size_t value_bytes(const eval::Value& value);

struct ClickResult {
    bool found = false;
    std::vector<std::string> ran;
    std::vector<std::string> unrun;
    std::optional<Diagnostic> error;
};

// One live sandbox: a scope, a scene tree built from the shared IR, and the handlers that mutate
// the scope. Single-threaded, like every scene object. The tree is replaced whole on a rebuild and
// is kept on failure.
class Instance {
public:
    struct Options {
        SandboxLimits limits;
        Clock clock;
        ServiceChannel* channel = nullptr;
        // ADR-122 decision 4: `onAction(name, payload)` in a generated handler. The instance
        // reports the call to this sink after the evaluator returns to the host, never from inside
        // the evaluation, so a host may replace the source in response.
        std::function<void(std::string_view name, const eval::Value& payload)> host_action;
        // The first scene node id this build hands out. A host that mounts the tree under a live
        // node passes a base derived from that node's id so the sandbox ids never collide with the
        // app's (issue #295's `node_id_base_` rule).
        std::uint64_t first_node_id = 2;
        // The depth the build may reach. `SandboxLimits::max_scene_depth` is the ceiling.
        std::size_t max_scene_depth = 32;
    };
    Instance(std::shared_ptr<const CompiledUnit> unit, std::shared_ptr<const HostStyle> style,
             Options options);
    ~Instance();
    Instance(const Instance&) = delete;
    Instance& operator=(const Instance&) = delete;

    // Builds (or rebuilds) the tree from the current scope. A failure keeps the previous tree.
    [[nodiscard]] std::optional<Diagnostic> build();
    // Rebuilds only when a published value or a handler changed the scope.
    [[nodiscard]] std::optional<Diagnostic> flush();
    // Flushes until nothing is dirty (an async effect that set state dirties the tree again), at
    // most `max_rounds` rebuilds: a loop that always changes its own dependency stops there.
    [[nodiscard]] std::optional<Diagnostic> settle(std::size_t max_rounds = 8);

    // Async effects (ADR-104, jsx-subset-v1-jsx.md section 12.2). A build starts every
    // `useAsyncEffect` whose dependencies differ from its last run (all of them on the first
    // build); the run goes until its first `await sleep` (a step boundary), awaiting a service call
    // inline through the channel. `advance` moves the sandbox clock and resumes the runs whose
    // delay elapsed. A failure nothing catches ends the run and is kept in `effect_failures`, never
    // thrown into the host.
    void advance(std::uint64_t ms);
    // Unmount: every run in flight is cancelled and never reaches its next setter (the component's
    // task scope owns the continuations, ADR-021, ADR-104). The destructor does the same.
    void cancel_effects();
    [[nodiscard]] std::size_t effect_runs() const noexcept {
        return effect_runs_;
    }
    [[nodiscard]] std::size_t pending_tasks() const noexcept {
        return tasks_.size();
    }
    [[nodiscard]] const std::vector<std::string>& effect_failures() const noexcept {
        return effect_failures_;
    }

    // The service channel (ADR-122 decision 5): a plain value stored under its reference id
    // (`obs::orders`) at a frame boundary. True when it differs from what the scope holds.
    bool publish(const std::string& id, eval::Value value);
    [[nodiscard]] const eval::Scope& scope() const noexcept {
        return scope_;
    }
    [[nodiscard]] const compiler::ir::Component& component() const {
        return unit_->selected();
    }

    // The state cache: copy out, and put back before the first build of a woken instance.
    [[nodiscard]] State capture() const;
    void restore(const State& state);

    // Runs the `onClick` handlers of the nth node named or reading `label` (the scripted click of
    // the parity runner: no hit test). Rebuilds when state changed.
    [[nodiscard]] ClickResult click(std::string_view label, std::size_t nth = 0);
    // The same for the node with this automation id (a host's scene-input path). Rebuilds when
    // state changed.
    [[nodiscard]] ClickResult press(std::uint64_t automation_id);

    // The host's stable mount node (ADR-122 decision 4's `GenUi` component): moves the current
    // tree's children under `host` and keeps the host as the instance's observable root, so every
    // later successful build replaces the children there and a failed build leaves them alone. The
    // host owns the tree; it outlives the instance or calls `unmount` first. It starts empty.
    void mount_into(ui::Node& host);
    // The host node is being destroyed: forget it and the tree it held. The scope stays, so the
    // next `flush()` builds a fresh tree.
    void unmount() noexcept;

    [[nodiscard]] bool built() const noexcept {
        return root_ref() != nullptr;
    }
    [[nodiscard]] const ui::Node& root() const {
        return *root_ref();
    }
    [[nodiscard]] ui::automation::UiSnapshot snapshot() const;
    [[nodiscard]] std::string snapshot_json() const;
    // The evaluation work of the last build, accepted or not (`SandboxLimits::max_build_steps`).
    [[nodiscard]] std::size_t build_steps() const noexcept {
        return build_steps_;
    }
    [[nodiscard]] std::size_t node_count() const noexcept {
        return nodes_;
    }
    [[nodiscard]] std::size_t rebuilds() const noexcept {
        return rebuilds_;
    }
    // sizeof the nodes plus the evaluated metadata strings: an estimate of the scene's own bytes.
    [[nodiscard]] std::size_t scene_bytes_estimate() const;
    [[nodiscard]] const StageTimes& times() const noexcept {
        return times_;
    }
    // The budget this instance actually runs under: the host's request tightened to the profile's
    // ceiling (ADR-140 section 6). Never larger than the unit's profile allows.
    [[nodiscard]] const SandboxLimits& limits() const noexcept {
        return options_.limits;
    }
    [[nodiscard]] const std::shared_ptr<const CompiledUnit>& unit() const noexcept {
        return unit_;
    }
    // The unit's own stylesheet, resolved for this instance's viewport (ADR-140 section 3.4);
    // null when the unit carried no CSS. Attached at the tree root by every layout pass.
    [[nodiscard]] const std::shared_ptr<const ui::style::CompiledStyleSheet>&
    unit_stylesheet() const noexcept {
        return unit_sheet_;
    }

    // ADR-140 section 4: the compiled-component boundary. One value struct per compiled component
    // instance, produced once per update from the prop cells the scene build evaluated. `callbacks`
    // in each struct names the caller's handler, which is how a compiled callback re-enters the
    // evaluator. Empty when the unit instantiates no registered component.
    [[nodiscard]] const std::vector<CompiledProps>& compiled_props() const noexcept {
        return compiled_props_;
    }
    // The scene events the last build installed (automation id + IR event name + handler). A host
    // that mounts the tree binds the ones its input router delivers; the side table is the mapping
    // `Node::bind_event` cannot carry.
    [[nodiscard]] const std::vector<cli::SceneBuildResult::SceneEventHandler>&
    handlers() const noexcept {
        return handlers_;
    }
    // The number of updates that converted their props. A `flush()` with no change does not
    // convert, because it does not rebuild.
    [[nodiscard]] std::size_t compiled_updates() const noexcept {
        return compiled_updates_;
    }

private:
    struct CallContext;
    // One run of an async effect, suspended at an `await sleep`: the top-level action to resume at,
    // the sandbox time it wakes, and the awaited locals it put in the scope (removed when it ends).
    struct EffectTask {
        std::size_t effect = 0;
        std::size_t next = 0;
        std::uint64_t wake_at = 0;
        std::vector<std::string> locals;
    };
    enum class Flow { Done, Suspended, Failed };
    // The root every read uses: the host after `mount_into`, otherwise the owned build.
    [[nodiscard]] ui::Node* root_ref() const noexcept {
        return external_root_ != nullptr ? external_root_ : root_.get();
    }
    // Moves `from`'s children under `to`, replacing what `to` held.
    static void transplant(ui::Node& from, ui::Node& to);
    void start_effects();
    void drive(std::size_t task_index);
    [[nodiscard]] Flow run_block(const std::vector<compiler::ir::Action>& actions, std::size_t from,
                                 EffectTask& task, std::string& error, bool top);
    [[nodiscard]] Flow run_try(const compiler::ir::Action& action, EffectTask& task,
                               std::string& error);
    [[nodiscard]] bool run_actions(std::size_t frame,
                                   const std::vector<compiler::ir::Action>& actions,
                                   eval::Scope* scope = nullptr);
    static void on_prop_call(void* context, const std::string& target, bool has_payload);
    static void on_prop_payload(void* context, const std::string& target,
                                const eval::Value& payload);
    static void on_service_call(void* context, const std::string& target, const std::string& method,
                                const std::vector<eval::Value>& args);

    std::shared_ptr<const CompiledUnit> unit_;
    std::shared_ptr<const HostStyle> style_;
    // Prepared once per unit, resolved once per instance (ADR-141 section 4: the same engine and
    // its caches, shared by every instance of the unit).
    std::shared_ptr<const ui::style::CompiledStyleSheet> unit_sheet_;
    Options options_;
    eval::Scope scope_;
    cli::InstanceScopes instances_;
    eval::Evaluator evaluator_;
    std::unique_ptr<ui::Node> root_;
    // The host's node after `mount_into`; borrowed until `unmount` or the instance's end.
    ui::Node* external_root_ = nullptr;
    std::deque<std::string> strings_;
    std::vector<cli::SceneInstanceFrame> frames_;
    std::vector<cli::SceneBuildResult::SceneEventHandler> handlers_;
    std::size_t nodes_ = 0;
    std::size_t build_steps_ = 0;
    std::size_t rebuilds_ = 0;
    // The compiled-component boundary value structs of the last update (ADR-140 section 4).
    std::vector<CompiledProps> compiled_props_;
    std::size_t compiled_updates_ = 0;
    bool dirty_ = false;
    StageTimes times_;
    CallContext* active_call_ = nullptr;
    // The payload of the `callProp` in flight (the evaluator reports it just before the call).
    std::optional<eval::Value> payload_;
    std::vector<std::string> ran_;
    std::vector<std::string> unrun_;
    std::vector<std::optional<std::vector<eval::Value>>> effect_deps_;
    std::vector<EffectTask> tasks_;
    std::vector<std::string> effect_failures_;
    std::uint64_t now_ms_ = 0;
    std::size_t effect_runs_ = 0;
};

} // namespace tessera::genui_spike
