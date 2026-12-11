// SPDX-License-Identifier: MIT
//
// Network images from TSX, end to end (#1300): the generated `NetworkImageProbe` (written at build
// time by codegen_image_tsx_emit) must compile against the runtime, bind its literal https image
// eagerly to the installed source, keep its lazy dynamic image unfetched until painted, carry the
// placeholders, apply a changed dynamic `src` through apply_state (releasing the old URL), and
// release every lease when the tree goes away.

#include "NetworkImageProbe.hpp"
#include "remote_image_test_support.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/image_load.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/paint/remote_image_binding.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace rhi = tessera::rendering::rhi;
namespace paint = tessera::ui::paint;
using remote_image_test::FakeRemoteSource;
using tessera::ui::Node;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

class StubStyles final : public paint::StyleProvider {
public:
    [[nodiscard]] tessera::ui::style::ComputedStyle compute(const Node& /*node*/) override {
        return {};
    }
};

// Resolves every network draw through its handle, as the GPU sink does, so painting is what
// starts a lazy fetch.
struct ResolvingSink final : paint::PaintSink {
    void fill_rect(const rhi::Rect& /*rect*/, const rhi::Color& /*color*/) override {}
    void fill_rounded_rect(const rhi::Rect& /*rect*/, const rhi::Color& /*color*/,
                           float /*radius*/) override {}
    void draw_image(const paint::ImageDraw& draw) override {
        if (draw.remote != nullptr) {
            (void)draw.remote->resolve(draw.asset);
        }
        draws.push_back(draw);
    }
    std::vector<paint::ImageDraw> draws;
};

bool acquired(const FakeRemoteSource& source, std::string_view url) {
    return std::find(source.acquired.begin(), source.acquired.end(), url) != source.acquired.end();
}

void test_generated_network_images() {
    FakeRemoteSource source;
    const paint::ScopedRemoteImageSource scope(&source);
    {
        demo::NetworkImageProbe component;
        auto root = std::make_unique<Node>(950);
        component.build(*root);
        component.flush_update();
        if (root->children().empty() || root->children().front()->children().size() != 2) {
            check(false, "the probe builds two images");
            return;
        }
        Node& hero = *root->children().front()->children()[0];
        Node& dynamic = *root->children().front()->children()[1];
        check(acquired(source, "https://img.example/hero.png"),
              "a literal https src fetches eagerly when built");
        check(!acquired(source, "https://img.example/a.png"),
              "a lazy dynamic src does not fetch before it is painted");
        const auto& hero_image = hero.paint_data()->image();
        check(hero_image.remote() != nullptr && hero_image.extras->placeholder_color.has_value() &&
                  hero_image.extras->placeholder_color->b > 0.59f &&
                  hero_image.extras->placeholder_color->b < 0.61f,
              "the hero carries its binding and the #336699 placeholder");
        const auto& dynamic_image = dynamic.paint_data()->image();
        check(dynamic_image.asset == "https://img.example/a.png" && dynamic_image.lazy() &&
                  dynamic_image.extras->placeholder_asset == "assets/blur.png",
              "the dynamic src, loading=lazy and the asset placeholder are applied");

        hero.set_bounds({0.0f, 0.0f, 40.0f, 40.0f});
        dynamic.set_bounds({0.0f, 50.0f, 40.0f, 40.0f});
        StubStyles styles;
        ResolvingSink sink;
        (void)paint::paint_scene(*root, styles, sink);
        check(acquired(source, "https://img.example/a.png"), "painting starts the lazy fetch");

        // The hero's onLoad swaps the dynamic URL through state -> apply_state -> apply_image_src.
        paint::ImageLoadObserver* observer = hero_image.load_observer();
        check(observer != nullptr, "the hero has a load tracker");
        if (observer != nullptr) {
            observer->on_image_load(
                paint::ImageLoadReport{paint::ImageLoadOutcome::loaded, 0, 0x1});
            component.flush_update();
            check(dynamic.paint_data()->image().asset == "https://img.example/b.png",
                  "a changed dynamic src is applied");
            check(source.released >= 1, "the old URL's lease is released");
        }
        root.reset();
    }
    check(source.live_leases() == 0, "destroying the tree releases every lease");
}

} // namespace

int main() {
    test_generated_network_images();
    if (failures != 0) {
        tessera::testing::err() << failures << " failure(s)\n";
        return 1;
    }
    return 0;
}
