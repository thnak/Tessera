// SPDX-License-Identifier: MIT
//
// `@starting-style` entry transitions (issue #1313): a grouping rule whose declarations join the
// starting style cascade only, and a node entering the rendered tree transitions from that starting
// style to its after-change style. Covers prepare/compile/blob/static round trips, cascade order,
// inheritance from the parent's after-change style, and the StyleBridge/FramePipeline path.

#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/animation_style.hpp"
#include "tessera/ui/animation/style_overlay.hpp"
#include "tessera/ui/frame_pipeline.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene_style/scene_style_provider.hpp"
#include "tessera/ui/style/query/media_query.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"
#include "tessera/ui/style/stylesheet/static_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/stylesheet_blob.hpp"

#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

using tessera::rendering::DamageAccumulator;
using tessera::rendering::DamageConfig;
using tessera::rendering::rhi::Extent2D;
using tessera::runtime::ManualClock;
using tessera::runtime::RuntimeLoop;
using tessera::ui::Dirty;
using tessera::ui::DirtyPass;
using tessera::ui::Node;
using tessera::ui::animation::AnimationRuntime;
using tessera::ui::animation::apply_animation_result;
using tessera::ui::animation::StyleBridgeResult;
using tessera::ui::frame::FramePipeline;
using tessera::ui::frame::FrameTick;
using tessera::ui::layout::DamageTracker;
using tessera::ui::paint::SceneStyleProvider;
using tessera::ui::style::ColorScheme;
using tessera::ui::style::compile_stylesheet;
using tessera::ui::style::CompiledStyleSheet;
using tessera::ui::style::ComputedStyle;
using tessera::ui::style::load_stylesheet_blob;
using tessera::ui::style::MediaContext;
using tessera::ui::style::Origin;
using tessera::ui::style::prepare_stylesheet;
using tessera::ui::style::PropertyRegistry;
using tessera::ui::style::SceneStyleTree;
using tessera::ui::style::serialize_stylesheet;
using tessera::ui::style::StaticStyleSheetView;
using tessera::ui::style::StyleDiagnosticKind;
using tessera::ui::style::StyleNode;

constexpr const char* kEntryCss = R"css(
.box { opacity: 1; transition: opacity 200ms linear; }
.box.dim { opacity: 0.25; }
@starting-style { .box { opacity: 0; } }
)css";

int failures = 0;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "starting_style: " << message << "\n";
        ++failures;
    }
    return condition;
}

bool near(float lhs, float rhs, float tolerance = 0.01f) {
    return std::abs(lhs - rhs) <= tolerance;
}

float number(const ComputedStyle& style, const char* property, bool& found) {
    const auto value = style.find(property);
    found = value != nullptr;
    return found ? std::stof(std::string(*value)) : -1.0f;
}

void attach(StyleNode& parent, StyleNode& child) {
    child.parent = &parent;
    parent.children().push_back(&child);
}

// A frame pipeline over a real cascade, assembled the way `transition_wiring_tests` does.
class Fixture {
public:
    explicit Fixture(const CompiledStyleSheet& sheet)
        : clock_(),
          loop_(clock_),
          damage_(DamageConfig{Extent2D{400, 400}, 8}),
          pipeline_(animations_, loop_, tracker_, damage_, dirty_),
          sheet_(&sheet) {
        root_.set_bounds({0.0f, 0.0f, 400.0f, 400.0f});
        refresh();
        clear_dirty();
    }

    void refresh() {
        tree_ = std::make_unique<SceneStyleTree>(root_);
        provider_ = std::make_unique<SceneStyleProvider>(*sheet_, *tree_);
    }

    FrameTick frame(double dt) {
        FrameTick tick = pipeline_.tick(root_, dt);
        pipeline_.sync_style(root_, *provider_, tick, true);
        (void)pipeline_.finish_frame(root_);
        return tick;
    }

    Node& add_box(const char* classes) {
        Node& box = root_.add_child(std::make_unique<Node>(2));
        box.set_class_name(classes);
        box.set_bounds({0.0f, 0.0f, 40.0f, 40.0f});
        refresh();
        clear_dirty();
        return box;
    }

    void set_classes(Node& node, const char* classes) {
        node.set_class_name(classes);
        node.mark_dirty(Dirty::Style);
        refresh();
    }

    void clear_dirty() {
        root_.clear_dirty(Dirty::All);
        for (const auto& child : root_.children()) {
            child->clear_dirty(Dirty::All);
        }
    }

    [[nodiscard]] Node& root() {
        return root_;
    }
    [[nodiscard]] FramePipeline& pipeline() {
        return pipeline_;
    }
    [[nodiscard]] AnimationRuntime& animations() {
        return animations_;
    }
    [[nodiscard]] ComputedStyle compute(const Node& node) {
        return provider_->compute(node);
    }

private:
    ManualClock clock_;
    RuntimeLoop loop_;
    DamageTracker tracker_;
    DamageAccumulator damage_;
    DirtyPass dirty_;
    Node root_{1};
    AnimationRuntime animations_;
    FramePipeline pipeline_;
    const CompiledStyleSheet* sheet_ = nullptr;
    std::unique_ptr<SceneStyleTree> tree_;
    std::unique_ptr<SceneStyleProvider> provider_;
};

void test_cascade_and_starting_style() {
    const CompiledStyleSheet compiled = compile_stylesheet(kEntryCss);
    expect(compiled.diagnostics().empty(), "the stylesheet compiles");
    if (!expect(compiled.has_starting_style(), "the compiled sheet reports starting-style rules") ||
        !expect(compiled.rules().size() == 3, "all three rules are resolved") ||
        !expect(!compiled.rules()[0].starting_style && !compiled.rules()[1].starting_style &&
                    compiled.rules()[2].starting_style,
                "only the @starting-style rule carries the flag")) {
        return;
    }
    StyleNode box;
    box.set_classes({"box"});
    const ComputedStyle after = compiled.compute(box, nullptr);
    const ComputedStyle starting = compiled.compute_starting(box, nullptr);
    bool found = false;
    expect(near(number(after, "opacity", found), 1.0f) && found,
           "the after-change style ignores @starting-style");
    expect(near(number(starting, "opacity", found), 0.0f) && found,
           "the starting style applies the @starting-style declaration");
    expect(compiled.matched_rules(box).size() == 1,
           "the inspector sees only the rules that apply to the after-change style");
    expect(after.find("opacity") != nullptr && starting.find("opacity") != nullptr &&
               *after.find("opacity") != *starting.find("opacity"),
           "the normal and starting styles differ");
}

void test_cascade_order_and_layers() {
    const CompiledStyleSheet starting_last =
        compile_stylesheet(".a { opacity: 1; } @starting-style { .a { opacity: 0; } }");
    const CompiledStyleSheet starting_first =
        compile_stylesheet("@starting-style { .a { opacity: 0; } } .a { opacity: 1; }");
    StyleNode a;
    a.set_classes({"a"});
    bool found = false;
    expect(near(number(starting_last.compute_starting(a, nullptr), "opacity", found), 0.0f) &&
               found,
           "a later @starting-style rule wins the starting cascade");
    expect(near(number(starting_first.compute_starting(a, nullptr), "opacity", found), 1.0f) &&
               found,
           "a later normal rule still wins inside the starting cascade");
    // An !important normal declaration outranks a non-important @starting-style one.
    const CompiledStyleSheet important =
        compile_stylesheet(".a { opacity: 1 !important; } @starting-style { .a { opacity: 0; } }");
    expect(near(number(important.compute_starting(a, nullptr), "opacity", found), 1.0f) && found,
           "!important applies in the starting cascade like any other rule");
    // A layer still orders the starting cascade.
    const CompiledStyleSheet layered = compile_stylesheet(
        "@layer base { .a { opacity: 1; } } @starting-style { .a { opacity: 0; } }");
    expect(near(number(layered.compute_starting(a, nullptr), "opacity", found), 0.0f) && found,
           "an unlayered @starting-style rule outranks a layered normal rule");
}

void test_inheritance_uses_the_parent_after_change_style() {
    const CompiledStyleSheet compiled = compile_stylesheet(
        ".p { color: red; } @starting-style { .p { color: blue; } } .c { color: inherit; }");
    StyleNode parent;
    parent.set_classes({"p"});
    StyleNode child;
    child.set_classes({"c"});
    attach(parent, child);
    const ComputedStyle parent_after = compiled.compute(parent, nullptr);
    const ComputedStyle child_starting = compiled.compute_starting(child, &parent_after);
    const auto color = child_starting.find("color");
    expect(color != nullptr, "the child has a color");
    if (color != nullptr) {
        // The parent's after-change style is red, not the parent's starting blue.
        expect(*color == "rgb(255, 0, 0)",
               "the starting style inherits the parent's after-change value");
    }
    const ComputedStyle parent_starting = compiled.compute_starting(parent, nullptr);
    const auto parent_color = parent_starting.find("color");
    expect(parent_color != nullptr && *parent_color == "rgb(0, 0, 255)",
           "the parent's own starting style applies blue");
}

void test_media_nesting_and_invalid_prelude() {
    constexpr const char* css = R"css(
.a { opacity: 1; }
@media (min-width: 600px) { @starting-style { .a { opacity: 0; } } }
)css";
    const CompiledStyleSheet wide(
        compile_stylesheet(css, Origin::Author, PropertyRegistry{},
                           MediaContext{800.0, 600.0, 96.0, ColorScheme::Light, false}));
    const CompiledStyleSheet narrow(
        compile_stylesheet(css, Origin::Author, PropertyRegistry{},
                           MediaContext{400.0, 600.0, 96.0, ColorScheme::Light, false}));
    StyleNode a;
    a.set_classes({"a"});
    bool found = false;
    expect(wide.has_starting_style() &&
               near(number(wide.compute_starting(a, nullptr), "opacity", found), 0.0f) && found,
           "an applicable media query carries the @starting-style rule");
    expect(!narrow.has_starting_style() &&
               near(number(narrow.compute_starting(a, nullptr), "opacity", found), 1.0f) && found,
           "a non-matching media query drops the @starting-style rule");

    const auto prepared = prepare_stylesheet("@starting-style screen { .a { opacity: 0; } }");
    expect(prepared.items.empty(), "an @starting-style with a prelude contributes no rules");
    expect(prepared.diagnostics.size() == 1 &&
               prepared.diagnostics[0].kind == StyleDiagnosticKind::InvalidAtRule,
           "the invalid prelude is diagnosed");
}

void test_blob_and_static_round_trip() {
    const auto prepared = prepare_stylesheet(kEntryCss);
    expect(prepared.items.size() == 3 && prepared.items[2].starting_style,
           "prepare marks the @starting-style rule");
    const std::vector<std::uint8_t> bytes = serialize_stylesheet(prepared);
    const auto loaded = load_stylesheet_blob(bytes);
    if (!expect(loaded.has_value(), "the blob loads")) {
        return;
    }
    expect(loaded->items.size() == prepared.items.size() &&
               loaded->items[0].starting_style == prepared.items[0].starting_style &&
               loaded->items[1].starting_style == prepared.items[1].starting_style &&
               loaded->items[2].starting_style == prepared.items[2].starting_style,
           "the starting-style flag survives the blob round trip");
    const CompiledStyleSheet from_blob(*loaded);
    StyleNode box;
    box.set_classes({"box"});
    bool found = false;
    expect(from_blob.has_starting_style() &&
               near(number(from_blob.compute_starting(box, nullptr), "opacity", found), 0.0f) &&
               found,
           "a blob-loaded sheet computes the same starting style");

    const auto flat = tessera::ui::style::flatten_stylesheet(prepared);
    const StaticStyleSheetView view = flat.view();
    const auto materialized = tessera::ui::style::materialize_static_stylesheet(view);
    expect(materialized.items.size() == prepared.items.size() &&
               materialized.items[0].starting_style == prepared.items[0].starting_style &&
               materialized.items[1].starting_style == prepared.items[1].starting_style &&
               materialized.items[2].starting_style == prepared.items[2].starting_style,
           "the static table carries the starting-style flag");
}

void test_pipeline_entry_transition() {
    const CompiledStyleSheet sheet = compile_stylesheet(kEntryCss);
    Fixture fixture(sheet);
    Node& box = fixture.add_box("box");
    fixture.frame(1.0 / 60.0);
    const StyleBridgeResult started = fixture.pipeline().style_bridge();
    if (!expect(
            started.transitions_started == 1,
            "a node entering the rendered tree starts its transition from the starting style") ||
        !expect(fixture.animations().active() == 1, "the transition is running") ||
        !expect(fixture.animations().entries().front().property == "opacity",
                "it transitions opacity")) {
        return;
    }
    const FrameTick midway = fixture.pipeline().tick(fixture.root(), 0.1);
    ComputedStyle animated = fixture.compute(box);
    apply_animation_result(animated, *midway.animation, 2);
    bool found = false;
    const float opacity = number(animated, "opacity", found);
    expect(found && near(opacity, 0.5f), "at half the duration the entry transition is halfway");
    expect(midway.animation->keep_awake, "the running entry transition keeps the loop awake");

    // A steady style stage must not restart the entry transition.
    fixture.frame(0.0);
    expect(fixture.pipeline().style_bridge().transitions_started == 0,
           "a steady style stage restarts nothing");

    // Finish the entry transition, then change the target: the new transition starts from the
    // after-change style (1), not from the starting style (0).
    const FrameTick end = fixture.pipeline().tick(fixture.root(), 0.2);
    expect(!end.animation->finished.empty() && fixture.animations().empty(),
           "the entry transition finishes");
    fixture.set_classes(box, "box dim");
    fixture.frame(0.0);
    expect(fixture.pipeline().style_bridge().transitions_started == 1,
           "a later change starts a normal transition");
    const FrameTick changed = fixture.pipeline().tick(fixture.root(), 0.1);
    ComputedStyle changed_style = fixture.compute(box);
    apply_animation_result(changed_style, *changed.animation, 2);
    const float changed_opacity = number(changed_style, "opacity", found);
    expect(found && near(changed_opacity, 0.625f),
           "a later transition starts from the after-change style, not the starting style");
}

void test_pipeline_newly_inserted_and_reenabled_nodes() {
    const CompiledStyleSheet sheet = compile_stylesheet(kEntryCss);
    Fixture fixture(sheet);
    // Root only: no transition rule matches, so the first frame is quiet.
    fixture.frame(1.0 / 60.0);
    expect(fixture.animations().empty(), "a tree without a matching node runs nothing");

    Node& box = fixture.add_box("box");
    fixture.frame(1.0 / 60.0);
    expect(fixture.pipeline().style_bridge().transitions_started == 1,
           "a newly inserted node enters from its starting style");
    // Settle the transition.
    (void)fixture.pipeline().tick(fixture.root(), 0.25);
    fixture.frame(0.0);
    expect(fixture.animations().empty(), "the inserted node's entry transition finishes");

    // Hiding the node removes it from the rendered tree; showing it again is a new entry.
    box.set_visible(false);
    fixture.frame(0.0);
    expect(fixture.animations().empty(), "hiding the node starts nothing");
    box.set_visible(true);
    fixture.frame(0.0);
    expect(fixture.pipeline().style_bridge().transitions_started == 1,
           "a node returning to the rendered tree re-enters from its starting style");
    const FrameTick midway = fixture.pipeline().tick(fixture.root(), 0.1);
    ComputedStyle animated = fixture.compute(box);
    apply_animation_result(animated, *midway.animation, 2);
    bool found = false;
    const float opacity = number(animated, "opacity", found);
    expect(found && near(opacity, 0.5f), "the re-entered transition runs from 0 to 1");
}

void test_pipeline_without_transition_declaration() {
    const CompiledStyleSheet sheet =
        compile_stylesheet(".box { opacity: 1; } @starting-style { .box { opacity: 0; } }");
    Fixture fixture(sheet);
    (void)fixture.add_box("box");
    fixture.frame(1.0 / 60.0);
    expect(fixture.pipeline().style_bridge().transitions_started == 0 &&
               fixture.animations().empty(),
           "a starting style without a transition declaration runs nothing");
}

} // namespace

int main() {
    test_cascade_and_starting_style();
    test_cascade_order_and_layers();
    test_inheritance_uses_the_parent_after_change_style();
    test_media_nesting_and_invalid_prelude();
    test_blob_and_static_round_trip();
    test_pipeline_entry_transition();
    test_pipeline_newly_inserted_and_reenabled_nodes();
    test_pipeline_without_transition_declaration();
    if (failures != 0) {
        tessera::testing::err() << "starting_style: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "starting_style: ok\n";
    return 0;
}
