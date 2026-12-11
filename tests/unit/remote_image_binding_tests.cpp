// SPDX-License-Identifier: MIT
//
// The node side of network images (#1300): the scheme rule, eager vs lazy binding, a source change
// marking the node Paint dirty, leases released when the node leaves or its src changes, and the
// paint pass carrying the handle and placeholder into the draw.

#include "remote_image_test_support.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/dirty.hpp"
#include "tessera/ui/paint/image_src.hpp"
#include "tessera/ui/paint/paint_cache.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/paint/remote_image_binding.hpp"
#include "tessera/ui/scene/node.hpp"

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace rhi = tessera::rendering::rhi;
using remote_image_test::FakeRemoteSource;
using remote_image_test::tiny_png;
using tessera::ui::Dirty;
using tessera::ui::Node;
using tessera::ui::PaintData;
using tessera::ui::PaintKind;
using tessera::ui::paint::apply_image_src;
using tessera::ui::paint::bind_remote_image;
using tessera::ui::paint::classify_image_src;
using tessera::ui::paint::ImageDraw;
using tessera::ui::paint::ImageSrcKind;
using tessera::ui::paint::RemoteImageSource;
using tessera::ui::paint::ScopedRemoteImageSource;

int g_failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "remote_image_binding: " << message << "\n";
        ++g_failures;
    }
}

constexpr const char* kUrl = "https://img.example/a.png?token=secret";
constexpr const char* kUrl2 = "https://img.example/b.png";

PaintData image_paint(std::string_view src, bool lazy = false) {
    PaintData data;
    data.kind = PaintKind::Image;
    data.image_mut().asset = src;
    if (lazy) {
        data.image_mut().extras_mut().lazy = true;
    }
    return data;
}

bool has(Dirty flags, Dirty bit) {
    return (static_cast<unsigned>(flags) & static_cast<unsigned>(bit)) != 0;
}

void the_scheme_decides_the_kind() {
    expect(classify_image_src("") == ImageSrcKind::empty, "empty");
    expect(classify_image_src("images/a.png") == ImageSrcKind::asset, "a project path is an asset");
    expect(classify_image_src("/images/a.png") == ImageSrcKind::asset, "a leading slash too");
    expect(classify_image_src("https://cdn.example/a.png") == ImageSrcKind::network, "https");
    expect(classify_image_src("HTTPS://cdn.example/a.png") == ImageSrcKind::network,
           "the scheme is case-insensitive");
    for (const char* bad : {"http://cdn.example/a.png", "file:///a.png", "data:image/png;base64,x",
                            "blob:abc", "//cdn.example/a.png", "https:/a.png", "https:///a.png",
                            "https://cdn.example/a b.png", "C:\\images\\a.png", ":x"}) {
        expect(classify_image_src(bad) == ImageSrcKind::rejected, bad);
    }
    expect(classify_image_src("https://h/" + std::string(3000, 'a')) == ImageSrcKind::rejected,
           "an over-long URL is rejected");
}

void eager_binds_fetch_now_and_lazy_waits() {
    FakeRemoteSource source;
    Node eager(1);
    PaintData data = image_paint(kUrl);
    bind_remote_image(data, &eager, &source);
    eager.set_paint_data(std::move(data));
    expect(source.acquired.size() == 1, "an eager network image starts its fetch when built");

    Node lazy(2);
    PaintData later = image_paint(kUrl2, true);
    bind_remote_image(later, &lazy, &source);
    lazy.set_paint_data(std::move(later));
    expect(source.acquired.size() == 1, "a lazy image does not fetch until it is painted");
    expect(lazy.paint_data()->image().remote() != nullptr, "but it has its handle");

    Node asset(3);
    PaintData local = image_paint("images/a.png");
    bind_remote_image(local, &asset, &source);
    expect(source.acquired.size() == 1, "an asset source never acquires a lease");
}

void a_change_marks_the_node_and_leaving_releases() {
    FakeRemoteSource source;
    auto node = std::make_unique<Node>(1);
    PaintData data = image_paint(kUrl);
    bind_remote_image(data, node.get(), &source);
    node->set_paint_data(std::move(data));
    node->clear_dirty(node->dirty());
    source.set_ready(kUrl, tiny_png());
    expect(has(node->dirty(), Dirty::Paint), "arrival marks the node Paint dirty");

    // A paint-cache style copy outlives the node; the node still releases its lease.
    const PaintData copy = *node->paint_data();
    node.reset();
    expect(source.live_leases() == 0 && source.released == 1,
           "a node that leaves the tree releases its lease (its fetch is cancelled)");
    expect(copy.image().remote()->resolve(kUrl).state == tessera::ui::paint::RemoteImageState::idle,
           "a surviving copy is inert");
}

void replacing_the_payload_detaches_the_old_handle() {
    FakeRemoteSource source;
    Node node(1);
    PaintData data = image_paint(kUrl);
    bind_remote_image(data, &node, &source);
    node.set_paint_data(std::move(data));
    node.set_paint_data(image_paint("images/a.png"));
    expect(source.live_leases() == 0, "a payload without the handle releases its leases");
}

void dynamic_src_is_validated_at_run_time() {
    FakeRemoteSource source;
    const ScopedRemoteImageSource scope(&source);
    expect(RemoteImageSource::current() == &source, "the scoped source is current");
    Node node(1);
    node.set_paint_data(image_paint(""));
    std::string src = kUrl;
    apply_image_src(node, src);
    expect(source.acquired.size() == 1, "an https value binds and fetches");
    std::string next = kUrl2;
    apply_image_src(node, next);
    expect(source.acquired.size() == 2 && source.live_leases() == 1,
           "a new URL fetches and the old lease is released");
    std::string local = "images/a.png";
    apply_image_src(node, local);
    expect(source.live_leases() == 0 && node.paint_data()->image().asset == local,
           "an asset value drops the network lease and is looked up in the bundle");
    std::string bad = "http://img.example/a.png";
    apply_image_src(node, bad);
    expect(source.acquired.size() == 2, "a rejected scheme is never fetched");
}

class CaptureSink final : public tessera::ui::paint::PaintSink {
public:
    void fill_rect(const rhi::Rect&, const rhi::Color&) override {}
    void fill_rounded_rect(const rhi::Rect&, const rhi::Color&, float) override {}
    void draw_image(const ImageDraw& draw) override {
        draws.push_back(draw);
    }
    std::vector<ImageDraw> draws;
};

class NoStyles final : public tessera::ui::paint::StyleProvider {
public:
    tessera::ui::style::ComputedStyle compute(const Node&) override {
        return {};
    }
};

void the_paint_pass_hands_the_handle_to_the_sink() {
    FakeRemoteSource source;
    Node node(1);
    node.set_bounds({0.0f, 0.0f, 40.0f, 40.0f});
    PaintData data = image_paint(kUrl, true);
    data.image_mut().extras_mut().placeholder_color = rhi::Color{0.25f, 0.5f, 0.75f, 1.0f};
    data.image_mut().extras_mut().placeholder_asset = "images/blur.png";
    bind_remote_image(data, &node, &source);
    node.set_paint_data(std::move(data));
    NoStyles styles;
    CaptureSink sink;
    (void)tessera::ui::paint::paint_scene(node, styles, sink);
    expect(sink.draws.size() == 1, "one image draw");
    if (!sink.draws.empty()) {
        const ImageDraw& draw = sink.draws.front();
        expect(draw.remote == node.paint_data()->image().remote(), "the handle travels");
        expect(draw.asset == kUrl, "a long URL is not dropped as an over-long asset name");
        expect(draw.placeholder.has_value() && draw.placeholder->b == 0.75f &&
                   draw.placeholder_asset == "images/blur.png",
               "the placeholder travels");
    }
}

// A network image resolves through its node's handle at draw time, so neither paint cache keeps
// its paint: a clean frame paints it live and sees the current state (the op budget has no room
// for the handle, and a replayed URL without one would draw nothing).
void a_cached_paint_never_replays_a_network_image() {
    FakeRemoteSource source;
    Node node(1);
    node.set_bounds({0.0f, 0.0f, 40.0f, 40.0f});
    PaintData data = image_paint(kUrl);
    bind_remote_image(data, &node, &source);
    node.set_paint_data(std::move(data));
    tessera::ui::paint::PaintCache cache;
    tessera::ui::paint::PaintContext context;
    context.paint_cache = &cache;
    NoStyles styles;
    CaptureSink cold;
    (void)tessera::ui::paint::paint_scene(node, styles, cold, context);
    node.clear_dirty(Dirty::All);
    CaptureSink warm;
    (void)tessera::ui::paint::paint_scene(node, styles, warm, context);
    expect(cache.stats().entries == 0 && cache.stats().hits == 0, "no record is kept or replayed");
    expect(warm.draws.size() == 1 && warm.draws.front().remote != nullptr,
           "the clean frame paints the image live, with its handle");
}

} // namespace

int main() {
    the_scheme_decides_the_kind();
    eager_binds_fetch_now_and_lazy_waits();
    a_change_marks_the_node_and_leaving_releases();
    replacing_the_payload_detaches_the_old_handle();
    dynamic_src_is_validated_at_run_time();
    the_paint_pass_hands_the_handle_to_the_sink();
    a_cached_paint_never_replays_a_network_image();
    return g_failures == 0 ? 0 : 1;
}
