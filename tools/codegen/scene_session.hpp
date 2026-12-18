// SPDX-License-Identifier: MIT

#pragma once

#include "scene_build.hpp"
#include "scene_layout.hpp"
#include "scene_override.hpp"
#include "scene_pending.hpp"
// Forward-declared so `scene_session_slots.hpp` can define the nested slot records
// before the class body below (the split that keeps this header under the size limit).
class PreviewSession;

#include "scene_session_input.hpp"
#include "scene_session_slots.hpp"
#include "scene_state.hpp"
#include "scene_stylesheet.hpp"
#include "scene_text_field.hpp"
#include "tessera/appfw/timer_host.hpp"
#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/ir/module.hpp"
#include "tessera/hal/fold_posture.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/timer_queue.hpp"
#include "tessera/ui/behavior/instance.hpp"
#include "tessera/ui/forms/form_model.hpp"
#include "tessera/ui/layout/layout_settle.hpp"
#include "tessera/ui/responsive/environment_set.hpp"
#include "tessera/ui/responsive/size_class.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/state_snapshot.hpp"
#include "tessera/ui/style/compiled_stylesheet.hpp"
#include "tessera/ui/text/text_measure.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// The preview's interaction session (issue #168, P4): one in-memory evaluation browser input
// routes into, whose state cells survive a source edit by component identity and cell id
// (`scene_state.hpp` states that rule).
//
// **What a synthetic click actually invokes.** The preview is an IR *evaluator*: it does not run
// the developer's C++. A click goes through the engine's own `ui::InputRouter`
// (`src/ui/scene/input_dispatch.cpp`) — hit testing, capture, focus, click synthesis and W3C
// propagation are the production paths, identical to native — and what that path reaches is a
// `Node::bind_event` callback this session installs, which runs the IR *preview body* of the
// node's handler through `eval::Evaluator::run`, the same action list the parity runner executes
// for a `click <automationId>` step. Consequences, reported rather than implied: a native binding
// with no preview body does nothing here; a handler declaring a payload parameter cannot run (the
// evaluator has no record value for it) and is counted in `unrun`; the developer's C++ is never
// executed, and this session makes no claim to execute it.
namespace tessera::compiler::codegen::cli {

// The text module this session's measurement seam names lives one namespace up.
namespace text = tessera::ui::text;

// One evaluation. Construction seeds the scope (carried cells first, then initializers), builds the
// scene, binds the IR handlers, resolves style and lays the tree out.
//
// **Blocking and threading:** a session is a value the caller owns on one thread. Nothing here
// starts a thread, waits on a wall clock, touches the filesystem or performs I/O; a page calls it
// between frames. The scene borrows the IR's strings, so the module and component outlive it.
class PreviewSession {
public:
    // The host's synchronous answer to one awaited service call, by `svc::` target and manifest
    // method (see Options::service_request).
    using ServiceRequestFn = std::function<std::expected<eval::Value, std::string>(
        std::string_view target, std::string_view method, const std::vector<eval::Value>& args)>;

    struct Options {
        float width = 320.0f;
        float height = 240.0f;
        float dpi_scale = 1.0f;
        // The simulated foldable posture (#408); `set_posture()` re-lays out in place.
        tessera::hal::FoldPosture posture = tessera::hal::FoldPosture::None;
        // The simulated skin's safe area (#171); layout inputs, re-laid out on a skin change.
        tessera::hal::WindowInsets insets;
        tessera::hal::CutoutInfo cutouts;
        // The media-independent sheet form (#436); empty keeps the caller's compiled `sheet`.
        std::optional<PreparedPreviewSheets> prepared;
        tessera::ui::style::MediaContext media;
        // State carried from the previous evaluation; `live_component_ids` names every live id.
        const CarriedState* carried = nullptr;
        const std::vector<std::string>* live_component_ids = nullptr;
        // The text measurement seam for every layout this session runs, including the one a
        // post-dispatch rebuild performs. Null keeps the deterministic stub; a real face measures
        // the boxes its glyphs will actually fill (issue #387).
        std::shared_ptr<const text::TextMeasurer> measurer;
        // The designer's override layer (designer-protocol-v1 section 9.2), or null for none. NOT
        // owned: the canvas session owns the layer and it outlives every tree, so each rebuild
        // re-applies the same entries to the tree it just built.
        const OverrideLayer* overrides = nullptr;
        // The default-locale catalog for `message` reads (#1105); null shows the visible id. NOT
        // owned: it is `EvaluatedScene::messages`, kept alive with the module.
        const PreviewMessages* messages = nullptr;
        // The evaluator budget for handlers this session runs (ADR-122 spike): a host that runs a
        // source it did not write caps stored-value bytes and handler steps, and a handler that
        // exceeds either reports unrun with no partial write. Both zero (the default) is unlimited,
        // which is every existing caller, so no caller changes unless it opts in. Installed here,
        // once, so every `evaluator_.run` path (scene events, size observations, form callbacks)
        // is capped alike; the step counter resets per dispatch, as the spike's host does.
        eval::Evaluator::Budget budget;
        // The host's answer to an awaited service call, or null for no channel (an awaited
        // call then fails its run by name). The fire-and-forget `callService` sink is separate
        // and untouched. Synchronous by design: a real host answers on its completion queue.
        ServiceRequestFn service_request;
        // Starts of async effects per session (ADR-104 spike parity): a loop that keeps
        // changing its own dependency stops here instead of running forever.
        std::size_t max_effect_runs = 64;
    };

    PreviewSession(const ir::IrModule& module, const ir::Component& component,
                   const ui::style::CompiledStyleSheet& sheet, Options options);
    ~PreviewSession();

    PreviewSession(const PreviewSession&) = delete;
    PreviewSession& operator=(const PreviewSession&) = delete;

    // Routes one event through `ui::InputRouter`; false when nothing received it. Handler bodies
    // run in capture/target/bubble order; the tree is rebuilt afterwards if state changed.
    bool dispatch(const PreviewInput& input);
    // Runs the handlers of the animation/transition events the motion pipeline delivered since the
    // last call (#1318), payload record bound; rebuilds when state changed. True when it rebuilt.
    bool run_animation_handlers();

    // Effects and timers (ADR-104): a build starts the root component's effects whose deps
    // changed — sync bodies run whole (cleanup of the previous run first), async runs go
    // until their first `await sleep` or an awaited service call through
    // `Options::service_request`. The session owns the timer stack (`ManualClock` +
    // `TimerQueue` + `TimerHost`, as `TestApp` wires it), so `setTimeout`/`setInterval`/
    // `useNow` arm real timers; `advance()` is the only mover of either clock (see
    // `scene_session_timers.cpp` for the firing order and bounds). `await sleep` inside a
    // `try` is refused by name, and writes before a suspension point stay applied when a run
    // later fails (only locals roll back: no snapshot survives a resume).
    void advance(std::uint64_t ms);
    // Surface hidden/occluded pause (ADR-104 follow-up 4, #1526): `keepAlive` timers ignore it.
    void set_surface_paused(bool paused) noexcept;
    [[nodiscard]] bool surface_paused() const noexcept;
    // Unmount: every run in flight is cancelled and never reaches its next setter, sync
    // cleanups run, and every timer is disarmed.
    void cancel_effects();
    // Timers currently armed on the session clock (a test/host fact, like `pending_tasks()`).
    [[nodiscard]] std::size_t pending_timers() const noexcept;
    [[nodiscard]] std::size_t pending_tasks() const noexcept;
    [[nodiscard]] std::size_t effect_runs() const noexcept {
        return effect_runs_;
    }
    [[nodiscard]] const std::vector<std::string>& effect_failures() const noexcept {
        return effect_failures_;
    }

    // Scripted click: find by automation id, then press/release at its centre through the router.
    [[nodiscard]] PreviewClickResult click(std::uint64_t automation_id);

    // The focused `TextInput`/`TextArea` (issue #601): text reaches it through `dispatch()`, whose
    // `TextChange` runs the `onChange` body with a `TextChangeEvent`.
    [[nodiscard]] PreviewTextField focused_text_field() const;
    // The focused field's selected text (copy and cut read it), empty when nothing is selected.
    [[nodiscard]] std::string focused_text_selection() const;
    // True when the last `dispatch()` was consumed by a text field (the page may preventDefault).
    [[nodiscard]] bool text_consumed() const noexcept {
        return text_consumed_;
    }
    // Publishes every field's caret, selection and preedit into its paint data (idempotent).
    void sync_text_fields();
    // A press or drag (`extend`) in the focused field; `clicks` 2 selects a word, 3+ the value.
    bool move_text_caret(std::size_t byte_offset, bool extend, std::uint32_t clicks = 1);

    // Every state and animated cell in declaration order, in the existing `ui::StateCell`
    // representation: what generated `snapshot_state()` returns and the parity runner compares.
    [[nodiscard]] ui::StateSnapshot state() const;
    // This session's state, for handing to the next evaluation after an edit.
    [[nodiscard]] CarriedState capture() const;

    // Re-lays THIS tree out in place (#408/#436/#171): nothing is re-evaluated, so scope, focus
    // and hover survive. False when already there or when no tree was built.
    bool set_posture(tessera::hal::FoldPosture posture);
    bool set_viewport(float width, float height, float dpi_scale);

    // One pass for both layout inputs; the two setters above are its narrow spellings.
    bool relayout_at(float width, float height, float dpi_scale, tessera::hal::FoldPosture posture);
    bool relayout_at(float width, float height, float dpi_scale, tessera::hal::FoldPosture posture,
                     const tessera::hal::WindowInsets& insets,
                     const tessera::hal::CutoutInfo& cutouts);

    // Swaps the theme sheet (`Origin::Theme`, #1182) in place: restyle, no re-evaluation; empty
    // removes.
    bool set_theme(std::optional<ui::style::PreparedStyleSheet> theme);

    // Syncs the live tree with the override layer (designer-protocol-v1 9.2-9.4): restyle only.
    bool resync_overrides();

    // How many times the cascade has been resolved: 1 at construction, +1 per re-resolve (#436).
    [[nodiscard]] std::uint64_t cascade_generation() const noexcept {
        return cascade_generation_;
    }

    // The sheet the tree is CURRENTLY laid out with; a painter reads it here, never keeps a copy.
    [[nodiscard]] const ui::style::CompiledStyleSheet& sheet() const noexcept {
        return sheet_;
    }

    // The ADR-041 settle loop (#693), shared with `AppHost`: a crossed `@container` has re-styled.
    [[nodiscard]] const ui::layout::LayoutSettle& settle() const noexcept {
        return settle_;
    }
    // The settle counters (rounds, engine rounds, deferred observations, round-limit hits).
    [[nodiscard]] const ui::layout::SettleTotals& settle_totals() const noexcept {
        return settle_.totals();
    }

    // `prefers-reduced-motion` (#1316): re-resolves `@media`, pushes the hook, rebuilds.
    bool set_reduced_motion(bool reduced);
    // The `useBreakpoint()` consumers (#692), pushed from `set_viewport` as `AppHost` does.
    [[nodiscard]] ui::responsive::EnvironmentSet& environment_values() noexcept {
        return environment_;
    }
    // The size class in force, from the media context.
    [[nodiscard]] ui::responsive::SizeClass size_class() const noexcept {
        return ui::responsive::size_class_for(media_);
    }

    // The `WindowMetrics` the current tree was laid out against, fold included.
    [[nodiscard]] const tessera::hal::WindowMetrics& metrics() const noexcept {
        return metrics_;
    }

    [[nodiscard]] const eval::Scope& scope() const noexcept {
        return scope_;
    }
    [[nodiscard]] const ui::Node& root() const noexcept {
        return *root_;
    }
    // The live tree for the animation driver (#603).
    [[nodiscard]] ui::Node& mutable_root() noexcept {
        return *root_;
    }
    [[nodiscard]] const ui::InputRouter& router() const noexcept {
        return router_;
    }
    // The mutable router, for the host operations that are not events: releasing focus when the
    // page's element loses it, and leaving the tab order at its ends (issue #388, focus).
    [[nodiscard]] ui::InputRouter& router() noexcept {
        return router_;
    }
    [[nodiscard]] ui::Node& root() noexcept {
        return *root_;
    }
    [[nodiscard]] const StateCarryReport& carry_report() const noexcept {
        return carry_report_;
    }
    [[nodiscard]] std::size_t bound_handlers() const noexcept {
        return slots_.size();
    }
    [[nodiscard]] bool built() const noexcept {
        return built_;
    }
    // Why the tree could not be built (a `TESSERA_SCENE_UNSUPPORTED` sentence naming the
    // construct), or empty when it was. The canvas reports it, so a person reads "a user component
    // instance needs prop binding..." instead of a generic refusal.
    [[nodiscard]] const std::string& build_error() const noexcept {
        return build_error_;
    }
    // What the most recent `dispatch()` ran and could not run, in binding order — so a handler
    // this slice cannot execute is visible to the page, never silent.
    [[nodiscard]] const std::vector<std::string>& last_ran() const noexcept {
        return ran_;
    }
    [[nodiscard]] const std::vector<std::string>& last_unrun() const noexcept {
        return unrun_;
    }

    // Why the last dispatch could not run what it reached: the first unrun slot's own reason
    // (`bind_handler`'s sentence), or empty when everything reached ran.
    [[nodiscard]] const std::string& last_unrun_reason() const noexcept {
        return unrun_reason_;
    }
    // Runs one named handler body against the root component's scope (the parity runner's `call`
    // step, in session form): resolved as a scene binding resolves it, payload parameters reported
    // unrun rather than bound, a state-moving body rebuilds afterwards. False when nothing ran;
    // `ran`/`unrun` are NOT updated — a direct call is not a dispatch.
    bool call_handler(const std::string& handler_id,
                      const std::vector<eval::Value>& arguments = {});

    // The behavior instances (ADR-064 item 7): one per IR `behaviors` entry, run by the session
    // itself from the same registry as the generated base — the preview never runs developer C++.
    [[nodiscard]] std::size_t behavior_count() const noexcept {
        return behaviors_.size();
    }
    // Behavior `index`'s current outputs (empty when absent/unattached — read manifest defaults),
    // its registry name (`press_feedback`, or empty), and whether it attached to every target.
    [[nodiscard]] std::span<const ui::behavior::OutputValue>
    behavior_outputs(std::size_t index) const;
    [[nodiscard]] std::string_view behavior_name(std::size_t index) const;
    // True when behavior `index` is attached to every target its refs resolved to.
    [[nodiscard]] bool behavior_attached(std::size_t index) const;

    // The IR source span of every node in the live tree, keyed by scene node id (issue #171's
    // `source.patch` slice), filled by the build walk and replaced by every rebuild. A side table,
    // not a `ui::Node` field: a span is a design-time fact no frame reads, so growing every node
    // for it would be a memory-budget decision taken for a query.
    [[nodiscard]] const std::vector<SceneBuildResult::SceneNodeSource>&
    node_sources() const noexcept {
        return node_sources_;
    }

    // The node with this automation id, or null. A read-only lookup for a caller that needs a fact
    // about the node (its class name, for a `class` commit) without a mutable handle into the tree.
    [[nodiscard]] const ui::Node* find_by_automation_id(std::uint64_t automation_id) const;

    // The pending UI of the preview (issue #657, pending-ui-v1.md section 10): drives one resource
    // double and rebuilds the tree, so the page shows the fallback, the content or the pending
    // state the boundary rule gives. `ok` is false for a component with no `useResource`.
    [[nodiscard]] PendingControlResult control_resource(const PendingControl& control);
    [[nodiscard]] PendingReport pending_report() const;

private:
    // Text fields and library-Form bindings (#601/#1140), defined in `scene_session_text.cpp`,
    // `scene_session_form.cpp` and `scene_session_form_run.cpp`.
    void attach_text_fields(const SceneBuildResult& built);
    void detach_text_fields();
    void attach_forms(const SceneBuildResult& built);
    bool run_form_action(const std::string& action, std::size_t form_index, std::size_t frame);
    void apply_form_fields(std::size_t form_index);
    void sync_form_fields();
    bool run_form_callback(const std::string& handler_id, std::size_t frame);
    [[nodiscard]] std::vector<SceneFormBinding>* form_bindings() noexcept {
        return &form_bindings_;
    }
    static void on_text_event(void* context, const ui::Event& event);
    static void on_form_submit_action(void* context); // #1140 item 2
    static void on_text_change(void* context, const ui::Event& event);
    // One observation per `onSizeChange` node of the tree just built (detached before it dies).
    void attach_size_observations(const SceneBuildResult& built);
    void detach_size_observations();
    // Runs the slot's IR body with a `SizeChangeEvent` record.
    static void on_size_change(void* context, const ui::layout::SizeChange& size);
    // The settle loop's relayout hook (a state-changing round re-evaluates).
    static void settle_relayout(void* context);

    void rebuild();
    // Puts the override layer's entries onto the tree `rebuild()` just built.
    void apply_overrides();
    // Takes every applied override off, restoring the replaced inline value.
    void restore_overrides();
    // One layout pass against `layout_metrics_`/`sheet_`; no re-evaluation.
    [[nodiscard]] bool relayout();
    void bind_handler(std::uint64_t automation_id, const std::string& event,
                      const std::string& handler_id, std::size_t frame,
                      const std::vector<std::pair<std::string, eval::Value>>& captures = {});
    // Runs `actions` against frame `frame`'s scope (0 is the root; a `callProp` runs in the
    // caller's frame). `scope` replaces that scope for this run (a bound parameter).
    [[nodiscard]] bool run_actions(std::size_t frame, const std::vector<ir::Action>& actions,
                                   eval::Scope* scope = nullptr);
    // The same run over a slice (an effect runner walks a body action by action so it can
    // suspend at an `await` or arm a timer, ADR-104).
    [[nodiscard]] bool run_actions_slice(std::size_t frame, std::span<const ir::Action> actions);
    static void on_prop_call(void* context, const std::string& target, bool has_payload);
    // Attaches every IR behavior to its target nodes; a missing target attaches nothing.
    void attach_behaviors(const SceneBuildResult& built);
    // Recomputes every attached behavior's outputs from the scene's interaction state.
    void refresh_behaviors();
    // Detaches every behavior before the tree it targets is destroyed.
    void detach_behaviors();
    // Runs the callback owning a fired binding; true when there is one (chord consumed).
    bool run_behavior_accelerator(std::uint32_t fired);
    // Writes the outputs into the scope (`beh::<name>.<output>`); true when any value changed.
    bool sync_behavior_outputs();
    // Rebuilds (bounded) until the tree's outputs match the behaviors; replays pointer and press.
    void settle_behavior_outputs();
    static void on_scene_event(void* context, const ui::Event& event);
    void run_handler(const std::string& handler_id, const std::vector<ir::Action>* actions,
                     std::size_t frame,
                     const std::vector<std::pair<std::string, eval::Value>>* captures = nullptr);
    [[nodiscard]] ui::Node* node_by_automation_id(std::uint64_t automation_id);
    // The node with this SCENE id (the identity a `ref` resolved to), or null.
    [[nodiscard]] ui::Node* node_by_id(std::uint64_t node_id);
    // #1199: `run_handler`'s body for a scene event whose handler reads the loop names.
    [[nodiscard]] bool
    run_captured_actions(std::size_t frame, const std::vector<ir::Action>& actions,
                         const std::vector<std::pair<std::string, eval::Value>>& c);
    // Async-effect execution (ADR-104, `scene_session_effects.cpp`): drive one suspended run
    // until it suspends or ends, and run one action block (top level or a try body).
    enum class EffectFlow { Done, Suspended, Failed };
    void start_effects();
    // Sync effects and their timers (ADR-104), defined in `scene_session_timers.cpp`: run one
    // sync effect's cleanup (when owed) and timer disarms, run its body unless the run is
    // over the bound, walk an action list arming/running timers, fire one timer callback,
    // and count one firing against the per-advance cap.
    void run_sync_effect_cleanup(std::size_t index);
    void run_sync_effect(std::size_t index);
    [[nodiscard]] bool run_timer_actions(std::size_t effect, std::span<const ir::Action> actions,
                                         std::string& error);
    void run_timer_callback(const std::string& handler_id, std::size_t effect);
    bool charge_timer_firing();
    void drive_effect(std::size_t task_index);
    [[nodiscard]] EffectFlow run_effect_block(const std::vector<ir::Action>& actions,
                                              std::size_t from, PreviewEffectTask& task,
                                              std::string& error, bool top);
    [[nodiscard]] EffectFlow run_effect_try(const ir::Action& action, PreviewEffectTask& task,
                                            std::string& error);
    void append_cell(ui::StateSnapshot& out, const std::string& id, const std::string& type) const;

    const ir::IrModule& module_;
    const ir::Component& component_;
    ui::style::CompiledStyleSheet sheet_;
    Options options_;
    // The ADR-041 settle loop (issue #693), shared with `AppHost` so the preview agrees with it.
    ui::layout::LayoutSettle settle_;
    // The `useBreakpoint()` consumers (#692) and the class last pushed.
    ui::responsive::EnvironmentSet environment_;
    ui::responsive::SizeClass pushed_size_class_ = ui::responsive::SizeClass::Compact;
    // Pushes the size class to every `useBreakpoint()` consumer (a no-op when unchanged).
    void push_size_class();
    // The media context `sheet_` was resolved against (issue #436), so a viewport change can ask
    // whether a `@media` answer moves before resolving anything.
    ui::style::MediaContext media_;
    // What `sheet_`'s `env()` was resolved against (ADR-074), so a safe-area or posture change can
    // ask whether a variable a sheet reads moved before resolving anything.
    ui::style::StyleEnvironment style_environment_;
    std::uint64_t cascade_generation_ = 1;
    eval::Scope scope_;
    // Null unless the component declares a `useResource`; owns the resource doubles.
    std::unique_ptr<PendingPreview> pending_;
    // Component instances (issue #594): their state persists across rebuilds; `frames_` is the
    // last build's frame table (frame 0 is the root, pointing at `scope_`).
    InstanceScopes instance_scopes_;
    std::vector<SceneInstanceFrame> frames_;
    // The metadata strings the last build evaluated, which the tree borrows.
    std::deque<std::string> metadata_strings_;
    PreviewCallContext* active_call_ = nullptr;
    StateCarryReport carry_report_;
    std::unique_ptr<ui::Node> root_;
    ui::InputRouter router_;
    eval::Evaluator evaluator_;
    SceneMetrics layout_metrics_; // the simulated window the tree was laid out against (#408)
    hal::WindowMetrics metrics_;
    std::vector<std::unique_ptr<PreviewHandlerSlot>> slots_;
    // One entry per `onSizeChange` node of the live tree (#694), detached before it dies.
    std::vector<std::unique_ptr<PreviewSizeSlot>> size_slots_;
    // One per text field; survives `rebuild()` (matched by automation id).
    std::vector<std::unique_ptr<PreviewTextEdit>> text_fields_;
    // Issue #1140 item 4: the live library-Form controllers (they survive a rebuild).
    std::vector<std::unique_ptr<PreviewFormState>> form_states_;
    std::vector<SceneFormBinding> form_bindings_;
    bool text_consumed_ = false;
    long long pending_form_submit_ = -1; // #1140 item 2: Enter asked to submit (-1 = none)
    std::vector<PreviewBehaviorSlot> behaviors_;
    // Last pointer position, replayed after an output-driven rebuild.
    bool has_pointer_ = false;
    float pointer_x_ = 0.0f, pointer_y_ = 0.0f;
    // The held PointerDown, replayed after a rebuild (`:active`/capture survive it).
    std::optional<PreviewInput> held_press_;
    // Why a behavior could not attach (reported, never swallowed).
    std::vector<std::string> behavior_errors_;
    std::vector<std::string> ran_, unrun_;
    std::string unrun_reason_; // the first unrun slot's reason of the last dispatch
    // The IR spans of the live tree (#171), replaced by every `rebuild()`.
    std::vector<SceneBuildResult::SceneNodeSource> node_sources_;
    std::vector<PreviewAppliedOverride> applied_overrides_;
    std::deque<std::string> override_text_;
    double next_timestamp_s_ = 0.0;
    bool built_ = false;
    std::string build_error_;
    // Set by a handler that changed state; consumed by the rebuild after it.
    bool dirty_ = false;
    // True while `settle_.run()` is on the stack (a nested rebuild must not re-enter it).
    bool in_settle_ = false;
    // Effect state (ADR-104): the suspended runs, the per-effect dependency snapshots, the
    // starts spent so far, the failures kept for the host, the session clock in milliseconds
    // (moved only by `advance()`), and the re-entry guard for a drive on the stack.
    std::vector<PreviewEffectTask> effect_tasks_;
    std::vector<PreviewEffectDeps> effect_deps_;
    std::size_t effect_runs_ = 0;
    std::vector<std::string> effect_failures_;
    std::uint64_t effect_now_ms_ = 0;
    bool in_effect_drive_ = false;
    // The timer stack (ADR-104), wired as `TestApp` wires it: the session's own `ManualClock`
    // (moved only by `advance()`, in step with `effect_now_ms_`), its queue, and the host the
    // effect bodies arm through. One `TimerSlot` per `timer::<n>` call site, keyed by the id.
    runtime::ManualClock clock_;
    runtime::TimerQueue timers_;
    appfw::TimerHost timer_host_{clock_, timers_};
    std::vector<std::pair<std::string, appfw::TimerSlot>> timer_slots_;
    // Firings spent by the `advance()` on the stack, against `max_effect_runs`; drives and
    // firings share one budget so neither work kind can spin inside one advance.
    std::size_t advance_budget_ = 0;
    bool in_timer_fire_ = false;
};

} // namespace tessera::compiler::codegen::cli
