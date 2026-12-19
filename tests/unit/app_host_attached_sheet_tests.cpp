// SPDX-License-Identifier: MIT
//
// Attached stylesheets through the production host (ADR-141 section 2, issue #1805). A sheet
// attached to one subtree changes that subtree's boxes and nothing else; attaching and detaching
// each cost one layout pass; the attachment survives the selector-tree rebuild a child-list change
// causes. Headless: ManualClock, a recording paint sink.

#include "tessera/app/host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <memory>

namespace {

using tessera::ui::Node;
using tessera::ui::style::compile_stylesheet;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_host_attached_sheet: " << message << "\n";
    }
    return condition;
}

class NullSink final : public tessera::ui::paint::PaintSink {
public:
    void fill_rect(const tessera::rendering::rhi::Rect&,
                   const tessera::rendering::rhi::Color&) override {}
    void fill_rounded_rect(const tessera::rendering::rhi::Rect&,
                           const tessera::rendering::rhi::Color&, float) override {}
};

constexpr const char* kSheet = R"(
View { width: 100%; height: 100%; }
Bar { width: 10px; height: 20px; }
)";

void run_frame(tessera::app::AppHost& host) {
    NullSink sink;
    const tessera::app::HostFrame frame = host.begin_frame(1.0 / 60.0);
    if (frame.frame_due) {
        (void)host.paint(sink);
    }
    host.end_frame();
}

bool near(float left, float right) {
    return left - right < 0.01F && right - left < 0.01F;
}

Node& add_bar(Node& parent, std::uint64_t id) {
    Node& bar = parent.add_child(std::make_unique<Node>(id));
    bar.set_element_kind("Bar");
    return bar;
}

} // namespace

int main() {
    Node root(1);
    root.set_element_kind("View");
    Node& group = root.add_child(std::make_unique<Node>(2));
    group.set_element_kind("View");
    Node& inside = add_bar(group, 3);
    Node& outside = add_bar(root, 4);

    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop(clock);
    tessera::app::HostConfig config;
    config.width = 320.0F;
    config.height = 200.0F;
    tessera::app::AppHost host(root, compile_stylesheet(kSheet), loop, config);
    run_frame(host);
    if (!expect(near(inside.world_bounds().width, 10.0F), "the global width applies") ||
        !expect(near(outside.world_bounds().width, 10.0F), "to both bars")) {
        return 1;
    }

    const auto attached = std::make_shared<const tessera::ui::style::CompiledStyleSheet>(
        compile_stylesheet("Bar { width: 50px; }"));
    host.attach_stylesheet(group, attached);
    const std::size_t runs = host.layout_runs();
    run_frame(host);
    if (!expect(near(inside.world_bounds().width, 50.0F),
                "the attached sheet restyles the subtree and the layout follows") ||
        !expect(near(outside.world_bounds().width, 10.0F),
                "a bar outside the attachment root keeps the global width") ||
        !expect(host.layout_runs() == runs + 1, "attaching costs one layout pass")) {
        return 2;
    }

    // A child-list change rebuilds the selector tree; the host re-installs the attachment.
    Node& later = add_bar(group, 5);
    run_frame(host);
    if (!expect(near(later.world_bounds().width, 50.0F) && near(inside.world_bounds().width, 50.0F),
                "the attachment survives a selector-tree rebuild")) {
        return 3;
    }

    host.detach_stylesheet(group, attached.get());
    run_frame(host);
    if (!expect(near(inside.world_bounds().width, 10.0F) && near(later.world_bounds().width, 10.0F),
                "detaching restores the global width")) {
        return 4;
    }

    // Nothing changed: the host idles.
    const std::size_t idle_runs = host.layout_runs();
    run_frame(host);
    return expect(host.layout_runs() == idle_runs, "an unchanged scene runs no layout") ? 0 : 5;
}
