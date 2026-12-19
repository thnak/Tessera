// SPDX-License-Identifier: MIT
//
// Fixture for the gdb printer batch test (issue #1843). It constructs one value of every runtime
// type the pretty-printer scripts summarize and calls `tessera_debug_stop()` so gdb can inspect
// them all while they are alive. Built with `-g -O0` whatever the configure configuration is: the
// test checks the printer scripts, not optimization.

#include "tessera/appfw/observable.hpp"
#include "tessera/appfw/query_types.hpp"
#include "tessera/appfw/service_id.hpp"
#include "tessera/appfw/window_registry.hpp"
#include "tessera/foundation/value/color_value.hpp"
#include "tessera/foundation/value/inline_list.hpp"
#include "tessera/foundation/value/typed_value.hpp"
#include "tessera/runtime/timer_queue.hpp"
#include "tessera/stage/scene.hpp"
#include "tessera/ui/paint/image_draw.hpp"
#include "tessera/ui/paint/remote_image_binding.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/string_map.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"
#include "tessera/ui/virtual/virtual_item.hpp"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr int kOk = 0;

} // namespace

extern "C" [[gnu::noinline]] void tessera_debug_stop() {}

extern "C" [[gnu::noinline]] void tessera_debug_probe() {
    tessera::ui::UpdateScheduler scheduler;
    tessera::appfw::Observable<int> observable(scheduler, 7);

    tessera::ui::Node root(42);
    root.set_bounds({10.0f, 20.0f, 100.0f, 50.0f});
    root.set_element_kind("View");
    root.set_element_id("root-id");
    root.set_class_name("alpha beta");
    root.add_child(std::make_unique<tessera::ui::Node>(43));

    tessera::ui::style::ComputedValue length = tessera::ui::style::ComputedValue::px(12.5f);
    length.id = tessera::ui::style::PropertyId::Width;
    tessera::ui::style::ColorRgba color{1.0f, 0.5f, 0.25f, 1.0f};

    std::string text = "hello tessera";
    std::string_view view = "view";
    std::vector<int> numbers{1, 2, 3};
    tessera::ui::StringMap<int> map =
        tessera::ui::StringMap<int>{}.with("alpha", 1).with("beta", 2);
    tessera::ui::style::InlineList<std::string_view, 3> small{"one", "two", "three"};

    tessera::stage::Handle handle = tessera::stage::Handle::from_parts(5, 2);
    tessera::runtime::TimerId timer{3, 7};
    tessera::appfw::WindowId window{5};
    tessera::appfw::QueryId query{9};
    tessera::appfw::ServiceId service{11};
    tessera::ui::virtualization::VirtualItemId item{13};

    tessera::ui::paint::ImageDraw draw;
    draw.asset = "logo.png";
    draw.rect = {1.0f, 2.0f, 3.0f, 4.0f};
    draw.raster_width = 16;
    draw.raster_height = 8;
    draw.fit = tessera::ui::paint::ImageFit::Cover;
    tessera::ui::paint::RemoteImageBinding binding(&root, nullptr);

    (void)observable;
    (void)root;
    (void)length;
    (void)color;
    (void)text;
    (void)view;
    (void)numbers;
    (void)map;
    (void)small;
    (void)handle;
    (void)timer;
    (void)window;
    (void)query;
    (void)service;
    (void)item;
    (void)draw;
    (void)binding;
    tessera_debug_stop();
}

int main() {
    tessera_debug_probe();
    return kOk;
}
