// SPDX-License-Identifier: MIT

#pragma once

// The preview session's per-binding records, shared by the translation units that implement the
// session's event path (`scene_session_events.cpp`, `scene_session_size_change.cpp`,
// `scene_session_text.cpp`, `scene_session_form.cpp`). Not installed; only tools/codegen includes
// it.
//
// The binding records are `unique_ptr`-owned by the session because `Node::bind_event` and
// `LayoutObservation` hold a `void*` context for the binding's whole life, so the record must
// never move. They are standalone `Preview*` records, not nested in `PreviewSession`: a nested
// type cannot be defined for a class that is only forward-declared, and `PreviewSession` is
// forward-declared here so this header can be included before the class body (the split that
// keeps `scene_session.hpp` under the source-size limit).

#include "scene_build.hpp"
#include "scene_form.hpp"
#include "tessera/foundation/value/typed_value.hpp"
#include "tessera/ui/behavior/instance.hpp"
#include "tessera/ui/forms/form_model.hpp"
#include "tessera/ui/layout/layout_observer.hpp"
#include "tessera/ui/text/text_input_runtime.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::cli {

class PreviewSession;

// Fills the text payload and event type of `input` (a Text or Composition kind) into `event`. A
// commit is an `EditText`, which the controller treats as one insert; a payload past the event's
// bounded buffer is cut at a code point boundary. Defined in `scene_session_text.cpp`.
void fill_text_event(const PreviewInput& input, tessera::ui::InputEvent& event);

// The IR body of `handler_id` in `component` (a component handler or a native binding's preview
// block); false when neither exists. Defined in `scene_session_events.cpp`.
bool resolve_body(const ir::IrModule& module, const ir::Component& component,
                  const std::string& handler_id, const std::vector<ir::Param>*& params,
                  const std::vector<ir::Action>*& actions);

// One installed scene binding. `bind_event` takes a function pointer plus a `void*`, so the IR
// handler identity has to live in the context; this record is that context.
struct PreviewHandlerSlot {
    std::string handler_id;
    std::size_t frame = 0; // the component frame the handler belongs to (0 is the root)
    const std::vector<ir::Param>* params = nullptr;
    const std::vector<ir::Action>* actions = nullptr;
    // Issue #1199: the loop names the handler reads and their values at build time (the item and
    // index of the row the node was built for). Bound in the frame scope while the body runs.
    std::vector<std::pair<std::string, eval::Value>> captures;
    bool can_run = false;
    // Set by the scene callback: this dispatch reached the handler. Consumed (and cleared) by
    // `dispatch()`, which runs the body after the router has finished walking the tree.
    bool reached = false;
    // Animation and transition events delivered since `run_animation_handlers()` last ran: the
    // name (`animationName` / `propertyName`) and `elapsedTime` seconds of each, in order.
    std::vector<std::pair<std::string, double>> animation_events;
    std::string reason; // why not, when `can_run` is false
    // Issue #1140 item 4: the `form::submit`/`form::reset` action this slot runs instead of an
    // IR body, and the index (into the session's form table) of the owning `Form`. Empty/`npos`
    // for every ordinary handler slot.
    std::string form_action;
    std::size_t form_index = static_cast<std::size_t>(-1);
};

// One installed `onSizeChange` observation (ADR-041 item 3, issue #694). The preview runs the IR
// body the generated base's thunk would call, with a `SizeChangeEvent` record bound to the
// handler's parameter.
struct PreviewSizeSlot {
    PreviewSession* session = nullptr;
    std::string handler_id;
    const std::vector<ir::Param>* params = nullptr;
    const std::vector<ir::Action>* actions = nullptr;
    bool can_run = false;
    std::string reason; // why not, when `can_run` is false
    // The observation itself. Declared last so the context pointer (`this`) is stable.
    std::optional<tessera::ui::layout::LayoutObservation> observation;
};

// One live `TextInput`/`TextArea` (issue #601): the engine's own edit controller and runtime, plus
// the `onChange` body. It outlives a rebuild (keyed by automation id) so the caret, the selection,
// the undo history and an IME composition survive the rebuild an `onChange` triggers. The context
// pointers handed to `Node::bind_event` are this record's address, so it never moves.
struct PreviewTextEdit {
    PreviewTextEdit(PreviewSession* owner, std::uint64_t id)
        : session(owner),
          automation_id(id),
          runtime(editor) {}
    PreviewSession* session = nullptr;
    std::uint64_t automation_id = 0;
    tessera::ui::text::EditController editor;
    tessera::ui::text::TextInputRuntime runtime;
    std::string handler_id; // the `onChange` handler, empty when the field has none
    std::size_t frame = 0;
    const std::vector<ir::Param>* params = nullptr;
    const std::vector<ir::Action>* actions = nullptr;
    bool can_run = false;
};

// Issue #1140 item 4: one live library-Form controller (matched by the Form instance node id), so
// typed values and `errors_visible_` persist across the rebuild a submit's `onSubmit` triggers,
// exactly as the generated member does. `forms::Form` is move-only, so a state is boxed: the
// session vector holds stable pointers and a rebuild moves the surviving controllers by pointer,
// never copying a model. Defined here, not nested in `PreviewSession`, so `scene_session.hpp`
// stays under the source-size limit; only tools/codegen includes this header.
struct PreviewFormState {
    PreviewFormState() = default;
    PreviewFormState(const PreviewFormState&) = delete;
    PreviewFormState& operator=(const PreviewFormState&) = delete;
    PreviewFormState(PreviewFormState&&) = delete;
    PreviewFormState& operator=(PreviewFormState&&) = delete;
    SceneFormBinding binding;
    std::optional<tessera::ui::forms::Form> controller;
    bool errors_visible = false;
    std::string report;
    tessera::ui::forms::SubmitResult last_submit;
    // The Field callee frames (`prop::value` etc.), refreshed per rebuild.
    std::vector<std::size_t> field_frames;
    std::size_t form_frame = static_cast<std::size_t>(-1); // the Form callee frame
    // What the generated binding keeps to react to a change (forms-bridge-v1.md section 10.4):
    // the last seen component-driven props and the last reported values and flags.
    bool live = false; // the first build is done; notifications run from here on
    std::int64_t reset_key_seen = 0;
    std::int64_t validate_key_seen = 0;
    std::vector<std::string> value_seen;      // per field, `formValue`
    std::vector<std::int64_t> trigger_seen;   // per field, `triggerKey`
    std::vector<std::string> notified;        // per field, the value `onValidate` last reported
    std::map<std::string, std::string> flags; // state callback -> the value last reported
    std::size_t submit_count = 0;
    bool submitted = false;
    bool stale = false; // the controller or component state changed since the tree was painted
    std::string focused_field; // the field holding focus; leaving it marks it touched
};

// One behavior instance per IR `behaviors` entry (ADR-064 item 7); `refresh` re-passes the args.
struct PreviewBehaviorSlot {
    std::string name; // the engine registry name
    ui::behavior::Instance instance;
    std::vector<ui::behavior::ArgValue> args;
    // Scene node of each target `ref::`, in manifest order; 0 means the ref did not resolve.
    std::vector<std::uint64_t> target_nodes;
    // IR handler id of each callback option, indexed by (arg id - 1); 0 means none.
    std::vector<std::string> handlers;
    // Owns string options (`ArgValue::text` is a view); boxed so a moved slot keeps them valid.
    std::vector<std::unique_ptr<std::string>> option_text;
};

// What `apply_overrides()` put on the live tree, so `restore_overrides()` can take it off. An
// override is an inline declaration, which `Node` keeps as a borrowed `string_view`: the names
// and values live in the session's `override_text_` (a deque, so growing it never moves a string
// a node points at), and `original` borrows the IR's own text for the value the override replaced.
struct PreviewAppliedOverride {
    std::uint64_t automation_id = 0;
    std::string_view property;
    bool had_original = false;
    // A typed original is restored by value (slice 7c: typed declarations own no text); a text
    // original borrows the IR's text.
    bool original_typed = false;
    // A text declaration borrows its name as well as its value, so a restored text original must
    // use its own name view: `property` points into the override text that is released right
    // after the restore.
    std::string_view original_name;
    std::string_view original;
    tessera::ui::style::PropertyId original_property = tessera::ui::style::PropertyId::Count;
    tessera::ui::style::ComputedValue original_value{};
};

// The dependency values an effect last started with, per effect index; `nullopt` until its
// first start. A changed dependency cancels the run in flight (async) or runs the previous
// run's cleanup and timers down before the new body (sync, ADR-104); `active` records that a
// sync run is live and still owes that cleanup.
struct PreviewEffectDeps {
    std::optional<std::vector<eval::Value>> values;
    bool active = false; // sync effects only: a run awaits its cleanup
};

// The state of a callback chain: the frame whose handler is running, and the one that called
// it. A standalone record (like the other `Preview*` slots) so the header stays under the size
// limit; `run_actions` threads a stack of these through `active_call_`.
struct PreviewCallContext {
    PreviewSession* session = nullptr;
    std::size_t frame = 0;
    PreviewCallContext* outer = nullptr;
};

} // namespace tessera::compiler::codegen::cli
