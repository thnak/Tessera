// SPDX-License-Identifier: MIT

// `GenUi`: a native component that renders TSX source text the model wrote, in process, with no
// C++ compile (ADR-122, issue #1566). The component owns a sandbox from the generative-UI spike
// (`tools/poc/genui_spike/`, docs/design/genui-spike.md): the source is parsed, analysed, lowered
// and evaluated into the same scene tree generated C++ would have built, then mounted under a
// stable host node so the app's layout, paint and input see it.
//
// **Trust.** The profile is chosen when the component is created and never widens. `Untrusted` is
// the default: the source may import only the built-in modules and the compiled-component registry
// (`packages/tessera-ui`), no external URL, no ambient service; its budget is clamped to the
// profile ceiling by the sandbox, so a host cannot widen it. A rejected source is a diagnostic and
// the previous tree stays.
//
// **Interaction.** A handler calls `onAction(name, payload)` (the interpreted-tier built-in of
// ADR-122 decision 4). The call is delivered to `Options::on_action` after the handler returns, so
// the host can change its own state or set a new source without re-entering the evaluator.
//
// **Accessibility.** A label is required. The host node is an accessible group with that name, and
// every successful update marks it a polite live region (the platform announces the new content
// where it supports live regions).
//
// **Not implemented in this slice.** Streaming with keyed reconcile (a partial tail that does not
// parse leaves the last good tree, but every complete `set_source` rebuilds), the sandbox-service
// brokerage, and `GenUiHost`'s dormancy/caches. `set_source` is the complete-source entry.
#pragma once

#include "tessera/compiler/eval/value.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::genui {

// The trust profile (ADR-140 section 6). Fixed for the component's lifetime; to change it, create
// a new component. The sandbox never widens a profile at run time.
enum class Profile : std::uint8_t {
    Untrusted = 0, // model output: registry allow list, strict budgets, no ambient authority
    Trusted = 1    // the app's own TSX: staged package sources, loose budgets, still bounded
};

// The hard limits of the sandbox (ADR-122 decision 3). The profile's ceiling clamps every field, so
// a host can narrow a budget but never widen it. Zero means "no cap" for the fields whose spike
// counterpart says so; `SandboxLimits` in docs/design/genui-spike.md section 8 is the authority.
struct Limits {
    std::size_t max_source_bytes = 64 * 1024;
    std::size_t max_tokens = 20000;
    std::size_t max_nesting_depth = 64;
    std::size_t max_components = 16;
    std::size_t max_scene_nodes = 2048;
    std::size_t max_scene_depth = 32;
    std::size_t max_value_bytes = 64 * 1024;
    std::size_t max_handler_steps = 10000;
    std::size_t max_handler_depth = 128;
    // Evaluation work of one whole build, over every node (`GENUI_LIMIT_BUILD_STEPS`).
    std::size_t max_build_steps = 1'000'000;
    std::size_t max_effect_runs = 64;
    std::size_t max_unit_files = 16;
    std::size_t max_unit_graph_bytes = 256 * 1024;
    std::size_t max_stylesheet_bytes = 64 * 1024;
    // Wall time of one compile or one build, checked between stages by the injected clock. Zero
    // disables it, which is what every deterministic test without a clock uses.
    std::uint64_t max_stage_ns = 0;
};

// One reason a source produced no tree. `code` is stable (`GENUI_*`), `stage` names the pipeline
// stage and `detail` carries the front end or evaluator message the host can show the model.
struct Diagnostic {
    std::string code;
    std::string stage;
    std::string detail;
};

// A monotonic nanosecond clock the host injects. Null means "do not time"; nothing in the component
// reads a wall clock on its own, so a test with a fake clock is deterministic.
using Clock = std::function<std::uint64_t()>;

// One TSX file of the `tessera-ui` package, by its path inside the package (`Card.tsx`).
struct PackageFile {
    std::string path;
    std::string text;
};

class GenUi {
public:
    struct Options {
        Profile profile = Profile::Untrusted;
        Limits limits;
        // The `tessera-ui` sources a `Trusted` source may import. The component opens no file: a
        // host that wants the package loads it (off the UI thread) and passes the texts here.
        // Without them an import resolves through the compiled registry, as it always does for
        // `Untrusted`, which ignores this field.
        std::vector<PackageFile> package_sources;
        // The compiled components the source may instantiate. Empty means the profile's default:
        // the registry allow list for `Untrusted`, every registered component for `Trusted`.
        std::vector<std::string> allow_components;
        // The built-in modules the source may import.
        std::vector<std::string> modules = {"tessera", "react"};
        // The accessible name of the host group. Required: an empty label is a construction error.
        std::string label;
        // Where `onAction(name, payload)` lands (ADR-122 decision 4). Called on the UI thread from
        // `update()`/`set_source()`, never from inside the evaluator. The payload is the
        // interpreted value model (a number, string, bool, list or record).
        std::function<void(std::string_view name, const compiler::eval::Value& payload)> on_action;
        // Monotonic nanoseconds; see `Clock`.
        Clock clock;
        // Updates accepted per rolling second; 0 disables the rate cap. The limit is checked on
        // `set_source`, before compiling, so a model that retries cannot spin the sandbox.
        std::uint32_t max_updates_per_second = 0;
    };

    // Builds the component without a source. `options.label` must be non-empty; an empty label
    // leaves the component unbuilt and reports GENUI_LABEL on the first use (the diagnostic is
    // assertable instead of a crash, and the constructor stays noexcept-free).
    explicit GenUi(Options options);
    // Destroying, or moving over, a mounted component takes its host node out of the scene and its
    // ticket off the scheduler. The scene may also go first: the component then counts as not
    // mounted, keeps its source and state, and may be built again. Both are allowed from inside
    // `Options::on_action`. The scheduler must outlive the attachment (or `detach_scheduler`).
    ~GenUi();
    GenUi(const GenUi&) = delete;
    GenUi& operator=(const GenUi&) = delete;
    GenUi(GenUi&&) noexcept;
    GenUi& operator=(GenUi&&) noexcept;

    // The generated id base, as the generated base's field of the same name (issue #295): a host
    // sets it before `build()` so the sandbox's node and automation ids are unique in the app. If
    // it is left zero, the component picks a private base.
    ui::NodeId node_id_base_ = 0;

    // --- the app's half of the mount ---------------------------------------------------------
    //
    // `build(parent)` adds one host node under `parent`; `mount()` is the no-op pair of the
    // generated component protocol, and `attach_scheduler` lets a handler's state change schedule
    // the update that rebuilds the sandbox tree on the app's next frame. A real app and
    // `TestApp::mount` drive all three.
    void build(ui::Node& parent);
    void mount() {}
    void attach_scheduler(ui::UpdateScheduler& scheduler);
    void detach_scheduler();

    // One scheduler tick: runs the handlers a click reached, rebuilds when the scope changed, and
    // delivers queued `onAction` calls to the host. Called by the attached ticket (and by a test
    // that drives the component without a scheduler).
    void update();

    // --- the source -------------------------------------------------------------------------

    // The complete source seen so far (an empty string clears the tree). False with `last_error()`
    // set when the source is rejected; the previous tree and state stay. An identical string is a
    // no-op. `source` may contain at most `Limits::max_source_bytes` bytes (checked before parse).
    bool set_source(std::string_view source);
    // Streaming entry: the same complete-source rule. The partial-tail rule (a tail that does not
    // parse leaves the last good tree) falls out of `set_source`; keyed reconcile is not in this
    // slice.
    bool set_source_streaming(std::string_view partial) {
        return set_source(partial);
    }
    // The source accepted by the last successful `set_source`.
    [[nodiscard]] const std::string& source() const;

    // --- observation ------------------------------------------------------------------------

    // The sandbox tree's host node, or null before `build()`. The subtree under it is replaced
    // whole on every successful update; the host node itself is stable.
    [[nodiscard]] ui::Node* tree() noexcept;
    [[nodiscard]] const ui::Node* tree() const noexcept;
    [[nodiscard]] ui::NodeId host_id() const noexcept;
    [[nodiscard]] bool built() const noexcept; // a source produced a tree
    [[nodiscard]] std::size_t revision() const noexcept;
    [[nodiscard]] const std::optional<Diagnostic>& last_error() const noexcept;

    // Runs the `onClick` handlers of the node with `automation_id` (the scripted-click entry the
    // sandbox tests use). The action a handler raises is queued; the host sees it at the next
    // `update()`. False when the id names no node with a click handler.
    bool press(std::uint64_t automation_id);

private:
    struct Impl;
    std::shared_ptr<Impl> impl_; // shared only with the callback frames that may outlive this
};

} // namespace tessera::genui
