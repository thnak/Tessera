// SPDX-License-Identifier: MIT
//
// Yoga caches "no absolutely positioned descendant" on a clean node so layout stops walking every
// static subtree for them (third_party/yoga local patch, docs/specs/dependencies.md). The cache
// must drop when a deep node turns absolute, turns static again, or an absolute child is added or
// removed below nodes earlier passes had already cleared. Every pass of one long-lived engine
// (retained tree, caches warm) is compared box for box with a fresh engine's first pass over the
// same input.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/layout/layout_signature.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <utility>
#include <vector>

namespace {

using tessera::ui::layout::LayoutEngine;
using tessera::ui::layout::LayoutInput;
using tessera::ui::layout::LayoutResult;
using tessera::ui::layout::LayoutViewport;
using tessera::ui::style::ComputedStyle;

ComputedStyle style(std::initializer_list<std::pair<const char*, const char*>> values) {
    ComputedStyle result;
    for (const auto& [property, value] : values) {
        result.set(property, value);
    }
    return result;
}

LayoutInput node(std::uint64_t id, ComputedStyle computed, std::vector<LayoutInput> children = {}) {
    LayoutInput result;
    result.id = id;
    result.style = std::move(computed);
    result.children = std::move(children);
    return result;
}

// Stamps the subtree signatures the way a caller that retains its input does.
void stamp(LayoutInput& root, const LayoutViewport& viewport) {
    tessera::ui::layout::LayoutSignatureBuilder builder(viewport);
    const auto visit = [&builder](auto&& self, LayoutInput& input) -> void {
        builder.enter(input);
        for (LayoutInput& child : input.children) {
            self(self, child);
        }
        input.subtree_signature = builder.leave(input.children.size());
    };
    visit(visit, root);
}

bool same_boxes(const LayoutResult& warm, const LayoutResult& fresh, int step) {
    bool same = warm.boxes.size() == fresh.boxes.size();
    for (std::size_t i = 0; same && i < warm.boxes.size(); ++i) {
        const auto& a = warm.boxes[i];
        const auto& b = fresh.boxes[i];
        same = a.id == b.id && std::abs(a.bounds.x - b.bounds.x) <= 0.01f &&
               std::abs(a.bounds.y - b.bounds.y) <= 0.01f &&
               std::abs(a.bounds.width - b.bounds.width) <= 0.01f &&
               std::abs(a.bounds.height - b.bounds.height) <= 0.01f;
        if (!same) {
            tessera::testing::err() << "layout_absolute_cache: step " << step << " box id " << a.id
                                    << " warm " << a.bounds.x << "," << a.bounds.y << " fresh "
                                    << b.bounds.x << "," << b.bounds.y << "\n";
        }
    }
    if (warm.boxes.size() != fresh.boxes.size()) {
        tessera::testing::err() << "layout_absolute_cache: step " << step << " box count differs\n";
    }
    return same;
}

LayoutInput page(const char* deep_position, bool extra_absolute) {
    std::vector<LayoutInput> inner;
    inner.push_back(node(4, style({{"position", deep_position},
                                   {"left", "10px"},
                                   {"top", "7px"},
                                   {"width", "30px"},
                                   {"height", "15px"}})));
    if (extra_absolute) {
        inner.push_back(node(9, style({{"position", "absolute"},
                                       {"right", "5px"},
                                       {"bottom", "3px"},
                                       {"width", "12px"},
                                       {"height", "12px"}})));
    }
    LayoutInput middle = node(
        3, style({{"display", "flex"}, {"width", "200px"}, {"height", "60px"}}), std::move(inner));
    LayoutInput outer =
        node(2, style({{"display", "flex"}, {"width", "300px"}, {"height", "90px"}}), {});
    outer.children.push_back(std::move(middle));
    return node(1, style({{"display", "flex"}, {"width", "600px"}, {"height", "200px"}}),
                {std::move(outer)});
}

} // namespace

int main() {
    const LayoutViewport viewport{600.0f, 200.0f};
    LayoutEngine warm_engine;
    int step = 0;
    const auto check = [&](LayoutInput scene) {
        stamp(scene, viewport);
        // Twice: the second pass runs with every clean subtree's cache populated.
        for (int pass = 0; pass < 2; ++pass) {
            LayoutEngine fresh_engine;
            if (!same_boxes(warm_engine.layout(scene, viewport),
                            fresh_engine.layout(scene, viewport), step++)) {
                return false;
            }
        }
        return true;
    };
    if (!check(page("static", false)) || !check(page("absolute", false)) ||
        !check(page("static", false)) || !check(page("static", true)) ||
        !check(page("absolute", true)) || !check(page("static", false))) {
        return 1;
    }
    tessera::testing::out() << "layout_absolute_cache: ok\n";
    return 0;
}
