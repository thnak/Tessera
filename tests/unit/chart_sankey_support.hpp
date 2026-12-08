// SPDX-License-Identifier: MIT
//
// Shared fixtures of the Sankey tests: the expect helper, graph builders and layout comparisons.

#pragma once

#include "tessera/ui/chart/chart_sankey.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <string>
#include <vector>

namespace tessera::test::sankey {

namespace chart = tessera::ui::chart;

inline int g_failures = 0;

inline void expect(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
}

inline bool near(double a, double b, double tol = 1e-3) {
    return std::fabs(a - b) <= tol;
}

inline chart::SankeyData graph(std::initializer_list<const char*> ids,
                               std::initializer_list<chart::SankeyLink> links) {
    chart::SankeyData data;
    for (const char* id : ids) {
        data.nodes.push_back({id, id, {10, 20, 30, 255}});
    }
    data.links.assign(links.begin(), links.end());
    return data;
}

inline chart::SankeyOptions options(float width = 400.0f, float height = 200.0f) {
    chart::SankeyOptions o;
    o.width = width;
    o.height = height;
    return o;
}

inline const chart::SankeyNodeLayout* node_of(const chart::SankeyLayout& l, const char* id) {
    for (const chart::SankeyNodeLayout& n : l.nodes) {
        if (n.id == id) {
            return &n;
        }
    }
    return nullptr;
}

inline int layer_of(const chart::SankeyLayout& l, const char* id) {
    const chart::SankeyNodeLayout* n = node_of(l, id);
    return n != nullptr ? n->layer : -1;
}

inline bool same_layout(const chart::SankeyLayout& a, const chart::SankeyLayout& b) {
    if (a.nodes.size() != b.nodes.size() || a.links.size() != b.links.size() ||
        a.scale != b.scale || a.layer_count != b.layer_count) {
        return false;
    }
    for (std::size_t i = 0; i < a.nodes.size(); ++i) {
        const auto& p = a.nodes[i];
        const auto& q = b.nodes[i];
        if (p.id != q.id || p.layer != q.layer || p.x != q.x || p.y != q.y || p.width != q.width ||
            p.height != q.height) {
            return false;
        }
    }
    for (std::size_t i = 0; i < a.links.size(); ++i) {
        const auto& p = a.links[i];
        const auto& q = b.links[i];
        if (p.source != q.source || p.target != q.target || p.width != q.width ||
            p.source_y != q.source_y || p.target_y != q.target_y || p.loop != q.loop) {
            return false;
        }
    }
    return true;
}

// Nodes inside [0, height] and, per layer, no two overlapping (padding is not checked here).
inline bool packed(const chart::SankeyLayout& l, float height) {
    std::vector<const chart::SankeyNodeLayout*> sorted;
    for (const auto& n : l.nodes) {
        if (n.y < -1e-3f || n.y + n.height > height + 1e-2f) {
            return false;
        }
        sorted.push_back(&n);
    }
    std::ranges::sort(sorted, [](const auto* a, const auto* b) {
        return a->layer != b->layer ? a->layer < b->layer : a->y < b->y;
    });
    for (std::size_t i = 1; i < sorted.size(); ++i) {
        if (sorted[i]->layer == sorted[i - 1]->layer &&
            sorted[i]->y < sorted[i - 1]->y + sorted[i - 1]->height - 1e-3f) {
            return false;
        }
    }
    return true;
}

} // namespace tessera::test::sankey
