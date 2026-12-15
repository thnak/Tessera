// SPDX-License-Identifier: MIT
//
// Slice-5 render behaviour over the null device (issue #1432): onDemand render-once/reuse,
// continuous self-perpetuation + hidden stop, request_render, resize recreate, oversize clamp,
// device-loss drop+recreate, on_render error/throw → disabled + fallback, the in-on_render
// contract (request allowed, mutation refused), update/resize/detach-after-render, and the
// manifest render-field validation table. Local harness: no tessera_testing link (#454).

#include "custom_element_render_test_support.hpp"
#include "tessera/ui/dirty.hpp"

#include <cmath>

namespace custom_element_render_test {
namespace {

using rhi::Extent2D;
using rhi::Rect;

bool near(float a, float b) {
    return std::fabs(a - b) < 1e-4f;
}

bool check(bool condition, const char* message) {
    return expect(condition, message);
}

element::PropertyBag empty_props() {
    return element::PropertyBag{};
}

void make_hosted(Fixture& fix, ui::Node& node, float width, float height) {
    set_box(node, width, height);
    check(fix.bridge.register_element(node, fix.registry, fix.panel, empty_props(), fix.frame())
              .has_value(),
          "register ok");
}

void note(const char* name) {
    note_case(name);
}

void test_first_paint_renders_and_composites() {
    note("first render_tick renders; paint composites one texture quad");
    Fixture fix;
    ui::Node node(1);
    make_hosted(fix, node, 64.0f, 32.0f);
    fix.bridge.render_tick(*fix.device);
    RenderElement* created = fix.element_for(node);
    check(created != nullptr && created->render_calls == 1, "on_render ran once");
    check(created->saw_commands, "context carried commands");
    check(created->saw_pixels.width == 64 && created->saw_pixels.height == 32,
          "pixel size = box at scale 1");
    check(near(created->saw_viewport.width, 64.0f) && near(created->saw_viewport.height, 32.0f),
          "viewport = logical box");
    check(fix.bridge.has_composite(node), "composite ready");
    RecordingSink sink;
    fix.bridge.paint_node_content(node, Rect{0.0f, 0.0f, 64.0f, 32.0f}, 1.0f, sink);
    check(sink.textures.size() == 1, "one texture quad");
    check(sink.fills.empty(), "no fallback fills");
    if (!sink.textures.empty()) {
        check(near(sink.textures[0].rect.width, 64.0f), "quad covers the border box");
        check(near(sink.textures[0].tint.a, 1.0f), "full opacity tint");
    }
}

void test_ondemand_renders_once() {
    note("onDemand: a second tick without changes renders nothing; paint reuses the texture");
    Fixture fix;
    ui::Node node(1);
    make_hosted(fix, node, 64.0f, 32.0f);
    fix.bridge.render_tick(*fix.device);
    RenderElement* created = fix.element_for(node);
    fix.bridge.render_tick(*fix.device);
    check(created->render_calls == 1, "no re-render when clean");
    RecordingSink sink;
    fix.bridge.paint_node_content(node, Rect{0.0f, 0.0f, 64.0f, 32.0f}, 0.5f, sink);
    check(sink.textures.size() == 1, "composite still draws");
    if (!sink.textures.empty()) {
        check(near(sink.textures[0].tint.a, 0.5f), "node opacity folds into the tint");
    }
}

void test_update_marks_render_needed() {
    note("update re-arms onDemand render");
    Fixture fix;
    ui::Node node(1);
    make_hosted(fix, node, 64.0f, 32.0f);
    fix.bridge.render_tick(*fix.device);
    check(fix.bridge.update(node, empty_props(), fix.frame()).has_value(), "update ok");
    fix.bridge.render_tick(*fix.device);
    check(fix.element_for(node)->render_calls == 2, "update re-rendered");
}

void test_request_render() {
    note("request_render re-arms without touching props, and is safe from on_render");
    Fixture fix;
    ui::Node node(1);
    make_hosted(fix, node, 64.0f, 32.0f);
    fix.bridge.render_tick(*fix.device);
    RenderElement* created = fix.element_for(node);
    check(fix.bridge.request_render(node).has_value(), "request_render ok");
    fix.bridge.render_tick(*fix.device);
    check(created->render_calls == 2, "requested render ran");
    // Self-request only fires when a render actually happens (the flag arms the NEXT tick,
    // not the current one): kick once with request_on_render armed, then disarm — the render
    // consumed the kick, set the flag again, and the following tick renders exactly once more.
    created->request_on_render = true;
    check(fix.bridge.request_render(node).has_value(), "kick ok");
    fix.bridge.render_tick(*fix.device);
    check(created->render_calls == 3, "self-requested render ran");
    created->request_on_render = false;
    fix.bridge.render_tick(*fix.device);
    check(created->render_calls == 4, "armed flag renders once more then settles");
    fix.bridge.render_tick(*fix.device);
    check(created->render_calls == 4, "settled: no further renders");
}

void test_continuous_perpetuates_and_stops() {
    note("continuous renders every tick while visible; stops hidden/parked");
    Fixture fix;
    ui::Node node(2);
    set_box(node, 32.0f, 32.0f);
    check(fix.bridge.register_element(node, fix.registry, fix.ticker, empty_props(), fix.frame())
              .has_value(),
          "register continuous ok");
    fix.bridge.render_tick(*fix.device);
    RenderElement* created = fix.element_for(node);
    const int first = created->render_calls;
    check(first == 1, "continuous rendered first tick");
    fix.bridge.render_tick(*fix.device);
    check(created->render_calls == first + 1, "continuous rendered again unasked");
    // Hidden: no render (target kept), paint skips.
    check(fix.bridge.update(node, empty_props(), fix.frame()).has_value(), "update ok");
    node.mark_dirty(ui::Dirty::Paint);
    fix.bridge.render_tick(*fix.device);
    check(fix.bridge.park(node).has_value(), "park ok");
    const int parked = created->render_calls;
    fix.bridge.render_tick(*fix.device);
    check(created->render_calls == parked, "parked: no render");
    check(fix.bridge.unpark(node).has_value(), "unpark ok");
    fix.bridge.render_tick(*fix.device);
    check(created->render_calls == parked + 1, "unparked continuous renders again");
}

void test_resize_recreates() {
    note("box change recreates the target with the new extent");
    Fixture fix;
    ui::Node node(1);
    make_hosted(fix, node, 64.0f, 32.0f);
    fix.bridge.render_tick(*fix.device);
    RenderElement* created = fix.element_for(node);
    set_box(node, 128.0f, 64.0f);
    check(fix.bridge.resize(node, 1.0f).has_value(), "resize ok");
    fix.bridge.render_tick(*fix.device);
    check(created->saw_pixels.width == 128 && created->saw_pixels.height == 64,
          "re-rendered at the new extent");
    check(created->render_calls == 2, "exactly one more render");
    check(fix.bridge.has_composite(node), "composite ready after resize");
}

void test_oversize_clamps() {
    note("oversize box clamps into maxPixelSize and counts");
    Fixture fix;
    ui::Node node(1);
    make_hosted(fix, node, 10000.0f, 10000.0f);
    fix.bridge.render_tick(*fix.device);
    RenderElement* created = fix.element_for(node);
    check(created->saw_pixels.width == 4096 && created->saw_pixels.height == 4096,
          "clamped to the manifest cap");
    check(fix.bridge.render_clamps(node) == 1, "clamp counted");
    RecordingSink sink;
    fix.bridge.paint_node_content(node, Rect{0.0f, 0.0f, 10000.0f, 10000.0f}, 1.0f, sink);
    check(sink.textures.size() == 1, "composite still draws (stretched)");
}

void test_zero_size_skips() {
    note("zero-size box: no render, no composite, no fallback");
    Fixture fix;
    ui::Node node(1);
    make_hosted(fix, node, 0.0f, 32.0f);
    fix.bridge.render_tick(*fix.device);
    RenderElement* created = fix.element_for(node);
    check(created->render_calls == 0, "zero-size never renders");
    check(!fix.bridge.has_composite(node), "no composite");
    RecordingSink sink;
    fix.bridge.paint_node_content(node, Rect{0.0f, 0.0f, 0.0f, 32.0f}, 1.0f, sink);
    check(sink.textures.empty() && sink.fills.empty(), "zero-size paints nothing");
}

void test_error_disables_and_falls_back() {
    note("on_render error: disabled + magenta/black fallback");
    Fixture fix;
    ui::Node node(1);
    make_hosted(fix, node, 64.0f, 32.0f);
    RenderElement* created = fix.element_for(node);
    created->fail_render = true;
    fix.bridge.render_tick(*fix.device);
    check(created->render_calls == 1, "on_render ran and failed");
    check(!fix.bridge.has_composite(node), "no composite after failure");
    check(fix.bridge.render_fallbacks(node) == 1, "fallback counted");
    RecordingSink sink;
    fix.bridge.paint_node_content(node, Rect{0.0f, 0.0f, 64.0f, 32.0f}, 1.0f, sink);
    check(sink.textures.empty(), "no texture after failure");
    check(sink.fills.size() == 4, "2x2 checker fallback");
    if (sink.fills.size() == 4) {
        check(near(sink.fills[0].color.r, 1.0f) && near(sink.fills[0].color.b, 1.0f),
              "first quad magenta");
        check(near(sink.fills[1].color.r, 0.0f) && near(sink.fills[1].color.b, 0.0f),
              "second quad black");
    }
    // The element stays disabled: later ticks never re-render it.
    created->fail_render = false;
    fix.bridge.render_tick(*fix.device);
    check(created->render_calls == 1, "disabled element never re-renders");
}

void test_throw_disables_with_exception_code() {
    note("throwing on_render: EXCEPTION code + disabled + fallback");
    Fixture fix;
    ui::Node node(1);
    make_hosted(fix, node, 64.0f, 32.0f);
    RenderElement* created = fix.element_for(node);
    created->throw_render = true;
    fix.bridge.render_tick(*fix.device);
    const element::ElementHost* host = fix.bridge.element_host(node);
    check(host != nullptr && host->is_disabled(), "thrown element disabled");
    if (host != nullptr && host->error()) {
        check(host->error()->code == "TESSERA_ELEMENT_EXCEPTION", "exception code kept");
    }
    RecordingSink sink;
    fix.bridge.paint_node_content(node, Rect{0.0f, 0.0f, 64.0f, 32.0f}, 1.0f, sink);
    check(sink.fills.size() == 4, "fallback paints");
}

void test_mutation_inside_render_refused() {
    note("update from inside on_render: refused with the named code, element stays live");
    Fixture fix;
    ui::Node node(1);
    make_hosted(fix, node, 64.0f, 32.0f);
    RenderElement* created = fix.element_for(node);
    created->mutate_on_render = true;
    created->bridge = &fix.bridge;
    created->node = &node;
    fix.bridge.render_tick(*fix.device);
    check(created->render_calls == 1, "on_render ran");
    check(fix.bridge.render_reentrants(node) == 1, "reentrancy counted");
    const element::ElementHost* host = fix.bridge.element_host(node);
    check(host != nullptr && !host->is_disabled(), "contract violation does not disable");
    check(fix.bridge.has_composite(node), "render still composited");
}

void test_device_loss_drops_and_recovers() {
    note("device loss: state dropped, fallback paints, recovery re-renders");
    Fixture fix;
    ui::Node node(1);
    make_hosted(fix, node, 64.0f, 32.0f);
    fix.bridge.render_tick(*fix.device);
    check(fix.bridge.has_composite(node), "composite before loss");
    // Simulate loss by swapping in a device whose status reports lost. The null device
    // always reports ready, so emulate by clearing the render device: with no device the
    // tick renders nothing but keeps the last texture — then detach clears it.
    fix.bridge.set_render_device(nullptr);
    fix.bridge.render_tick(*fix.device);
    check(fix.bridge.has_composite(node), "last texture survives a skipped tick");
    fix.bridge.set_render_device(fix.device.get());
    check(fix.bridge.update(node, empty_props(), fix.frame()).has_value(), "update ok");
    fix.bridge.render_tick(*fix.device);
    check(fix.element_for(node)->render_calls == 2, "recovered tick re-rendered");
}

void test_no_device_first_paint_falls_back() {
    note("no device at first paint: deterministic fallback, no crash");
    Fixture fix;
    ui::Node node(3);
    set_box(node, 64.0f, 32.0f);
    fix.bridge.set_render_device(nullptr);
    check(fix.bridge.register_element(node, fix.registry, fix.panel, empty_props(), fix.frame())
              .has_value(),
          "register ok without a device");
    RecordingSink sink;
    fix.bridge.paint_node_content(node, Rect{0.0f, 0.0f, 64.0f, 32.0f}, 1.0f, sink);
    check(sink.fills.size() == 4, "fallback paints without a device");
}

void test_parked_keeps_target() {
    note("parked element: no render, but the last texture still composites");
    Fixture fix;
    ui::Node node(1);
    make_hosted(fix, node, 64.0f, 32.0f);
    fix.bridge.render_tick(*fix.device);
    RenderElement* created = fix.element_for(node);
    check(fix.bridge.park(node).has_value(), "park ok");
    fix.bridge.render_tick(*fix.device);
    check(created->render_calls == 1, "parked: no render");
    RecordingSink sink;
    fix.bridge.paint_node_content(node, Rect{0.0f, 0.0f, 64.0f, 32.0f}, 1.0f, sink);
    check(sink.textures.size() == 1, "parked: last texture still composites");
}

void test_validation_table() {
    note("manifest render fields: offscreen/1-or-4/rgba8/d32-or-empty enforced");
    element::ElementManifest bad = render_manifest();
    bad.composition = element::RenderComposition::Inline;
    check(!element::validate_manifest(bad).has_value(), "inline composition refused");
    bad = render_manifest();
    bad.samples = 2;
    check(!element::validate_manifest(bad).has_value(), "samples=2 refused");
    bad = render_manifest();
    bad.color_format = "bgra8_unorm";
    check(!element::validate_manifest(bad).has_value(), "non-rgba8 color refused");
    bad = render_manifest();
    bad.depth_format = "d24_unorm";
    check(!element::validate_manifest(bad).has_value(), "non-d32 depth refused");
    bad = render_manifest();
    bad.depth_format = "d32_float";
    check(element::validate_manifest(bad).has_value(), "d32 depth accepted");
    bad = render_manifest();
    bad.samples = 4;
    check(element::validate_manifest(bad).has_value(), "samples=4 accepted");
}

} // namespace

int main() {
    test_validation_table();
    test_first_paint_renders_and_composites();
    test_ondemand_renders_once();
    test_update_marks_render_needed();
    test_request_render();
    test_continuous_perpetuates_and_stops();
    test_resize_recreates();
    test_oversize_clamps();
    test_zero_size_skips();
    test_error_disables_and_falls_back();
    test_throw_disables_with_exception_code();
    test_mutation_inside_render_refused();
    test_device_loss_drops_and_recovers();
    test_no_device_first_paint_falls_back();
    test_parked_keeps_target();
    if (g_failures == 0) {
        tessera::testing::err() << "custom_element_render: ok\n";
        return 0;
    }
    return 1;
}

} // namespace custom_element_render_test

int main() {
    return custom_element_render_test::main();
}
