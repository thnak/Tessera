// SPDX-License-Identifier: MIT

#include "chart_sankey_internal.hpp"
#include "tessera/ui/chart/chart_sankey.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_map>
#include <utility>

namespace tessera::ui::chart {
namespace sankey_detail {

void build_adjacency(Work& w) {
    const std::size_t n = w.node_input.size();
    w.in_edges.assign(n, {});
    w.out_edges.assign(n, {});
    w.in_value.assign(n, 0.0);
    w.out_value.assign(n, 0.0);
    for (std::size_t e = 0; e < w.edges.size(); ++e) {
        const Edge& edge = w.edges[e];
        w.out_edges[edge.source].push_back(e);
        w.in_edges[edge.target].push_back(e);
        w.out_value[edge.source] += edge.value;
        w.in_value[edge.target] += edge.value;
    }
    w.value.resize(n);
    for (std::size_t v = 0; v < n; ++v) {
        w.value[v] = std::max(w.in_value[v], w.out_value[v]);
    }
}

void assign_layers(Work& w, SankeyAlign align) {
    const std::size_t n = w.node_input.size();
    std::vector<int> indegree(n, 0);
    for (const Edge& e : w.edges) {
        if (!e.back) {
            ++indegree[e.target];
        }
    }
    std::vector<std::size_t> order;
    order.reserve(n);
    for (std::size_t v = 0; v < n; ++v) {
        if (indegree[v] == 0) {
            order.push_back(v);
        }
    }
    w.layer.assign(n, 0);
    for (std::size_t head = 0; head < order.size(); ++head) {
        const std::size_t v = order[head];
        for (const std::size_t e : w.out_edges[v]) {
            const Edge& edge = w.edges[e];
            if (edge.back) {
                continue;
            }
            w.layer[edge.target] = std::max(w.layer[edge.target], w.layer[v] + 1);
            if (--indegree[edge.target] == 0) {
                order.push_back(edge.target);
            }
        }
    }
    std::vector<int> height(n, 0); // longest path to a sink
    for (std::size_t i = order.size(); i-- > 0;) {
        const std::size_t v = order[i];
        for (const std::size_t e : w.out_edges[v]) {
            if (!w.edges[e].back) {
                height[v] = std::max(height[v], height[w.edges[e].target] + 1);
            }
        }
    }
    int max_layer = 0;
    for (const int l : w.layer) {
        max_layer = std::max(max_layer, l);
    }
    const auto has_dag_edge = [&](const std::vector<std::size_t>& list) {
        return std::ranges::any_of(list, [&](std::size_t e) { return !w.edges[e].back; });
    };
    for (std::size_t v = 0; v < n; ++v) {
        const bool has_out = has_dag_edge(w.out_edges[v]);
        const bool has_in = has_dag_edge(w.in_edges[v]);
        switch (align) {
        case SankeyAlign::Left:
            break;
        case SankeyAlign::Right:
            w.layer[v] = max_layer - height[v];
            break;
        case SankeyAlign::Justify:
            if (!has_out) {
                w.layer[v] = max_layer;
            }
            break;
        case SankeyAlign::Center:
            if (!has_in && has_out) {
                int nearest = max_layer;
                for (const std::size_t e : w.out_edges[v]) {
                    if (!w.edges[e].back) {
                        nearest = std::min(nearest, w.layer[w.edges[e].target]);
                    }
                }
                w.layer[v] = nearest - 1;
            }
            break;
        }
    }
    w.layer_count = n == 0 ? 0 : max_layer + 1;
}

} // namespace sankey_detail

namespace {

using sankey_detail::Edge;
using sankey_detail::Work;

void report(std::vector<SankeyDiagnostic>& out, std::string_view code, std::string path,
            std::string message) {
    out.push_back(SankeyDiagnostic{code, std::move(path), std::move(message)});
}

std::string at(const char* name, std::size_t index, const char* field = nullptr) {
    std::string s = std::string(name) + "[" + std::to_string(index) + "]";
    if (field != nullptr) {
        s += std::string(".") + field;
    }
    return s;
}

// Drops duplicate ids, unknown ids, self links and bad values; every drop is a diagnostic.
void collect(const SankeyData& data, Work& w, std::vector<SankeyDiagnostic>& diags) {
    std::unordered_map<std::string_view, std::size_t> by_id;
    by_id.reserve(data.nodes.size());
    for (std::size_t i = 0; i < data.nodes.size(); ++i) {
        if (!by_id.emplace(data.nodes[i].id, w.node_input.size()).second) {
            report(diags, kChartSankeyDuplicateId, at("nodes", i, "id"),
                   "node id '" + data.nodes[i].id + "' is already used; this node is ignored");
            continue;
        }
        w.node_input.push_back(i);
    }
    for (std::size_t i = 0; i < data.links.size(); ++i) {
        const SankeyLink& link = data.links[i];
        const auto s = by_id.find(link.source);
        const auto t = by_id.find(link.target);
        if (s == by_id.end() || t == by_id.end()) {
            const bool source_bad = s == by_id.end();
            report(diags, kChartSankeyUnknownNode, at("links", i, source_bad ? "source" : "target"),
                   "link refers to node id '" + (source_bad ? link.source : link.target) +
                       "', which does not exist; this link is ignored");
            continue;
        }
        if (s->second == t->second) {
            report(diags, kChartSankeySelfLink, at("links", i),
                   "a link from a node to itself is not drawn; this link is ignored");
            continue;
        }
        if (!std::isfinite(link.value) || link.value < 0.0) {
            report(diags, kChartSankeyValue, at("links", i, "value"),
                   "link value must be finite and not negative; this link is ignored");
            continue;
        }
        w.edges.push_back(Edge{i, s->second, t->second, link.value, false});
    }
}

// Iterative depth-first search in node order and link order: an edge into a node still on the
// stack closes a cycle. Deterministic, so the same input always loses the same edges.
void mark_back_edges(Work& w) {
    const std::size_t n = w.node_input.size();
    std::vector<std::vector<std::size_t>> out(n);
    for (std::size_t e = 0; e < w.edges.size(); ++e) {
        out[w.edges[e].source].push_back(e);
    }
    std::vector<std::uint8_t> state(n, 0); // 0 new, 1 on the stack, 2 done
    std::vector<std::pair<std::size_t, std::size_t>> stack;
    for (std::size_t root = 0; root < n; ++root) {
        if (state[root] != 0) {
            continue;
        }
        state[root] = 1;
        stack.emplace_back(root, 0);
        while (!stack.empty()) {
            const std::size_t v = stack.back().first;
            const std::size_t k = stack.back().second++;
            if (k >= out[v].size()) {
                state[v] = 2;
                stack.pop_back();
                continue;
            }
            const std::size_t e = out[v][k];
            const std::size_t t = w.edges[e].target;
            if (state[t] == 1) {
                w.edges[e].back = true;
            } else if (state[t] == 0) {
                state[t] = 1;
                stack.emplace_back(t, 0);
            }
        }
    }
}

} // namespace

SankeyLayout layout_sankey(const SankeyData& data, const SankeyOptions& options) {
    SankeyLayout out;
    Work w;
    collect(data, w, out.diagnostics);
    mark_back_edges(w);
    for (const Edge& e : w.edges) {
        if (e.back) {
            report(out.diagnostics, kChartSankeyCycle, at("links", e.input_index),
                   options.loop_back_edges ? "this link closes a cycle; it is drawn as a loop"
                                           : "this link closes a cycle; it is ignored");
        }
    }
    if (!options.loop_back_edges) {
        std::erase_if(w.edges, [](const Edge& e) { return e.back; });
    }
    sankey_detail::build_adjacency(w);
    sankey_detail::assign_layers(w, options.align);
    sankey_detail::order_columns(w, std::min(options.order_sweeps, kMaxSankeyOrderSweeps));
    sankey_detail::place_vertical(w, options);
    std::vector<float> source_y;
    std::vector<float> target_y;
    sankey_detail::stack_links(w, source_y, target_y);

    const std::size_t n = w.node_input.size();
    const float node_width = std::max(options.node_width, 0.0f);
    const float span = std::max(options.width - node_width, 0.0f);
    out.layer_count = w.layer_count;
    out.scale = w.scale;
    out.nodes.reserve(n);
    for (std::size_t v = 0; v < n; ++v) {
        const SankeyNode& src = data.nodes[w.node_input[v]];
        SankeyNodeLayout node;
        node.input_index = w.node_input[v];
        node.id = src.id;
        node.label = src.label;
        node.color = src.color;
        node.layer = w.layer[v];
        node.value = w.value[v];
        node.in_value = w.in_value[v];
        node.out_value = w.out_value[v];
        node.x = w.layer_count > 1
                     ? span * static_cast<float>(w.layer[v]) / static_cast<float>(w.layer_count - 1)
                     : 0.0f;
        node.y = w.y[v];
        node.width = node_width;
        node.height = w.h[v];
        out.nodes.push_back(std::move(node));
    }
    out.links.reserve(w.edges.size());
    for (std::size_t e = 0; e < w.edges.size(); ++e) {
        const Edge& edge = w.edges[e];
        out.links.push_back(SankeyLinkLayout{edge.input_index, edge.source, edge.target, edge.value,
                                             static_cast<float>(edge.value) * w.scale, source_y[e],
                                             target_y[e], edge.back});
    }
    return out;
}

} // namespace tessera::ui::chart
