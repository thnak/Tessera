// SPDX-License-Identifier: MIT
//
// Support for the layout-animation lavapipe golden test (element-transitions-v1.md section 3.7,
// issue #1809): constants, scene builder, fixed-tick capture and the per-row pixel proofs. Kept in
// a header so the contact-sheet test stays under the file-size target.

#pragma once

#include "tessera/app/host.hpp"
#include "tessera/app/window_capture.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace layout_animation_golden {

using tessera::ui::Node;

constexpr std::uint32_t kCellW = 160;
constexpr std::uint32_t kCellH = 120;
constexpr std::uint32_t kColumns = 5;
constexpr std::uint32_t kRows = 5;
constexpr std::uint32_t kWidth = kCellW * kColumns;
constexpr std::uint32_t kHeight = kCellH * kRows;
constexpr double kStep = 0.05;

constexpr std::string_view kCss = R"(
.root { background-color: #ffffff; }
.stack { display: flex; flex-direction: column; width: 130px; height: 120px; }
.item { height: 24px; layout-animation: position; }
.red { background-color: #e04040; }
.green { background-color: #40c060; }
.blue { background-color: #4070e0; }
.yellow { background-color: #e0c040; }
.grow { height: 24px; layout-animation: size; background-color: #e04040; }
.tall { height: 80px; }
.row { height: 20px; background-color: #4070e0; }
.open { height: 80px; layout-animation: size; background-color: #40c060; }
.shut { height: 0px; }
.all { height: 24px; layout-animation: all; background-color: #e0c040; }
.big { height: 64px; background-color: #40c060; }
)";

inline int failures = 0;
inline bool capture_unavailable = false;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "layout_animation_golden: " << message << "\n";
    }
    return condition;
}

struct Scene {
    Scene() {
        root.set_element_kind("View");
        root.set_class_name("root");
        auto node = std::make_unique<Node>(next_id++);
        node->set_element_kind("View");
        node->set_class_name("stack");
        stack = &root.add_child(std::move(node));
    }

    Node& add(const char* classes) {
        auto node = std::make_unique<Node>(next_id++);
        node->set_element_kind("View");
        node->set_class_name(classes);
        return stack->add_child(std::move(node));
    }

    Node root{1};
    Node* stack = nullptr;
    std::uint64_t next_id = 2;
};

std::optional<std::vector<tessera::app::CapturedFrame>>
run_row(Scene& scene, bool low_power, const std::function<void(Scene&, std::uint32_t)>& before) {
    tessera::app::CaptureOptions options;
    options.width = kCellW;
    options.height = kCellH;
    options.font_path = TESSERA_TEST_FONT;
    if (low_power) {
        options.configure_host = [](tessera::app::AppHost& host) { host.set_low_power(true); };
    }
    std::vector<tessera::app::CapturedFrame> frames;
    const auto produced = tessera::app::capture_sequence(
        scene.root, kCss, options, kColumns, kStep,
        [&](std::uint32_t index) {
            if (before) {
                before(scene, index);
            }
        },
        [&](const tessera::app::CapturedFrame& frame) { frames.push_back(frame); });
    if (!produced.has_value() || frames.size() != kColumns) {
        capture_unavailable = true;
        return std::nullopt;
    }
    return frames;
}

std::array<int, 3> sample(const tessera::app::CapturedFrame& frame, std::uint32_t x,
                          std::uint32_t y) {
    const std::size_t at = (static_cast<std::size_t>(y) * frame.width + x) * 4;
    return {frame.rgba[at], frame.rgba[at + 1], frame.rgba[at + 2]};
}

bool white(const std::array<int, 3>& pixel) {
    return pixel[0] > 245 && pixel[1] > 245 && pixel[2] > 245;
}

bool red(const std::array<int, 3>& pixel) {
    return pixel[0] > 180 && pixel[1] < 120 && pixel[2] < 120;
}

bool green(const std::array<int, 3>& pixel) {
    return pixel[1] > 140 && pixel[0] < 120 && pixel[2] < 150;
}

bool blue(const std::array<int, 3>& pixel) {
    return pixel[2] > 170 && pixel[0] < 130 && pixel[1] < 170;
}

bool yellow(const std::array<int, 3>& pixel) {
    return pixel[0] > 180 && pixel[1] > 150 && pixel[2] < 120;
}

// Row 0: removal FLIP.
std::optional<std::vector<tessera::app::CapturedFrame>> removal_row() {
    Scene scene;
    Node& a = scene.add("item red");
    Node& b = scene.add("item green");
    Node& c = scene.add("item blue");
    Node& d = scene.add("item yellow");
    (void)b;
    (void)c;
    (void)d;
    return run_row(scene, false, [&](Scene& s, std::uint32_t index) {
        if (index == 0) {
            (void)s.stack->remove_child(a);
        }
    });
}

bool check_removal(const std::vector<tessera::app::CapturedFrame>& frames) {
    bool ok = true;
    ok = expect(white(sample(frames[0], 20, 8)) && green(sample(frames[0], 20, 36)) &&
                    blue(sample(frames[0], 20, 60)) && yellow(sample(frames[0], 20, 84)),
                "removal frame 0 draws the old positions with the removed item gone") &&
         ok;
    ok = expect(white(sample(frames[2], 20, 2)) && green(sample(frames[2], 20, 10)) &&
                    yellow(sample(frames[2], 20, 68)),
                "removal frame 2 is mid slide") &&
         ok;
    ok = expect(green(sample(frames[4], 20, 12)) && blue(sample(frames[4], 20, 36)) &&
                    yellow(sample(frames[4], 20, 60)) && white(sample(frames[4], 20, 90)),
                "removal frame 4 lands on the final layout") &&
         ok;
    return ok;
}

// Row 1: keyed reorder (third item moved to the front).
std::optional<std::vector<tessera::app::CapturedFrame>> reorder_row() {
    Scene scene;
    Node& a = scene.add("item red");
    Node& b = scene.add("item green");
    Node& c = scene.add("item blue");
    (void)a;
    (void)b;
    return run_row(scene, false, [&](Scene& s, std::uint32_t index) {
        if (index == 0) {
            std::unique_ptr<Node> moved = s.stack->remove_child(c);
            (void)s.stack->insert_child(0, std::move(moved));
        }
    });
}

bool check_reorder(const std::vector<tessera::app::CapturedFrame>& frames) {
    bool ok = true;
    ok = expect(red(sample(frames[0], 20, 12)) && green(sample(frames[0], 20, 36)) &&
                    blue(sample(frames[0], 20, 60)),
                "reorder frame 0 draws the old order") &&
         ok;
    ok = expect(white(sample(frames[2], 20, 12)) && green(sample(frames[2], 20, 45)),
                "reorder frame 2 is mid slide") &&
         ok;
    ok = expect(blue(sample(frames[4], 20, 12)) && red(sample(frames[4], 20, 36)) &&
                    green(sample(frames[4], 20, 60)),
                "reorder frame 4 lands on the new order") &&
         ok;
    return ok;
}

// Row 2: size grow with sibling reflow.
std::optional<std::vector<tessera::app::CapturedFrame>> grow_row() {
    Scene scene;
    Node& item = scene.add("grow");
    Node& sibling = scene.add("row");
    (void)sibling;
    return run_row(scene, false, [&](Scene&, std::uint32_t index) {
        if (index == 0) {
            item.set_class_name("grow tall");
        }
    });
}

bool check_grow(const std::vector<tessera::app::CapturedFrame>& frames) {
    bool ok = true;
    ok = expect(red(sample(frames[0], 20, 12)) && blue(sample(frames[0], 20, 34)) &&
                    white(sample(frames[0], 20, 60)),
                "grow frame 0 shows the old height") &&
         ok;
    ok = expect(red(sample(frames[2], 20, 50)) && blue(sample(frames[2], 20, 70)) &&
                    white(sample(frames[2], 20, 88)),
                "grow frame 2 reflows the sibling with the tweened height") &&
         ok;
    ok = expect(red(sample(frames[4], 20, 40)) && blue(sample(frames[4], 20, 90)),
                "grow frame 4 reaches the natural height") &&
         ok;
    return ok;
}

// Row 3: collapse to zero height with sibling reflow.
std::optional<std::vector<tessera::app::CapturedFrame>> collapse_row() {
    Scene scene;
    Node& item = scene.add("open");
    Node& sibling = scene.add("row");
    (void)sibling;
    return run_row(scene, false, [&](Scene&, std::uint32_t index) {
        if (index == 0) {
            item.set_class_name("open shut");
        }
    });
}

bool check_collapse(const std::vector<tessera::app::CapturedFrame>& frames) {
    bool ok = true;
    ok = expect(green(sample(frames[0], 20, 40)) && blue(sample(frames[0], 20, 90)) &&
                    white(sample(frames[0], 20, 110)),
                "collapse frame 0 shows the open height") &&
         ok;
    ok = expect(green(sample(frames[2], 20, 10)) && blue(sample(frames[2], 20, 35)) &&
                    white(sample(frames[2], 20, 60)),
                "collapse frame 2 follows the shrinking edge") &&
         ok;
    ok = expect(blue(sample(frames[4], 20, 10)) && white(sample(frames[4], 20, 40)),
                "collapse frame 4 lands with the node at zero height") &&
         ok;
    return ok;
}

// Row 4: low power keeps the position slide and snaps the size change.
std::optional<std::vector<tessera::app::CapturedFrame>> low_power_row() {
    Scene scene;
    Node& a = scene.add("all");
    Node& b = scene.add("all");
    (void)a;
    return run_row(scene, true, [&](Scene& s, std::uint32_t index) {
        if (index == 0) {
            (void)s.stack->remove_child(a);
            b.set_class_name("all big");
        }
    });
}

bool check_low_power(const std::vector<tessera::app::CapturedFrame>& frames) {
    bool ok = true;
    ok = expect(white(sample(frames[0], 20, 10)) && green(sample(frames[0], 20, 40)) &&
                    green(sample(frames[0], 20, 80)),
                "low power frame 0 slides from the old row with the height already snapped") &&
         ok;
    ok = expect(white(sample(frames[2], 20, 2)) && green(sample(frames[2], 20, 12)) &&
                    green(sample(frames[2], 20, 60)) && white(sample(frames[2], 20, 80)),
                "low power frame 2 is mid slide with the snapped height") &&
         ok;
    ok = expect(green(sample(frames[4], 20, 10)) && green(sample(frames[4], 20, 40)) &&
                    white(sample(frames[4], 20, 80)),
                "low power frame 4 settles on the final layout") &&
         ok;
    return ok;
}

} // namespace layout_animation_golden
