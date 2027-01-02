// SPDX-License-Identifier: MIT

#pragma once

// The private state of AppHost, shared by the two translation units that implement it: the frame
// loop (host.cpp) and the embedded theme asset (host_theme.cpp). Not installed; only src/app
// includes it.

#include "adaptive_quality.hpp"
#include "layout_input_reuse.hpp"
#include "memo_style_provider.hpp"
#include "quality_stage.hpp"
#include "safe_area_state.hpp"
#include "static_selection_bridge.hpp"
#include "tessera/app/context_menu.hpp"
#include "tessera/app/host.hpp"
#include "tessera/app/window_chrome.hpp"
#include "tessera/hal/clipboard.hpp"
#include "tessera/hal/window_cutout_fold.hpp"
#include "tessera/rendering/damage.hpp"
#include "tessera/ui/dormancy.hpp"
#include "tessera/ui/layout/apply_layout.hpp"
#include "tessera/ui/layout/layout_scheduler.hpp"
#include "tessera/ui/layout/layout_settle.hpp"
#include "tessera/ui/scene_style/scene_style_provider.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace tessera::app {

namespace detail {

// The physical extent of a logical size at a DPI scale: the damage target's rectangle. Shared by
// the constructor and by a size change, so a target and a viewport cannot round differently.
[[nodiscard]] rendering::rhi::Extent2D extent_for(float width, float height, float dpi_scale);

// Marks every node of `node`'s subtree: what a new style generation or a viewport change implies.
// One implementation, shared by the cascade rebuild (host.cpp) and the media half of a resize
// (host_viewport.cpp, issue #436).
void mark_subtree(ui::Node& node, ui::Dirty dirty);

} // namespace detail

// The media context of a window `width` x `height` at `dpi_scale` (issue #436): the logical client
// area as the viewport, the DPI scale as CSS dpi (96 dpi at scale 1), and `appearance` folded in by
// the one HAL-to-CSS mapping. Both constructors and every size change go through it, so the
// derivation exists once (`host_viewport.cpp`).
[[nodiscard]] ui::style::MediaContext
window_media_context(float width, float height, float dpi_scale,
                     const hal::AppearancePreference& appearance) noexcept;

// The appearance the first cascade resolves with: `config.appearance` plus an explicit
// `config.reduced_motion` (#1316), so `@media` and `useReducedMotion()` agree from frame one.
[[nodiscard]] hal::AppearancePreference startup_appearance(const HostConfig& config) noexcept;

struct AppHost::Impl {
    Impl(ui::Node& root, ui::style::CompiledStyleSheet sheet, runtime::RuntimeLoop& loop,
         HostConfig config);

    void apply_root_size();
    // One window-rectangle change, whoever reported it: the driver's `resize()` and a
    // `set_window_metrics()` that names a different extent both land here (issue #436).
    void apply_size(float width, float height, float dpi_scale);
    // The media half of `apply_size()`: moves `media_context` and re-resolves the cascade only when
    // a `@media` answer can actually change. A resize that crosses no breakpoint marks `dirty_mask`
    // and stops there.
    void apply_viewport(ui::Dirty dirty_mask);
    // The fold half of the media context (ADR-074): `device-posture` and the viewport-segment
    // counts come from the window's `FoldInfo`. Re-resolves the cascade only when one of those
    // answers moved, and never reads the hinge angle, so a slow fold costs nothing here.
    void apply_fold(const hal::FoldInfo& fold);
    // The `env()` half of a metrics snapshot (ADR-074): builds the standard variables from the
    // snapshot and the current window size, and re-resolves the cascade only when a variable a
    // sheet reads has a new value (`PreparedStyleSheet::environment_answer_can_change`).
    void apply_environment(const hal::WindowMetrics& metrics);
    [[nodiscard]] bool
    environment_answer_can_change(const ui::style::StyleEnvironment& before,
                                  const ui::style::StyleEnvironment& after) const;
    [[nodiscard]] bool media_answer_can_change(const ui::style::MediaContext& before,
                                               const ui::style::MediaContext& after) const;
    void rebuild_style_tree();
    // Brings the selector tree up to date for one restyle. Returns true when the previous
    // generation was kept and only the Style-dirty subtrees were invalidated (issue #711): the
    // shape is unchanged and no selector reads a sibling. Otherwise it rebuilds the tree.
    [[nodiscard]] bool prepare_style_tree();
    // True once a restyle has resolved every node of the current tree, so its memo can be reused.
    bool style_tree_populated = false;
    // A window resize rewrote the root's size in place and the selector tree is kept: the next
    // `prepare_style_tree` restyles the root node alone (see `apply_size`).
    bool root_restyle_pending_ = false;
    // Nodes marked `Dirty::Style` since the last restyle of this frame (style_mark_log.hpp). A
    // later round of the same frame restyles these instead of every Style-dirty node, because the
    // flag stays set until `end_frame` and the earlier round already restyled that part.
    // `style_marks_valid_` is true once a round has consumed the dirt and the log is recording.
    std::vector<const ui::Node*> style_marks_;
    bool style_marks_valid_ = false;
    // True while `layout_frame` has the log installed.
    bool style_marks_active_ = false;
    // Set by `prepare_style_tree`: the scene's shape moved since the selector tree was captured, so
    // the layout input, the retained layout and the bridges are behind even when the tree itself
    // was brought up to date by a reconcile.
    bool style_shape_changed = true;
    void rebuild_cascade();
    // Rebuilds the cascade and style tree, drops the paint cache and marks `dirty` on the subtree.
    void apply_style_generation(ui::Dirty dirty_mask);
    // Runs the rebuild a pre-first-frame change deferred. Every reader of `sheet`, `tree` or
    // `provider` outside a frame calls it.
    void ensure_cascade();
    bool cascade_stale = false;
    bool frames_started = false;
    // `incremental` is false when the selector tree was rebuilt, which also rebuilds the whole
    // layout input (see layout_input_reuse.hpp).
    void run_layout_pass(ui::paint::StyleProvider& styles, bool incremental);
    // Called from `end_frame` before the dirty flags are cleared: a frame that left dirt the layout
    // input never saw makes the next pass rebuild it whole.
    void note_frame_end();
    // The one restyle-and-layout sequence a frame and the settle loop share (issue #693 decision
    // 1): rebuild the selector tree, drop the paint cache, run style and layout, sync the scene
    // style and sample the animations that started. A settle round that only re-laid-out would
    // paint a stale style generation or replay a stale paint cache.
    void restyle_and_layout(ui::frame::FrameTick& tick, ui::paint::SceneStyleSyncResult& sync,
                            bool& style_rebuilt);
    // Publishes the layout the pass just applied and runs the settle loop (ADR-041, issue #693).
    // Called right after `run_layout_pass` in every path that lays out.
    void settle_layout();
    // Publishes the committed layout unless the read model already holds it: a publish copies every
    // box of the scene, and a frame whose restyle the gate proved layout-neutral (a hover) ran no
    // layout, so its boxes are the ones already published. The generation then stays put, which is
    // what "equal generations mean equal layout" promises.
    void publish_layout();
    // The frame's layout: restyle and layout when `geometry_work`, then the virtual-list sync
    // rounds that realize rows from the committed layout (issue #1218).
    void layout_frame(HostFrame& frame, bool geometry_work);
    // Wires the settle loop's hooks and round budget (host_settle.cpp).
    void init_settle();
    // ADR-139 presence host glue (host_presence.cpp): configures a newly installed scheduler's
    // caps/query/diagnostic sink, runs the post-style presence settle rounds, and moves focus out
    // of a newly exiting subtree. Split out of host.cpp, which is at its line budget.
    void configure_presence(ui::UpdateScheduler* scheduler);
    void settle_presence(HostFrame& frame);
    // Position (FLIP) layout animation (element-transitions-v1.md section 3.7): after the frame's
    // final layout round, a node with `layout-animation: position` whose origin moved slides from
    // where it was drawn. A frame that ran no restyle/layout round skips it (host_presence.cpp).
    void observe_layout_motion();
    // Size animation (section 3.7): the frame's layout, presence rounds and motion round. A real
    // round while a size tween runs is natural (pins suspended) so the observer reads true sizes;
    // the motion round then steps the tweens and lays out again at the tweened sizes.
    void layout_frame_with_motion(HostFrame& frame, bool geometry_work, double dt);
    void suspend_layout_motion();
    bool layout_motion_round(HostFrame& frame, double dt);
    bool motion_suspended = false;
    bool motion_round_ran = false; // the last frame's motion round laid out
    void focus_out_of_exiting();
    // The settle loop's relayout hook: everything `restyle_and_layout` does, plus the publish.
    static void settle_relayout(void* context);
    static void settle_wake(void* context);
    // The layout-unchanged gate (issue #735, slice A). True when this frame's restyle provably kept
    // every layout input, so the layout pass can reuse the previous result instead of rebuilding
    // the layout input and hashing the tree. See `layout_gate` for why it declined.
    //
    // `incremental` is `prepare_style_tree()`'s answer: false means the selector tree was rebuilt
    // from scratch, so there is no record of which nodes were restyled and the gate cannot prove
    // anything. It declines in that case rather than treating "no restyled nodes" as "no change".
    [[nodiscard]] bool layout_unchanged(bool incremental);
    // The two halves of AppHost::verify_incremental() (host_verify.cpp, host_layout_gate.cpp): each
    // returns false and sets `why` on the first difference between the incremental result and one
    // computed from scratch.
    [[nodiscard]] bool verify_style(std::string& why);
    [[nodiscard]] bool verify_layout(std::string& why);
    [[nodiscard]] bool verify_scene(std::string& why);
    // True when a scoped style sync is sound even though layout runs: the selector tree was updated
    // in place for an unchanged scene shape, no selector reads outside its subtree, and the
    // viewport and safe area are the ones the last layout used. A node outside the restyled roots
    // then kept its style, so only its box size can still owe the sync work (`resized_nodes`).
    // Call it BEFORE `run_layout_pass`, which overwrites the viewport it compares against.
    [[nodiscard]] bool scoped_sync_allowed(bool incremental) const;
    // Why the last `layout_unchanged()` declined, for the probe and for tests. `None` means it
    // accepted.
    enum class LayoutGate : std::uint8_t {
        None,
        NoPreviousLayout, // nothing to reuse yet
        LayoutDirt,       // a node carries Dirty::Layout
        ShapeChanged,     // the scene's structure epoch moved
        ViewportChanged,  // window rectangle or DPI scale moved
        SafeAreaChanged,  // the resolved insets moved
        StyleMoved,       // the restyle changed a layout-affecting longhand
        NotSubtreeLocal,  // the sheet has selectors that read outside the subtree
        TreeRebuilt,      // the selector tree was rebuilt, so no restyle record exists
        // The sheet uses container-query length units. Their input is the published container
        // size, which no computed-style digest sees, so the gate cannot prove the boxes are
        // unchanged without rebuilding the input and hashing it.
        ContainerUnits,
    };
    LayoutGate layout_gate = LayoutGate::NoPreviousLayout;
    // Frames whose layout pass the gate skipped (issue #735, slice A). `layout_runs()` counts real
    // passes, so this is the difference between "style work happened" and "layout ran".
    std::size_t layout_gate_hits = 0;
    // The layout inputs the gate compares against: the viewport the last pass used and the
    // safe-area snapshot it resolved. Both are layout inputs no computed style carries.
    ui::layout::LayoutViewport gated_viewport;
    hal::WindowMetrics gated_metrics;
    bool gated_metrics_valid = false;
    // The window minus the safe-area insets, and the root's text direction, for overlay placement.
    [[nodiscard]] rendering::rhi::Rect overlay_viewport() const;
    [[nodiscard]] bool root_is_rtl() const;
    // What lands at the start of a frame, before anything reads the tree: overlay opens and
    // closes, then the route (host_back.cpp).
    void enter_frame_boundary();
    // Resolves one BackRequested (host_back.cpp); always consumes it.
    bool handle_back_request();
    // Scrolls a focused TextInput/TextArea into view while the keyboard grows (issue #301); a
    // no-op when nothing relevant is focused or the pending reveal is over (host_scroll.cpp).
    void reveal_focused_text_field();
    void register_embedded_stylesheets(std::span<const ui::style::EmbeddedStylesheet> sheets);
    void register_static_stylesheets(std::span<const ui::style::StaticStylesheet> sheets);
    void register_embedded_theme(std::span<const std::uint8_t> bytes);
    bool reload_theme_asset(std::string_view json);

    // The adaptive-quality stage's callbacks. Static members rather than file-local functions
    // because `Impl` is a private nested type, so a free function cannot name it; defined inline
    // here because they are three-line accessors and host.cpp is already at its size budget.
    static bool scene_has_blurred_shadow_callback(const void* context) noexcept;
    static bool non_essential_animations_callback(const void* context) noexcept;
    static void set_reduce_effects_callback(void* context, bool reduced);
    static void set_animations_paused_callback(void* context, bool paused);

    ui::Node& root;
    SafeAreaState safe_area;
    // Created by AppHost::overlays(); destroyed before the scene root it borrows.
    std::unique_ptr<ui::OverlayHost> overlay_host;
    // The default text context menu (issue #1327), created on the first surviving request.
    std::unique_ptr<DefaultContextMenu> context_menu;
    // The borrowed window clipboard the context menu reads through; null disables it.
    hal::Clipboard* clipboard = nullptr;
    // The window's focus manager, lent to the overlay host (OverlayFocus::Content); may be null.
    ui::FocusManager* focus_manager = nullptr;
    // Set when the keyboard inset target grows (issue #301), cleared after the reveal runs once
    // the inset animation has settled; `reveal_focused_text_field()` owns the scroll.
    bool keyboard_reveal_pending_ = false;
    // An Escape press the overlays consumed; its release is swallowed too.
    bool escape_swallowed = false;
    // Escape arrives through the router's default action instead of the input filter.
    bool escape_routed = false;
    BackHandler back_handler = nullptr;
    void* back_handler_user = nullptr;
    BackHandler forward_handler = nullptr;
    void* forward_handler_user = nullptr;
    BackDispatch last_back = BackDispatch::None;
    std::size_t unhandled_backs = 0;
    // The constructor sheet, kept so registration can rebuild the cascade; `sheet` is the active
    // one.
    // The constructor sheet, kept so registration can rebuild the cascade; `sheet` is the active
    // one. When the caller supplied the re-resolvable prepared form (issue #187), `base_prepared`
    // holds it and every rebuild re-resolves it against the current media context; a caller that
    // supplied a compiled sheet leaves it null and a color-scheme change cannot re-resolve.
    ui::style::CompiledStyleSheet base_sheet;
    std::optional<ui::style::PreparedStyleSheet> base_prepared;
    ui::style::Origin base_origin = ui::style::Origin::Author;
    ui::style::CompiledStyleSheet sheet;
    // The embedded sheets as loaded at registration, so a theme switch can rebuild the cascade
    // without the caller re-registering them.
    std::vector<ui::style::PreparedStyleSheet> embedded_sheets;
    // The installed theme asset (the built-in `default` until a project blob is registered) and the
    // theme currently injected.
    ui::style::ThemeAsset theme_asset;
    std::string active_theme_id = std::string(ui::style::kDefaultThemeId);
    runtime::RuntimeLoop& loop;
    HostConfig config;
    ui::ScrollPhysicsProfile scroll_physics = ui::kDefaultScrollPhysics;

    std::unique_ptr<ui::style::SceneStyleTree> tree;
    // Sheets attached to subtrees (ADR-141 section 2). The tree is rebuilt whenever the scene's
    // shape changes, so the host owns the list and re-installs it on every rebuild.
    struct StyleAttachment {
        ui::Node* root = nullptr;
        std::shared_ptr<const ui::style::CompiledStyleSheet> sheet;
        ui::style::AttachmentKind kind = ui::style::AttachmentKind::Scoped;
    };
    std::vector<StyleAttachment> attachments;
    std::unique_ptr<ui::paint::SceneStyleProvider> provider;
    // The provider object behind `provider`, republished on every creation/replacement
    // (constructor, rebuild_style_tree, and the born-parked double rebuild). Borrowers that
    // outlive a rebuild -- the static-selection bridge -- take the ADDRESS of this slot, whose
    // storage is stable for the Impl's lifetime, and re-read the value per use; a captured
    // provider pointer dangles at the first rebuild.
    ui::paint::StyleProvider* provider_view = nullptr;
    // Static-text selection (issue #1326 slice 2): the bridge lent to the attached router, and
    // the clipboard it copies through: the borrowed window/platform clipboard when one is set,
    // else the deterministic unsupported fallback owned here. The bridge is cleared before either
    // dies.
    hal::Clipboard* selection_clipboard = nullptr;
    hal::UnsupportedClipboard fallback_clipboard;
    ui::StaticSelectionBridge selection_bridge{};
    // The borrowed paint metrics the selection bridge hit-tests with (slice T4): the window
    // driver lends its text stack's `FontPaintTextMetrics` - the same source paint lays text
    // out with - through `AppHost::set_selection_metrics`, so caret geometry follows the painted
    // face instead of the deterministic stub. The bridge takes the ADDRESS of this slot (like
    // `provider_view` above) and re-reads it per use, so lending, clearing and replacing the
    // source needs no bridge rebuild.
    //
    // Lifetime: borrowed, not owned. The slot is non-null exactly while the lender lives: the
    // window driver clears it (`set_selection_metrics(nullptr)`) before it releases the text
    // stack - in `WindowHost::Impl::release_presentation` and at group teardown - and
    // re-lends the replacement stack after every presentation recreation, so a device-loss
    // rebuild repoints the bridge at the NEW face rather than the freed one. A null slot keeps
    // the deterministic stub, byte-identical to the pre-T4 behaviour, which is what headless
    // hosts (tests, frame capture) that lend nothing get.
    const ui::paint::PaintTextMetricsSource* selection_metrics = nullptr;
    // One resolve per node per restyle, shared by layout input and the style sync (#711).
    MemoStyleProvider restyle_memo;
    ui::layout::LayoutEngine engine;
    ui::layout::LayoutScheduler layout_scheduler{engine};
    // `content-visibility` (ADR-087): parks and wakes subtrees against the committed layout.
    ui::frame::Dormancy dormancy;
    // The scroll epoch the last dormancy walk saw: a frame with no style, layout or child change
    // and no scroll since then cannot move a box into or out of a scrollport.
    std::uint64_t dormancy_scroll_epoch = 0;
    ui::DirtyPass dirty;
    ui::layout::DamageTracker tracker;
    std::unique_ptr<rendering::DamageAccumulator> damage;
    ui::animation::AnimationRuntime animations;
    // View transitions (element-transitions-v1, issue #1811): the host owns the controller and
    // splits its update across the frame boundary so the style/layout pass lands in between the
    // old and new shared captures (host_view_transition.cpp).
    ui::animation::ViewTransitionController view_transition;
    double view_transition_time = 0.0;
    bool view_transition_began_ = false;
    bool view_transition_draw_ = false;
    bool view_transition_visible_ = true;
    bool view_transition_has_pointer_ = false;
    float view_transition_pointer_x_ = 0.0f;
    float view_transition_pointer_y_ = 0.0f;
    void update_view_transition_environment();
    bool begin_view_transition_phase(double dt);
    void commit_view_transition_phase(HostFrame& frame);
    bool theme_restyle_pending_ = false; // `set_theme` on a running host, applied by the frame
    static void capture_shared_thunk(void* context, ui::animation::SharedElementSnapshot& out);
    static void shared_diag_thunk(void* context, std::string_view code, std::string_view name);
    static void skip_diag_thunk(void* context, ui::animation::ViewTransitionSkipReason reason,
                                std::uint64_t bytes, std::uint64_t limit);
    std::unique_ptr<ui::frame::FramePipeline> pipeline;
    ui::UpdateScheduler* scheduler = nullptr;
    bool reduced_motion = false;
    // Scroll motion and the scrollbar's show / hold / fade (host_scroll.cpp). The walk that steps
    // them runs only while something is moving or the scroll activity epoch moved since the last
    // one; the hold is a timer wake, so a thumb in its hold lets the loop park.
    std::uint64_t scroll_activity_seen = ~std::uint64_t{0};
    bool scroll_active = false;
    // A thumb in its hold changes nothing until the hold ends or the epoch moves, so frames in
    // between skip the walk and bank their time in `scroll_skipped_dt`, which the next walk adds
    // to its step so the hold still counts down in real time.
    bool scroll_hold_only = false;
    double scroll_hold_deadline = 0.0;
    double scroll_skipped_dt = 0.0;
    std::optional<runtime::TimerId> hold_timer;
    std::vector<ui::Node*> scroll_nodes; // the registry's snapshot, reused every walk
    // Whether the last restyle patched the selector tree (its restyled sets are then exact) and did
    // not rebuild it; the dormancy walk prunes only on exact sets.
    bool last_restyle_incremental = false;
    std::uint64_t restyle_count = 0;         // restyle rounds run
    std::uint64_t motion_restyle_seen = 0;   // the count at the last layout motion pass
    std::uint64_t dormancy_restyle_seen = 0; // the count at the last dormancy pass
    void step_scroll(double dt);
    // The OS appearance snapshot in force (issue #187) and the media context it produces. The
    // stylesheet's `@media (prefers-color-scheme/...)` rules resolved against `media_context`; a
    // color-scheme change rebuilds the cascade through `apply_style_generation`, the same path a
    // theme switch takes, so the stylesheet never grows a second "theme changed" mechanism.
    hal::AppearancePreference appearance{};
    ui::style::MediaContext media_context;
    // The fold the context was last built from, kept so a resize (which rebuilds the context from
    // the rectangle) carries the fold answers over instead of resetting them.
    hal::FoldInfo window_fold;
    // What `env()` reads; null until the first metrics snapshot. `rebuild_cascade` hands it to
    // every sheet it builds, so a restyle never loses it.
    std::shared_ptr<const ui::style::StyleEnvironment> style_environment;
    // Cascade generations: 1 after construction, +1 for every rebuild of the resolved cascade
    // (`rebuild_cascade`). It is how "a resize that crosses no breakpoint does not rebuild the
    // cascade" is asserted in a test instead of inferred from a picture (issue #436).
    std::uint64_t cascade_generation = 0;
    std::size_t rejected_stylesheet_count = 0;
    std::size_t rejected_theme_count = 0;

    // The layout input tree, retained so a pass rewrites it in place instead of reallocating every
    // container's children vector (issue #701); see `fill_layout_input`.
    ui::layout::LayoutInput layout_input;
    LayoutInputReuse input_reuse;
    ui::layout::LayoutApplyResult last_applied;
    bool observations_served = false; // this frame settled observations without layout work
    // `AppHost::set_post_layout_hook`: run once per frame that did geometry work, after layout.
    std::pair<AppHost::PostLayoutHook, void*> post_layout_hook{};
    // The layout run count and device scale the read model was last published for.
    std::size_t published_layout_runs = static_cast<std::size_t>(-1);
    float published_dpi_scale = 0.0f;
    // Whether the last restyle-and-layout pass kept every box (the gate hit on an incremental
    // tree), which lets the dormancy pass visit only the restyled nodes.
    bool last_pass_layout_stable = false;
    // What the last apply wrote into, so the next one can write only the boxes that changed: the
    // scene root, the scene structure epoch and the result lineage (`LayoutResult::token`).
    const ui::Node* applied_root = nullptr;
    std::uint64_t applied_epoch = 0;
    std::uint64_t applied_token = 0;
    ui::layout::StructureCoverScratch cover_scratch;
    // The topmost nodes whose box size changed in the last layout pass, and the scoped sync's root
    // list (restyled roots plus those). Kept as members so a steady frame reuses their capacity.
    std::vector<const ui::Node*> resized_nodes;
    std::vector<const ui::Node*> sync_roots;
    std::vector<const ui::Node*> paint_roots; // restyled subtrees whose paint records must go
    // The ADR-041 settle loop (issue #693): the layout read model, the container-query tracker and
    // the app observations, in one shared component the Studio canvas session also uses. It costs
    // one boolean test per frame when the sheet has no `@container` and nothing observes.
    ui::layout::LayoutSettle settle;
    // The `useBreakpoint()`/`useTheme()` consumers (issue #692). The host pushes the current class
    // after every size change; a component that reads no environment value registers nothing, so
    // the set stays empty and a push is one loop over zero entries.
    ui::responsive::EnvironmentSet environment;
    // The scheduler's set, which the generated components join; every push goes to both.
    std::shared_ptr<ui::responsive::EnvironmentSet> scheduled;
    void bind_environment(AppHost& host, ui::UpdateScheduler* next);
    void push_environment(std::string_view provider, std::string_view value);
    void push_media();
    // The class last pushed, so a resize inside one class does not walk the set at all.
    ui::responsive::SizeClass pushed_size_class = ui::responsive::SizeClass::Compact;
    // Pushes the current size class to every `useBreakpoint()` consumer (host_environment.cpp).
    void push_size_class();
    // `useReducedMotion()` (#1316): the flag the consumers last saw, so an unchanged value walks
    // nothing. `set_reduced_motion_flag` is the one writer of the media context's field.
    bool pushed_reduced_motion = false;
    void set_reduced_motion_flag(bool reduced);
    ui::frame::FrameRender last_render;
    // Production stage timing (Phase 1, docs/design/perf-diagnostics-wiring.md): the style and
    // layout halves of the last `begin_frame`, split at the layout pass so a restyle's cost is
    // attributable instead of buried in one geometry number. Written by `begin_frame`; read by
    // `record_frame_diagnostics`. Both are 0 with a ManualClock that never advanced.
    double last_style_ms = 0.0;
    double last_layout_ms = 0.0;
    // The paint half stamped by `paint()` / `paint_scene()` (the two shipped paint paths), folded
    // into the sample `end_frame` records. Reset by the record, so a frame that never painted
    // reports 0 rather than the previous frame's paint.
    double last_paint_ms = 0.0;
    // Render-driver stages stamped by `observe_render_stages()` (issue #1855) for the frame
    // `end_frame()` records; begin_frame and the record reset them so an unpainted or skipped frame
    // reports 0. Record covers command-list creation and command recording outside the host paint
    // pass (paint is timed separately as `last_paint_ms`); submit is the asynchronous RHI submit
    // call on the UI thread.
    double last_record_ms = 0.0;
    double last_submit_ms = 0.0;
    // The opt-in allocation hook (Phase 1): a cumulative count a counting-operator-new binary
    // exports, read once per recorded frame and differenced against `allocations_reported_`.
    // Null leaves `allocations` at 0, which is the production default: no binary installs one.
    std::size_t (*allocation_counter_)(void*) noexcept = nullptr;
    void* allocation_counter_user_ = nullptr;
    std::size_t allocations_reported_ = 0;
    // The complete diagnostics sample for the frame `begin_frame` just ran, recorded into
    // `frame_diagnostics` at `end_frame` (the unit tests drive begin->paint->end). The paint half
    // is stamped by `paint()` before the record, so the ordering is begin_frame -> paint ->
    // end_frame, which is the order every shipped driver uses.
    void record_frame_diagnostics();
    // Adaptive quality (docs/design/performance.md section 6): the deterministic controller is fed
    // one measured frame time per presented frame by observe_frame_time_ms(); the diagnostics
    // object keeps its latest decision and counts changes. Both are per host (not per pipeline), so
    // the quality ladder survives an AppHost::resize(), which only re-creates the pipeline. The
    // ladder itself, its recording and its application rules live in detail::QualityStage.
    detail::QualityStage quality;
    runtime::FrameDiagnostics frame_diagnostics;
    // One-shot full-repaint request from request_full_repaint(). It is applied after the pipeline's
    // tick (which clears the accumulator), so it survives the tick it was requested before.
    bool full_repaint_pending = false;
    // The regions of planned frames that never painted (carry_unpainted, ADR-083 follow-up 10),
    // re-added with the latch above. Fixed storage: a busy slot must not allocate; more regions
    // than fit latch the full repaint instead.
    std::array<rendering::rhi::Scissor, 16> carried_damage{};
    std::size_t carried_count = 0;
    // Applies and clears both latches (host_repaint.cpp).
    void apply_repaint_latches();
    // The canvas colour the last restyle left (ui::paint::canvas_background). The strip it covers
    // is outside every dirty node's damage, so a change latches a full redraw.
    std::optional<rendering::rhi::Color> canvas_color;
    std::uint64_t canvas_image_key = 0; // the root view's background image, likewise
    // The framework title bar (host_chrome.cpp); last member, so it leaves the scene first.
    std::unique_ptr<WindowChrome> chrome;
    // Mirrors a metrics snapshot into the bar (maximize glyph, hot control, focus dimming).
    void apply_chrome_metrics(const hal::WindowMetrics& metrics);
};

} // namespace tessera::app
