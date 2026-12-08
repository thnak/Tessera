// SPDX-License-Identifier: MIT
//
// Sankey layout passes after layering: barycentric ordering, vertical relaxation, link stacking.
// Every loop is bounded by the options and every tie is broken by index, so the result is
// deterministic.

#include "chart_sankey_internal.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace tessera::ui::chart::sankey_detail {
namespace {

void refresh_rank(const Work& w, std::vector<double>& rank) {
    for (const std::vector<std::size_t>& col : w.columns) {
        for (std::size_t i = 0; i < col.size(); ++i) {
            rank[col[i]] = (static_cast<double>(i) + 0.5) / static_cast<double>(col.size());
        }
    }
}

// Weighted mean of `pos` over the node's non-loop edges on one side; `fallback` without any.
double mean_of_neighbours(const Work& w, std::size_t v, bool incoming,
                          const std::vector<double>& pos, double fallback) {
    double sum = 0.0;
    double weight = 0.0;
    for (const std::size_t e : incoming ? w.in_edges[v] : w.out_edges[v]) {
        const Edge& edge = w.edges[e];
        if (edge.back) {
            continue;
        }
        sum += edge.value * pos[incoming ? edge.source : edge.target];
        weight += edge.value;
    }
    return weight > 0.0 ? sum / weight : fallback;
}

// Pushes overlapping nodes of a column apart (down first, then back up from the bottom edge).
void resolve_column(const Work& w, std::vector<std::size_t>& col, std::vector<float>& y,
                    float height, float padding) {
    std::ranges::stable_sort(col, [&](std::size_t a, std::size_t b) { return y[a] < y[b]; });
    float cursor = 0.0f;
    for (const std::size_t v : col) {
        y[v] = std::max(y[v], cursor);
        cursor = y[v] + w.h[v] + padding;
    }
    float limit = height;
    for (std::size_t i = col.size(); i-- > 0;) {
        const std::size_t v = col[i];
        if (y[v] + w.h[v] > limit) {
            y[v] = std::max(limit - w.h[v], 0.0f);
        }
        limit = y[v] - padding;
    }
}

} // namespace

void order_columns(Work& w, std::uint32_t sweeps) {
    const std::size_t n = w.node_input.size();
    w.columns.assign(static_cast<std::size_t>(w.layer_count), {});
    for (std::size_t v = 0; v < n; ++v) {
        w.columns[static_cast<std::size_t>(w.layer[v])].push_back(v);
    }
    std::vector<double> rank(n, 0.0);
    refresh_rank(w, rank);
    std::vector<std::pair<double, std::size_t>> keyed;
    const auto sweep = [&](bool forward) {
        const int count = w.layer_count;
        for (int step = 0; step < count; ++step) {
            const auto layer = static_cast<std::size_t>(forward ? step : count - 1 - step);
            std::vector<std::size_t>& col = w.columns[layer];
            keyed.clear();
            for (const std::size_t v : col) {
                keyed.emplace_back(mean_of_neighbours(w, v, forward, rank, rank[v]), v);
            }
            std::ranges::stable_sort(
                keyed, [](const auto& a, const auto& b) { return a.first < b.first; });
            for (std::size_t i = 0; i < col.size(); ++i) {
                col[i] = keyed[i].second;
                rank[col[i]] = (static_cast<double>(i) + 0.5) / static_cast<double>(col.size());
            }
        }
    };
    for (std::uint32_t s = 0; s < sweeps; ++s) {
        sweep(true);
        sweep(false);
    }
}

void place_vertical(Work& w, const SankeyOptions& options) {
    const std::size_t n = w.node_input.size();
    const float height = std::isfinite(options.height) ? std::max(options.height, 0.0f) : 0.0f;
    std::size_t widest = 0;
    for (const auto& col : w.columns) {
        widest = std::max(widest, col.size());
    }
    float padding =
        std::isfinite(options.node_padding) ? std::max(options.node_padding, 0.0f) : 0.0f;
    if (widest > 1) {
        padding = std::min(
            padding, 0.5f * height / static_cast<float>(widest - 1)); // always leave room for nodes
    }
    float scale = std::numeric_limits<float>::infinity();
    for (const auto& col : w.columns) {
        double sum = 0.0;
        for (const std::size_t v : col) {
            sum += w.value[v];
        }
        if (sum > 0.0) {
            const double room =
                static_cast<double>(height) - static_cast<double>(col.size() - 1) * padding;
            scale = std::min(scale, static_cast<float>(room / sum));
        }
    }
    w.scale = std::isfinite(scale) ? std::max(scale, 0.0f) : 0.0f;
    w.h.assign(n, 0.0f);
    w.y.assign(n, 0.0f);
    for (std::size_t v = 0; v < n; ++v) {
        w.h[v] = static_cast<float>(w.value[v]) * w.scale;
    }
    for (const auto& col : w.columns) {
        float total = static_cast<float>(col.size() > 0 ? col.size() - 1 : 0) * padding;
        for (const std::size_t v : col) {
            total += w.h[v];
        }
        float cursor = std::max((height - total) * 0.5f, 0.0f);
        for (const std::size_t v : col) {
            w.y[v] = cursor;
            cursor += w.h[v] + padding;
        }
    }
    std::vector<double> center(n, 0.0);
    const auto pull = [&](std::size_t layer, bool incoming, double alpha) {
        std::vector<std::size_t>& col = w.columns[layer];
        for (const std::size_t v : col) {
            center[v] = static_cast<double>(w.y[v]) + 0.5 * w.h[v];
        }
        for (const std::size_t v : col) {
            const double target = mean_of_neighbours(w, v, incoming, center, center[v]);
            w.y[v] += static_cast<float>((target - center[v]) * alpha);
        }
        resolve_column(w, col, w.y, height, padding);
        for (const std::size_t v : col) {
            center[v] = static_cast<double>(w.y[v]) + 0.5 * w.h[v];
        }
    };
    const std::uint32_t rounds = std::min(options.relax_iterations, kMaxSankeyRelaxIterations);
    for (std::uint32_t i = 0; i < rounds; ++i) {
        const double alpha = std::pow(0.99, static_cast<double>(i));
        for (std::size_t layer = 0; layer < w.columns.size(); ++layer) {
            for (const std::size_t v : w.columns[layer]) {
                center[v] = static_cast<double>(w.y[v]) + 0.5 * w.h[v];
            }
        }
        for (int layer = w.layer_count - 2; layer >= 0; --layer) {
            pull(static_cast<std::size_t>(layer), false, alpha);
        }
        for (int layer = 1; layer < w.layer_count; ++layer) {
            pull(static_cast<std::size_t>(layer), true, alpha);
        }
    }
}

void stack_links(const Work& w, std::vector<float>& source_y, std::vector<float>& target_y) {
    source_y.assign(w.edges.size(), 0.0f);
    target_y.assign(w.edges.size(), 0.0f);
    std::vector<std::size_t> list;
    const auto mid = [&](std::size_t v) { return w.y[v] + 0.5f * w.h[v]; };
    for (std::size_t v = 0; v < w.node_input.size(); ++v) {
        list = w.out_edges[v];
        std::ranges::stable_sort(list, [&](std::size_t a, std::size_t b) {
            return mid(w.edges[a].target) < mid(w.edges[b].target);
        });
        float cursor = w.y[v];
        for (const std::size_t e : list) {
            source_y[e] = cursor;
            cursor += static_cast<float>(w.edges[e].value) * w.scale;
        }
        list = w.in_edges[v];
        std::ranges::stable_sort(list, [&](std::size_t a, std::size_t b) {
            return mid(w.edges[a].source) < mid(w.edges[b].source);
        });
        cursor = w.y[v];
        for (const std::size_t e : list) {
            target_y[e] = cursor;
            cursor += static_cast<float>(w.edges[e].value) * w.scale;
        }
    }
}

} // namespace tessera::ui::chart::sankey_detail
