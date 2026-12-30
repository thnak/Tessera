// SPDX-License-Identifier: MIT
//
// Pointer input on the library's drag surfaces through the generated gallery pages and the real
// InputRouter. Every press lands on a child of the node that carries the handler (thumb, fill,
// rest, grip), which is what a person hits.

#include "wavec_fixture.hpp"

#include <cmath>
#include <iostream>
#include <string>

namespace {

namespace ui = tessera::ui;
using Box = tessera::rendering::rhi::Rect;
using wavec::aria;
using wavec::check;

template<typename Page> struct Mounted : wavec::PageFixture<Page> {
    explicit Mounted(bool rtl = false)
        : wavec::PageFixture<Page>(2400.0f) {
        if (!this->ok()) {
            return;
        }
        if (rtl) {
            this->root().set_class_name(std::string(this->root().class_name()) + " g-rtl");
        }
        // Only a page whose components observe their size has this.
        if constexpr (requires(Page& p) {
                          p.attach_layout_observers(this->app_host().layout_observers());
                      }) {
            this->page().attach_layout_observers(this->app_host().layout_observers());
        }
        // The pages were laid out before the observers attached; a class change lays them out
        // again, which delivers the first size the way a window's first frame does.
        this->root().set_class_name(std::string(this->root().class_name()) + " g-measure");
        this->advance(0.1);
    }
    ~Mounted() {
        if constexpr (requires(Page& p) {
                          p.detach_layout_observers(this->app_host().layout_observers());
                      }) {
            if (this->ok()) {
                this->page().detach_layout_observers(this->app_host().layout_observers());
            }
        }
    }
};

float mid_x(const Box& box) {
    return box.x + box.width * 0.5f;
}
float mid_y(const Box& box) {
    return box.y + box.height * 0.5f;
}

// RangeSlider "Price": step 5, 20 to 70.
struct Price {
    Mounted<gallery::WaveAPage> f;
    ui::Node* low = f.by_role("slider", "Price minimum");
    ui::Node* high = f.by_role("slider", "Price maximum");
    ui::Node* group = f.by_role("group", "Price");

    explicit Price(bool rtl = false)
        : f(rtl) {}
    [[nodiscard]] bool ok() const {
        return low != nullptr && high != nullptr && group != nullptr;
    }
    // A point at `fraction` of the width, from the left.
    float x(float fraction) {
        const Box box = group->world_bounds();
        return box.x + box.width * fraction;
    }
    float y() {
        return mid_y(low->world_bounds());
    }
    std::string value() {
        return aria(*low, "aria-valuenow") + ".." + aria(*high, "aria-valuenow");
    }
};

void expect(const std::string& got, const std::string& want, const std::string& what) {
    check(got == want, what + ": got " + got + ", want " + want);
}

void test_range_slider_press() {
    for (const auto& [fraction, want, what] :
         {std::tuple{0.9f, "20..90", "press on the empty track right of the interval"},
          std::tuple{0.05f, "5..70", "press on the empty track left of the interval"},
          std::tuple{0.35f, "35..70", "press on the fill near the low thumb"},
          std::tuple{0.6f, "20..60", "press on the fill near the high thumb"}}) {
        Price price;
        price.f.press_at(price.x(fraction), price.y());
        expect(price.value(), want, std::string("RangeSlider: ") + what);
    }
}

void test_range_slider_drag() {
    Price price;
    const auto drag_thumb = [&](ui::Node& thumb, float to_fraction) {
        const Box box = thumb.world_bounds();
        price.f.drag(mid_x(box), mid_y(box), price.x(to_fraction), mid_y(box) + 40.0f);
    };
    drag_thumb(*price.low, 0.5f);
    expect(price.value(), "50..70", "RangeSlider: the low thumb drags");
    drag_thumb(*price.low, 1.4f);
    expect(price.value(), "70..70", "RangeSlider: the low thumb stops at the high one");
    drag_thumb(*price.high, 1.4f);
    expect(price.value(), "70..100", "RangeSlider: the high thumb clamps at the end");
    drag_thumb(*price.low, -0.4f);
    expect(price.value(), "0..100", "RangeSlider: the low thumb clamps at the start");
    drag_thumb(*price.high, -0.4f);
    expect(price.value(), "0..0", "RangeSlider: the high thumb stops at the low one");
}

void test_range_slider_rtl() {
    Price price(true);
    check(mid_x(price.low->world_bounds()) > mid_x(price.high->world_bounds()),
          "RangeSlider rtl: the track is mirrored, the low thumb on the right");
    const Box box = price.low->world_bounds();
    const float target = price.x(0.5f);
    price.f.drag(mid_x(box), mid_y(box), target, mid_y(box));
    const float after = mid_x(price.low->world_bounds());
    check(std::abs(after - target) <= box.width,
          "RangeSlider rtl: the dragged thumb stays under the pointer: thumb " +
              std::to_string(after) + ", pointer " + std::to_string(target) + ", " + price.value());
}

// Range "Volume" on the form-tags page: step 5, at 40.
void test_range() {
    Mounted<gallery::TagsPage> f;
    ui::Node* slider = f.by_role("slider", "Volume");
    if (slider == nullptr) {
        check(false, "Range: the page builds");
        return;
    }
    const Box box = slider->world_bounds();
    const auto x = [&](float fraction) { return box.x + box.width * fraction; };
    const auto value = [&] { return aria(*slider, "aria-valuenow"); };
    const float y = mid_y(f.by_class("trng-thumb", slider)->world_bounds());
    f.press_at(x(0.8f), y);
    expect(value(), "80", "Range: a press on the empty track");
    f.press_at(x(0.2f), y);
    expect(value(), "20", "Range: a press on the fill");
    Box thumb = f.by_class("trng-thumb", slider)->world_bounds();
    f.drag(mid_x(thumb), y, x(0.6f), y + 40.0f);
    expect(value(), "60", "Range: the thumb drags");
    thumb = f.by_class("trng-thumb", slider)->world_bounds();
    f.drag(mid_x(thumb), y, x(1.5f), y);
    expect(value(), "100", "Range: a drag past the end clamps");
    thumb = f.by_class("trng-thumb", slider)->world_bounds();
    f.drag(mid_x(thumb), y, x(-0.5f), y);
    expect(value(), "0", "Range: a drag past the start clamps");

    ui::Node* frozen = f.by_role("slider", "Frozen");
    const Box locked = frozen->world_bounds();
    f.press_at(locked.x + locked.width * 0.2f,
               mid_y(f.by_class("trng-thumb", frozen)->world_bounds()));
    f.press_at(locked.x + 2.0f, locked.y + 1.0f);
    expect(aria(*frozen, "aria-valuenow"), "7", "Range: a disabled slider ignores the pointer");
}

void test_range_rtl() {
    Mounted<gallery::TagsPage> f(true);
    ui::Node* slider = f.by_role("slider", "Volume");
    const Box box = slider->world_bounds();
    const Box thumb = f.by_class("trng-thumb", slider)->world_bounds();
    const float target = box.x + box.width * 0.2f;
    f.drag(mid_x(thumb), mid_y(thumb), target, mid_y(thumb));
    const float after = mid_x(f.by_class("trng-thumb", slider)->world_bounds());
    check(std::abs(after - target) <= thumb.width,
          "Range rtl: the dragged thumb stays under the pointer: thumb " + std::to_string(after) +
              ", pointer " + std::to_string(target) + ", value " + aria(*slider, "aria-valuenow"));
}

void test_resizable_rtl() {
    Mounted<gallery::LayoutPage> f(true);
    ui::Node* handle = f.by_role("slider", "Panel width");
    if (handle == nullptr) {
        check(false, "Resizable rtl: the page builds");
        return;
    }
    const Box box = f.by_class("tres-grip", handle)->world_bounds();
    f.drag(mid_x(box), mid_y(box), mid_x(box) - 40.0f, mid_y(box));
    expect(aria(*handle, "aria-valuenow"), "200",
           "Resizable rtl: a drag away from the panel grows it");
}

void test_resizable() {
    Mounted<gallery::LayoutPage> f;
    ui::Node* handle = f.by_role("slider", "Panel width");
    if (handle == nullptr) {
        check(false, "Resizable: the page builds");
        return;
    }
    const Box box = f.by_class("tres-grip", handle)->world_bounds();
    f.drag(mid_x(box), mid_y(box), mid_x(box) + 40.0f, mid_y(box));
    expect(aria(*handle, "aria-valuenow"), "200", "Resizable: a drag on the grip");
}

// A disabled ColorPicker's sliders are pressed on their thumbs and bars like any other.
void test_disabled_picker() {
    Mounted<gallery::PickersPage> f;
    ui::Node* hue = f.by_role("slider", "Locked hue");
    if (hue == nullptr) {
        check(false, "ColorPicker: the page builds");
        return;
    }
    const std::string before = aria(*hue, "aria-valuenow");
    const Box box = hue->world_bounds();
    f.press_at(box.x + box.width * 0.9f, mid_y(box));
    f.drag(box.x + 4.0f, mid_y(box), box.x + box.width * 0.7f, mid_y(box));
    expect(aria(*hue, "aria-valuenow"), before, "Slider: a disabled one ignores the pointer");
}

void test_column_resize() {
    Mounted<gallery::DataGridPage> f;
    ui::Node* grip = f.by_role("separator", "Resize Name");
    if (grip == nullptr) {
        check(false, "DataGrid: the page builds");
        return;
    }
    const std::string before = aria(*grip, "aria-valuenow");
    const Box box = grip->world_bounds();
    f.drag(mid_x(box), mid_y(box), mid_x(box) + 30.0f, mid_y(box));
    expect(aria(*grip, "aria-valuenow"), std::to_string(std::stoi(before) + 30),
           "DataGrid: the column grip drags");
}

} // namespace

int main() {
    test_range_slider_press();
    test_range_slider_drag();
    test_range_slider_rtl();
    test_range();
    test_range_rtl();
    test_resizable();
    test_resizable_rtl();
    test_disabled_picker();
    test_column_resize();
    if (wavec::failures != 0) {
        std::cerr << wavec::failures << " failure(s)\n";
        return 1;
    }
    return 0;
}
