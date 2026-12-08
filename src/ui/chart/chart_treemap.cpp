// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_treemap.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace tessera::ui::chart {

namespace path = tessera::rendering::path;
using tessera::rendering::rhi::Rect;

namespace {

bool valid_value(double v) noexcept {
    return std::isfinite(v) && v > 0.0;
}

// Worst aspect ratio of a row of areas laid along a side of length `side`.
double worst_ratio(const std::vector<double>& areas, std::size_t first, std::size_t last,
                   double sum, double side) noexcept {
    double lo = areas[first];
    double hi = areas[first];
    for (std::size_t i = first; i < last; ++i) {
        lo = std::min(lo, areas[i]);
        hi = std::max(hi, areas[i]);
    }
    const double s2 = side * side;
    const double w2 = sum * sum;
    return std::max(s2 * hi / w2, w2 / (s2 * lo));
}

} // namespace

std::vector<Rect> squarify(const std::vector<double>& values, const Rect& area) {
    std::vector<Rect> out(values.size());
    std::vector<std::size_t> order;
    double total = 0.0;
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (valid_value(values[i])) {
            order.push_back(i);
            total += values[i];
        }
    }
    if (order.empty() || !(area.width > 0.0f) || !(area.height > 0.0f)) {
        return out;
    }
    std::stable_sort(order.begin(), order.end(),
                     [&](std::size_t a, std::size_t b) { return values[a] > values[b]; });
    const double scale = static_cast<double>(area.width) * area.height / total;
    std::vector<double> areas(order.size());
    for (std::size_t i = 0; i < order.size(); ++i) {
        areas[i] = values[order[i]] * scale;
    }

    double x = area.x;
    double y = area.y;
    double w = area.width;
    double h = area.height;
    std::size_t i = 0;
    while (i < areas.size()) {
        const bool wide = w >= h; // lay the row along the shorter side
        const double side = wide ? h : w;
        std::size_t j = i + 1;
        double sum = areas[i];
        double worst = worst_ratio(areas, i, j, sum, side);
        while (j < areas.size()) {
            const double next_sum = sum + areas[j];
            const double next = worst_ratio(areas, i, j + 1, next_sum, side);
            if (next > worst) {
                break;
            }
            sum = next_sum;
            worst = next;
            ++j;
        }
        const bool last_row = j >= areas.size();
        const double thick = last_row ? (wide ? w : h) : sum / side; // the row's extent
        double pos = wide ? y : x;
        for (std::size_t k = i; k < j; ++k) {
            const double len =
                last_row && k + 1 == j ? (wide ? y + h : x + w) - pos : areas[k] / thick;
            Rect& r = out[order[k]];
            if (wide) {
                r = Rect{static_cast<float>(x), static_cast<float>(pos), static_cast<float>(thick),
                         static_cast<float>(len)};
            } else {
                r = Rect{static_cast<float>(pos), static_cast<float>(y), static_cast<float>(len),
                         static_cast<float>(thick)};
            }
            pos += len;
        }
        if (wide) {
            x += thick;
            w -= thick;
        } else {
            y += thick;
            h -= thick;
        }
        i = j;
    }
    return out;
}

double treemap_value(const TreemapNode& node) noexcept {
    if (node.children.empty()) {
        return valid_value(node.value) ? node.value : 0.0;
    }
    double sum = 0.0;
    for (const TreemapNode& c : node.children) {
        sum += treemap_value(c);
    }
    return sum;
}

std::size_t treemap_node_count(const TreemapNode& root) noexcept {
    std::size_t n = 1;
    for (const TreemapNode& c : root.children) {
        n += treemap_node_count(c);
    }
    return n;
}

const TreemapNode* treemap_find(const TreemapNode& root, std::size_t id) noexcept {
    if (id == 0) {
        return &root;
    }
    std::size_t base = 1;
    for (const TreemapNode& c : root.children) {
        const std::size_t n = treemap_node_count(c);
        if (id < base + n) {
            return treemap_find(c, id - base);
        }
        base += n;
    }
    return nullptr;
}

namespace {

struct Builder {
    const TreemapOptions& opt;
    TreemapLayout& out;
    double total = 0.0;

    // `id` is the node's pre-order id; `depth` counts from the view root's children.
    void lay_children(const TreemapNode& node, std::size_t id, const Rect& body, int depth,
                      std::size_t parent_tile, const path::Rgba8* inherited,
                      std::size_t top_index) {
        std::vector<double> values;
        values.reserve(node.children.size());
        std::vector<std::size_t> ids;
        std::size_t next = id + 1;
        for (const TreemapNode& c : node.children) {
            ids.push_back(next);
            next += treemap_node_count(c);
            values.push_back(treemap_value(c));
        }
        const std::vector<Rect> rects = squarify(values, body);
        // Siblings go in value order so the biggest comes first (squarify's own order).
        std::vector<std::size_t> order(node.children.size());
        std::iota(order.begin(), order.end(), std::size_t{0});
        std::stable_sort(order.begin(), order.end(),
                         [&](std::size_t a, std::size_t b) { return values[a] > values[b]; });
        for (std::size_t ci : order) {
            if (!(values[ci] > 0.0)) {
                continue;
            }
            const Rect cell = rects[ci];
            const float inset = std::max(0.0f, opt.gap) * 0.5f;
            const Rect r{cell.x + inset, cell.y + inset, cell.width - 2.0f * inset,
                         cell.height - 2.0f * inset};
            if (r.width < opt.min_side || r.height < opt.min_side) {
                continue;
            }
            place(node.children[ci], ids[ci], r, depth, parent_tile, inherited, top_index, ci);
        }
    }

    void place(const TreemapNode& node, std::size_t id, const Rect& r, int depth,
               std::size_t parent_tile, const path::Rgba8* inherited, std::size_t top_index,
               std::size_t sibling) {
        TreemapTile t;
        t.id = id;
        t.parent = parent_tile;
        t.depth = depth;
        t.name = node.name;
        t.value = treemap_value(node);
        t.share = total > 0.0 ? t.value / total : 0.0;
        t.rect = r;
        t.body = r;
        const std::size_t top = parent_tile == kMatrixNone ? sibling : top_index;
        path::Rgba8 base = opt.palette.empty() ? path::Rgba8{90, 120, 170, 255}
                                               : opt.palette[top % opt.palette.size()];
        if (node.color) {
            base = *node.color;
        } else if (inherited != nullptr && parent_tile != kMatrixNone) {
            base = matrix_mix(*inherited, path::Rgba8{255, 255, 255, 255}, 0.16f);
        }
        t.color = base;
        const bool has_children = !node.children.empty();
        const bool deep = depth + 1 >= opt.max_depth;
        const float pad = std::max(0.0f, opt.padding);
        const float header = has_children ? std::max(0.0f, opt.header) : 0.0f;
        Rect body = r;
        bool room = false;
        if (has_children && !deep) {
            const float hh =
                (header > 0.0f && r.height > header * 2.0f && r.width > 24.0f) ? header : 0.0f;
            body =
                Rect{r.x + pad, r.y + hh + pad, r.width - 2.0f * pad, r.height - hh - 2.0f * pad};
            room = body.width >= opt.min_side * 2.0f && body.height >= opt.min_side * 2.0f;
        }
        t.group = has_children && !deep && room;
        t.collapsed = has_children && !t.group;
        if (t.group) {
            t.body = body;
        }
        const std::size_t index = out.tiles.size();
        out.tiles.push_back(std::move(t));
        if (out.tiles[index].group) {
            const path::Rgba8 color = out.tiles[index].color;
            lay_children(node, id, body, depth + 1, index, &color, top);
            if (out.tiles.size() == index + 1) { // every child was too small
                out.tiles[index].group = false;
                out.tiles[index].collapsed = true;
            }
        }
    }
};

} // namespace

TreemapLayout layout_treemap(const TreemapNode& root, const TreemapOptions& options) {
    TreemapLayout out;
    const std::size_t count = treemap_node_count(root);
    if (count > kMaxTreemapNodes) {
        out.diagnostics.push_back(
            {kMatrixTree, "root", "the tree has more than 100000 nodes; none are laid out"});
        return out;
    }
    const TreemapNode* view = treemap_find(root, options.focus);
    std::size_t focus = options.focus;
    if (view == nullptr) {
        out.diagnostics.push_back(
            {kMatrixTree, "focus", "the focus id names no node; the root is shown"});
        view = &root;
        focus = 0;
    }
    out.focus = focus;
    // Breadcrumb: the chain of ids from the root to the focus.
    {
        const TreemapNode* node = &root;
        std::size_t id = 0;
        out.breadcrumb.push_back(0);
        out.breadcrumb_names.push_back(root.name);
        while (id != focus) {
            std::size_t base = id + 1;
            for (const TreemapNode& c : node->children) {
                const std::size_t n = treemap_node_count(c);
                if (focus < base + n) {
                    node = &c;
                    id = base;
                    break;
                }
                base += n;
            }
            out.breadcrumb.push_back(id);
            out.breadcrumb_names.push_back(node->name);
        }
    }
    out.total = treemap_value(*view);
    if (view->children.empty() || !(out.total > 0.0)) {
        out.diagnostics.push_back(
            {kMatrixData, "root", "the view root has no children with a positive value"});
        return out;
    }
    Builder b{options, out, out.total};
    b.lay_children(*view, focus, options.area, 0, kMatrixNone, nullptr, 0);
    return out;
}

std::size_t treemap_tile_at(const TreemapLayout& layout, path::PointF point) noexcept {
    for (std::size_t i = layout.tiles.size(); i-- > 0;) {
        if (layout.tiles[i].rect.contains(point.x, point.y)) {
            return i;
        }
    }
    return kMatrixNone;
}

bool TreemapDrill::drill(const TreemapNode& root, std::size_t id) {
    const std::size_t current = focus();
    const TreemapNode* view = treemap_find(root, current);
    const TreemapNode* target = treemap_find(root, id);
    if (view == nullptr || target == nullptr || target->children.empty() || id <= current ||
        id >= current + treemap_node_count(*view)) {
        return false;
    }
    path_.push_back(id);
    return true;
}

bool TreemapDrill::up() {
    if (path_.empty()) {
        return false;
    }
    path_.pop_back();
    return true;
}

void TreemapDrill::validate(const TreemapNode& root) {
    std::size_t at = 0;
    for (std::size_t i = 0; i < path_.size(); ++i) {
        const TreemapNode* view = treemap_find(root, at);
        const TreemapNode* node = treemap_find(root, path_[i]);
        if (view == nullptr || node == nullptr || node->children.empty() || path_[i] <= at ||
            path_[i] >= at + treemap_node_count(*view)) {
            path_.resize(i);
            return;
        }
        at = path_[i];
    }
}

} // namespace tessera::ui::chart
