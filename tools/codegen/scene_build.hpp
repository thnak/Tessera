// SPDX-License-Identifier: MIT

#pragma once

#include "scene_form.hpp"
#include "scene_messages.hpp"
#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/ir/module.hpp"
#include "tessera/compiler/ir/source_span.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <utility>
#include <vector>

// IR -> live scene tree for the in-memory preview (issue #166). The evaluator (src/compiler/eval)
// supplies expression values; this file applies them to the same `ui::Node` surface generated C++
// uses (`set_element_kind`, `set_automation_id`, `set_inline_style`, `set_paint_data`,
// `add_child`), so a preview tree is the tree a native build would have built for the same IR, not
// a second model of it. Style and layout are separate steps (`scene_layout.hpp`), because they
// operate on the tree this produces and can be re-run without rebuilding it.
//
// Not covered by this slice, and reported as an unsupported construct instead of guessed at:
// `CustomElement` nodes and virtual collections. A user component instance is built (issue #594)
// when the caller passes the module that holds its callee. The corpus in
// `scripts/ci/scene_snapshot_parity.py` stays inside what is implemented; the omission is recorded
// in docs/design/compiler-wasm.md section 7.1.
namespace tessera::compiler::codegen::cli {

class PreviewHost;

// The state of every component instance, keyed by its instance path (`/node::3/node::9#2`: the
// instance nodes from the root, plus the loop item indices). A session owns one across rebuilds so
// an instance keeps its state cells when the tree is rebuilt, the way a generated instance does.
using InstanceScopes = std::map<std::string, eval::Scope>;

// One component frame of a built scene: the root component (frame 0) or one instance. A handler
// runs against its frame's scope, and a `callProp` in it reaches the caller through `callbacks`.
struct SceneInstanceFrame {
    std::string key;     // empty for the root
    std::string node_id; // the instance node that built this frame
    const ir::Component* component = nullptr;
    std::size_t parent = 0;       // the caller's frame
    eval::Scope* scope = nullptr; // owned by the `InstanceScopes` (or the caller's scope for 0)
    // The caller's callbacks for this instance: the prop (event) name -> the caller's handler id.
    std::map<std::string, std::string> callbacks;
    // Issue #1196: for a callback whose handler reads the loop names of the list template the
    // instance sits in, the values those names had when the instance was built (name, value).
    // They are bound while the handler runs, because the loop scope is gone by then.
    std::map<std::string, std::vector<std::pair<std::string, eval::Value>>> callback_captures{};
};

// Scene-side limits, matching the harness's snapshot bounds so a preview tree can never be larger
// than the document that reports it.
inline constexpr std::size_t kMaxPreviewNodes = 4096;
inline constexpr std::size_t kMaxPreviewDepth = 32;

struct SceneBuildResult {
    // Non-empty when the tree could not be built. The caller discards the tree: a partially built
    // tree would be a snapshot of a program that does not exist.
    std::string error;
    std::size_t nodes = 0;
    // What the build charged against `SceneBuildLimits::max_total_work`, and whether that cap is
    // why `error` is set. The count is zero when no cap was given.
    std::size_t work = 0;
    bool work_spent = false;
    // One entry per built scene node that declares an IR event, in build order: the scene node's
    // automation id (`uiId`) and the IR handler id per event name. The scene graph stores a
    // type-erased C callback (`Node::bind_event`), so the mapping from a dispatched scene event
    // back to the IR handler it must run is the session's to install; this is the data it needs and
    // nothing more. Empty for a tree whose nodes declare no events.
    struct SceneEventHandler {
        std::uint64_t automation_id = 0;
        std::string event;   // the IR/schema event name (`onClick`, `onKeyDown`, ...)
        std::string handler; // the IR handler id: `handler::N`, `bind::name`, or a `form::` action
        std::size_t frame = 0; // the component frame the handler belongs to (0 is the root)
        // Issue #1199: the loop names the handler reads, with their values at build time (the item
        // and index the scene node was built for). Empty for a handler outside a list template. The
        // session binds them for the run, because the loop scope is gone by then -- the scene-event
        // counterpart of the callback captures #1196 stores on an instance frame.
        std::vector<std::pair<std::string, eval::Value>> captures;
    };
    std::vector<SceneEventHandler> handlers;
    // The library `Form` bindings of this build (issue #1140 item 4; `scene_form.hpp`): one
    // entry per `Form` instance that carries a `form::` button, with its Fields' seeds and
    // rules, and one entry per submit/reset button naming its owner. The session seeds a
    // controller per form from these and runs the action a button's `form::` id names.
    std::vector<SceneFormBinding> forms;
    std::vector<SceneFormArray> form_arrays;
    std::vector<SceneFormButton> form_buttons;
    // The IR source span of every built scene node, keyed by the scene node id the walk assigned
    // (issue #171's `source.patch` slice). This is a SIDE TABLE rather than a `ui::Node` field on
    // purpose: `ui::Node` is a public header with an enforced `kNodeSizeBudget` and a
    // `static_assert`, and a span is a design-time fact that only the commit path reads. Growing
    // the node would cost every screen memory for a value no frame touches.
    //
    // Recorded here because this walk is the last place that still holds the `ir::Node`; after it
    // returns, the scene node is all that is left and it carries no span.
    struct SceneNodeSource {
        std::uint64_t node_id = 0;
        ir::SourceSpan span;
    };
    std::vector<SceneNodeSource> sources;
    // One entry per IR `ref` that resolved to a built scene node, in build order: the `ref::` id
    // and the scene node it names. A behavior attaches to the nodes its target refs resolved to
    // (behavior-hooks-v1.md section 8), so this is the table the preview session needs to build the
    // same `Targets` a generated base would. A ref whose target node was not built (a conditional
    // branch that did not take, a list that is empty) records nothing, and a behavior whose targets
    // are not all present attaches nothing -- the same rule the generated base follows.
    struct SceneRefTarget {
        std::string ref; // the IR `ref::` id
        std::uint64_t node_id = 0;
    };
    std::vector<SceneRefTarget> ref_targets;
    // One entry per built `TextInput`/`TextArea` that has an automation id (issue #601): the
    // session attaches an edit controller to each, so typed text reaches it. `controlled` is a
    // `value` prop (the scope owns the text and every rebuild re-syncs it); a `defaultValue` seeds
    // the controller once.
    struct SceneTextField {
        std::uint64_t automation_id = 0;
        bool multiline = false;
        bool controlled = false;
        // The `secure` flag as this build evaluated it, and the value the field starts from. The
        // node paints the value masked when secure, so the session cannot read it back from there.
        bool secure = false;
        std::string value;
    };
    std::vector<SceneTextField> text_fields;
    // The component frames of this build, root first. Pointers inside refer to the scopes the build
    // was given, so they are valid for as long as those scopes are.
    std::vector<SceneInstanceFrame> frames;
    // Storage for strings the build produced (a dynamic `className`, a numeric inline-style value):
    // `ui::Node` borrows its metadata and inline declarations, so these must live as long as the
    // tree does. A deque keeps addresses stable while it grows and when it is moved.
    std::deque<std::string> strings;
};

// Builds the tree of `component` under `root`. `root` is the window content node: it is given the
// viewport size as inline style (the way `AppHost` sizes it) and the component's `root` node
// becomes its child, exactly as a generated base's `build()` attaches its tree to the parent it is
// given.
//
// State and animated cells are evaluated from their initializers into `scope` first, so every node
// expression reads the values the component starts with. The same `scope` is what a later action
// would mutate, which is what makes this the evaluator's path rather than a static reading of the
// IR.
//
// **Lifetime:** `ui::Node` borrows its element metadata strings (`set_element_kind`,
// `set_element_id`, `set_class_name`, `set_role`, `set_aria`, `set_inline_style`), and the ones
// this walk applies point into `component`'s strings. The IR module must therefore outlive the
// scene, as it does in every caller (a generated base's literals are static for the same reason).
//
// `pending` is the pending-UI session of the root component (ADR-067, docs/specs/pending-ui-v1.md
// section 10), or null for none. With one, a `Suspense` boundary builds its fallback while the
// session says it is in its fallback phase and its children otherwise, and `res::<name>.*` reads
// answer from the session's resources. A boundary owns no scene node (the generated base attaches
// whichever subtree is live), so none is built here either; without a session the children show.
//
// `messages` is the default-locale catalog a `message` read formats with (#1105); null shows the
// visible message id, as the runtime does for a missing key.
//
// `module` is where a user component instance (`NodeKind::Component`) finds its callee. Without it
// an instance is reported as unsupported, which is what a caller that has no project gets.
//
// What a Field instance's form controller says about it (`prop::value`/`error`/`errors`), by
// instance key. The walk applies it over the evaluated props, as the generated binding assigns
// them after `apply_props`.
using SceneFieldCells = std::map<std::string, eval::Scope>;

// `limits` is the sandbox's half of the build budgets (ADR-122 decision 3): the first node id
// (a host that mounts under a live node passes a base derived from it), and the node and depth
// ceilings. The defaults are the preview's own.
struct SceneBuildLimits {
    std::uint64_t first_node_id = 2; // 1 is the window content root the caller owns
    std::size_t max_nodes = kMaxPreviewNodes;
    std::size_t max_depth = kMaxPreviewDepth;
    // The evaluator budget a node, prop or child expression runs under (ADR-140 section 5). The
    // defaults are the interpreted-unit contract; the builder resets the step counter for each
    // top-level expression, so the budget bounds one expression, not the tree.
    std::size_t max_value_bytes = eval::Evaluator::kDefaultMaxValueBytes;
    std::size_t max_steps = eval::Evaluator::kDefaultMaxSteps;
    std::size_t max_depth_expr = eval::Evaluator::kDefaultMaxDepth;
    // The work of the whole build (eval::WorkMeter): state initializers and every node, prop, key
    // and condition expression together. Zero, the preview's default, sets no cap; a host that
    // builds source it did not write sets one, because the per-expression budget above multiplies
    // by the number of expressions (ADR-127).
    std::size_t max_total_work = 0;
    const SceneFieldCells* field_cells = nullptr; // null: no form controller has reported yet
    // The program around the tree (scene_host.hpp), or null. With one, an expression that cannot
    // be evaluated is reported to it and left empty instead of failing the build.
    PreviewHost* host = nullptr;
};

[[nodiscard]] SceneBuildResult build_scene(const ir::Component& component, ui::Node& root,
                                           eval::Scope& scope, const ir::IrModule* module = nullptr,
                                           InstanceScopes* instances = nullptr,
                                           eval::PendingSession* pending = nullptr,
                                           const PreviewMessages* messages = nullptr,
                                           const SceneBuildLimits& limits = {});

} // namespace tessera::compiler::codegen::cli
