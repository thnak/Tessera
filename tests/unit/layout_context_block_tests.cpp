// SPDX-License-Identifier: MIT
//
// ADR-143 slice 4: the block formatting context through the context engine. Block children stack
// vertically, fill the inline axis, centre through auto margins, never shrink on the block axis,
// and `display: contents` hosts are looked through (their children join the block stack).

#include "context/context_engine.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/text/text_measure.hpp"
#include "tessera/ui/text/text_measure_cache.hpp"

#include <cstdint>
#include <initializer_list>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace tessera::ui::layout;
using tessera::ui::layout::ctx::ContextEngine;
using tessera::ui::text::StubTextMeasurer;
using tessera::ui::text::TextMeasureCache;

using Props = std::initializer_list<std::pair<const char*, const char*>>;

int& failures() {
    static int count = 0;
    return count;
}

void check(bool condition, const char* message) {
    if (!condition) {
        ++failures();
        tessera::testing::err() << "layout_context_block: FAILED: " << message << "\n";
    }
}

LayoutInput box(Props props, std::vector<LayoutInput> children, std::uint64_t id) {
    LayoutInput input;
    input.id = id;
    for (const auto& [property, value] : props) {
        input.style.set(property, value);
    }
    input.children = std::move(children);
    return input;
}

LayoutInput contents(std::vector<LayoutInput> children, std::uint64_t id) {
    return box({{"display", "contents"}}, std::move(children), id);
}

struct Harness {
    std::shared_ptr<const StubTextMeasurer> measurer = std::make_shared<StubTextMeasurer>();
    TextMeasureCache cache{measurer, 1024};
    ContextEngine engine{cache};
};

void expect_box(const LayoutResult& result, std::size_t index, float x, float y, float width,
                float height, const char* message) {
    if (index >= result.boxes.size()) {
        check(false, message);
        return;
    }
    const rhi::Rect& bounds = result.boxes[index].bounds;
    const bool same =
        bounds.x == x && bounds.y == y && bounds.width == width && bounds.height == height;
    if (!same) {
        tessera::testing::err() << "layout_context_block: " << message << ": expected " << x << ","
                                << y << " " << width << "x" << height << " got " << bounds.x << ","
                                << bounds.y << " " << bounds.width << "x" << bounds.height << "\n";
    }
    check(same, message);
}

void block_children_stack_and_fill() {
    Harness harness;
    const LayoutResult result =
        harness.engine.layout(box({{"display", "block"}},
                                  {box({{"height", "30px"}}, {}, 2),
                                   box({{"height", "40px"}, {"width", "100px"}}, {}, 3)},
                                  1),
                              LayoutViewport{400.0f, 300.0f});
    check(result.boxes.size() == 3, "three boxes");
    expect_box(result, 0, 0.0f, 0.0f, 400.0f, 300.0f, "root fills the viewport");
    expect_box(result, 1, 0.0f, 0.0f, 400.0f, 30.0f, "first block child fills the width");
    expect_box(result, 2, 0.0f, 30.0f, 100.0f, 40.0f, "second child stacks below at its width");
}

void block_auto_margins_center() {
    Harness harness;
    const LayoutResult result = harness.engine.layout(box({{"display", "block"}},
                                                          {box({{"display", "block"},
                                                                {"max-width", "200px"},
                                                                {"margin-left", "auto"},
                                                                {"margin-right", "auto"},
                                                                {"height", "10px"}},
                                                               {}, 2)},
                                                          1),
                                                      LayoutViewport{400.0f, 300.0f});
    check(result.boxes.size() == 2, "two boxes");
    expect_box(result, 1, 100.0f, 0.0f, 200.0f, 10.0f, "auto margins centre the capped box");
}

void block_child_does_not_shrink() {
    Harness harness;
    const LayoutResult result = harness.engine.layout(
        box({{"display", "block"}, {"height", "100px"}}, {box({{"height", "300px"}}, {}, 2)}, 1),
        LayoutViewport{400.0f, 300.0f});
    check(result.boxes.size() == 2, "two boxes");
    expect_box(result, 0, 0.0f, 0.0f, 400.0f, 100.0f, "the block container keeps its height");
    expect_box(result, 1, 0.0f, 0.0f, 400.0f, 300.0f,
               "a block child overflows instead of shrinking");
}

void contents_flatten_in_block() {
    Harness harness;
    const LayoutResult result = harness.engine.layout(
        box({{"display", "block"}},
            {contents({box({{"height", "20px"}}, {}, 3), box({{"height", "30px"}}, {}, 4)}, 2),
             box({{"height", "10px"}}, {}, 5)},
            1),
        LayoutViewport{400.0f, 300.0f});
    check(result.boxes.size() == 5, "five boxes");
    expect_box(result, 0, 0.0f, 0.0f, 400.0f, 300.0f, "root");
    expect_box(result, 1, 0.0f, 0.0f, 0.0f, 0.0f, "the contents host has no box");
    expect_box(result, 2, 0.0f, 0.0f, 400.0f, 20.0f, "flattened child starts the stack");
    expect_box(result, 3, 0.0f, 20.0f, 400.0f, 30.0f, "the next flattened child follows");
    expect_box(result, 4, 0.0f, 50.0f, 400.0f, 10.0f, "the host's sibling follows the stack");
}

} // namespace

int main() {
    block_children_stack_and_fill();
    block_auto_margins_center();
    block_child_does_not_shrink();
    contents_flatten_in_block();
    if (failures() == 0) {
        tessera::testing::out() << "layout_context_block: ok\n";
    }
    return failures() == 0 ? 0 : 1;
}
