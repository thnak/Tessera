// SPDX-License-Identifier: MIT
//
// Tidy tree layout (chart_tree_layout.hpp). The contour technique is the linear-time formulation of
// the Reingold-Tilford rules from the published description (threads between contour nodes,
// lazily applied subtree shifts, one pass down to resolve modifiers), with the neighbour distance
// generalised to per-node breadth: two nodes on one contour keep (breadth_a + breadth_b) / 2 plus
// the sibling gap between their centres.

#include "tessera/ui/chart/chart_tree_layout.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart {
namespace {

constexpr std::int32_t kNone = -1;

double clean(float v) noexcept {
    return std::isfinite(v) && v > 0.0f ? static_cast<double>(v) : 0.0;
}

class Walker {
public:
    Walker(std::span<const std::int32_t> parents, std::span<const double> breadth,
           std::span<const std::uint32_t> first, std::span<const std::int32_t> kids,
           std::span<const std::uint8_t> collapsed, double gap)
        : parent_(parents),
          breadth_(breadth),
          first_(first),
          kids_(kids),
          collapsed_(collapsed),
          gap_(gap),
          n_(parents.size()),
          prelim_(n_, 0.0),
          mod_(n_, 0.0),
          shift_(n_, 0.0),
          change_(n_, 0.0),
          thread_(n_, kNone),
          ancestor_(n_),
          number_(n_, 0) {
        for (std::size_t i = 0; i < n_; ++i) {
            ancestor_[i] = static_cast<std::int32_t>(i);
        }
    }

    // Fills x (the breadth centre of every visible node).
    void run(std::size_t root, std::vector<double>& x) {
        first_walk(static_cast<std::int32_t>(root));
        x.assign(n_, 0.0);
        std::vector<std::pair<std::int32_t, double>> stack;
        stack.emplace_back(static_cast<std::int32_t>(root), 0.0);
        while (!stack.empty()) {
            const auto [v, m] = stack.back();
            stack.pop_back();
            x[static_cast<std::size_t>(v)] = prelim_[static_cast<std::size_t>(v)] + m;
            const double below = m + mod_[static_cast<std::size_t>(v)];
            for (std::int32_t c : children(v)) {
                stack.emplace_back(c, below);
            }
        }
    }

private:
    [[nodiscard]] std::span<const std::int32_t> children(std::int32_t v) const noexcept {
        const auto i = static_cast<std::size_t>(v);
        if (collapsed_[i] != 0) {
            return {};
        }
        return kids_.subspan(first_[i], first_[i + 1] - first_[i]);
    }
    [[nodiscard]] std::int32_t next_left(std::int32_t v) const noexcept {
        const auto c = children(v);
        return c.empty() ? thread_[static_cast<std::size_t>(v)] : c.front();
    }
    [[nodiscard]] std::int32_t next_right(std::int32_t v) const noexcept {
        const auto c = children(v);
        return c.empty() ? thread_[static_cast<std::size_t>(v)] : c.back();
    }
    [[nodiscard]] double distance(std::int32_t a, std::int32_t b) const noexcept {
        return (breadth_[static_cast<std::size_t>(a)] + breadth_[static_cast<std::size_t>(b)]) *
                   0.5 +
               gap_;
    }
    [[nodiscard]] std::int32_t left_sibling(std::int32_t v) const noexcept {
        const auto i = static_cast<std::size_t>(v);
        if (number_[i] == 0) {
            return kNone;
        }
        return children(parent_[i])[static_cast<std::size_t>(number_[i] - 1)];
    }

    void move_subtree(std::int32_t wm, std::int32_t wp, double shift) {
        const auto m = static_cast<std::size_t>(wm);
        const auto p = static_cast<std::size_t>(wp);
        const double subtrees = static_cast<double>(number_[p] - number_[m]);
        change_[p] -= shift / subtrees;
        shift_[p] += shift;
        change_[m] += shift / subtrees;
        prelim_[p] += shift;
        mod_[p] += shift;
    }

    [[nodiscard]] std::int32_t apportion(std::int32_t v, std::int32_t dflt) {
        const std::int32_t w = left_sibling(v);
        if (w == kNone) {
            return dflt;
        }
        const auto vi = static_cast<std::size_t>(v);
        std::int32_t vip = v;
        std::int32_t vop = v;
        std::int32_t vim = w;
        std::int32_t vom = children(parent_[vi]).front();
        double sip = mod_[static_cast<std::size_t>(vip)];
        double sop = mod_[static_cast<std::size_t>(vop)];
        double sim = mod_[static_cast<std::size_t>(vim)];
        double som = mod_[static_cast<std::size_t>(vom)];
        while (next_right(vim) != kNone && next_left(vip) != kNone) {
            vim = next_right(vim);
            vip = next_left(vip);
            vom = next_left(vom);
            vop = next_right(vop);
            ancestor_[static_cast<std::size_t>(vop)] = v;
            const auto im = static_cast<std::size_t>(vim);
            const auto ip = static_cast<std::size_t>(vip);
            const double shift = (prelim_[im] + sim) - (prelim_[ip] + sip) + distance(vim, vip);
            if (shift > 0.0) {
                const std::int32_t a = ancestor_[im];
                const bool sibling = parent_[static_cast<std::size_t>(a)] == parent_[vi];
                move_subtree(sibling ? a : dflt, v, shift);
                sip += shift;
                sop += shift;
            }
            sim += mod_[im];
            sip += mod_[ip];
            som += mod_[static_cast<std::size_t>(vom)];
            sop += mod_[static_cast<std::size_t>(vop)];
        }
        if (next_right(vim) != kNone && next_right(vop) == kNone) {
            thread_[static_cast<std::size_t>(vop)] = next_right(vim);
            mod_[static_cast<std::size_t>(vop)] += sim - sop;
        }
        if (next_left(vip) != kNone && next_left(vom) == kNone) {
            thread_[static_cast<std::size_t>(vom)] = next_left(vip);
            mod_[static_cast<std::size_t>(vom)] += sip - som;
            dflt = v;
        }
        return dflt;
    }

    void execute_shifts(std::int32_t v) {
        double shift = 0.0;
        double change = 0.0;
        const auto c = children(v);
        for (std::size_t k = c.size(); k-- > 0;) {
            const auto w = static_cast<std::size_t>(c[k]);
            prelim_[w] += shift;
            mod_[w] += shift;
            change += change_[w];
            shift += shift_[w] + change;
        }
    }

    // Post-order work of v once all its children are placed.
    void settle(std::int32_t v) {
        const auto vi = static_cast<std::size_t>(v);
        const auto c = children(v);
        const std::int32_t w = left_sibling(v);
        if (c.empty()) {
            prelim_[vi] = w == kNone ? 0.0 : prelim_[static_cast<std::size_t>(w)] + distance(v, w);
            return;
        }
        execute_shifts(v);
        const double mid = (prelim_[static_cast<std::size_t>(c.front())] +
                            prelim_[static_cast<std::size_t>(c.back())]) *
                           0.5;
        if (w == kNone) {
            prelim_[vi] = mid;
        } else {
            prelim_[vi] = prelim_[static_cast<std::size_t>(w)] + distance(v, w);
            mod_[vi] = prelim_[vi] - mid;
        }
    }

    struct Frame {
        std::int32_t node;
        std::size_t next;
        std::int32_t default_ancestor;
    };

    void first_walk(std::int32_t root) {
        for (std::size_t v = 0; v < n_; ++v) {
            const auto c = children(static_cast<std::int32_t>(v));
            for (std::size_t k = 0; k < c.size(); ++k) {
                number_[static_cast<std::size_t>(c[k])] = static_cast<std::int32_t>(k);
            }
        }
        std::vector<Frame> stack;
        const auto first_child = [this](std::int32_t v) {
            const auto c = children(v);
            return c.empty() ? v : c.front();
        };
        stack.push_back({root, 0, first_child(root)});
        while (!stack.empty()) {
            Frame& f = stack.back();
            const auto c = children(f.node);
            if (f.next < c.size()) {
                const std::int32_t w = c[f.next++];
                stack.push_back({w, 0, first_child(w)});
                continue;
            }
            const std::int32_t done = f.node;
            settle(done);
            stack.pop_back();
            if (!stack.empty()) {
                Frame& parent = stack.back();
                parent.default_ancestor = apportion(done, parent.default_ancestor);
            }
        }
    }

    std::span<const std::int32_t> parent_;
    std::span<const double> breadth_;
    std::span<const std::uint32_t> first_;
    std::span<const std::int32_t> kids_;
    std::span<const std::uint8_t> collapsed_;
    double gap_;
    std::size_t n_;
    std::vector<double> prelim_;
    std::vector<double> mod_;
    std::vector<double> shift_;
    std::vector<double> change_;
    std::vector<std::int32_t> thread_;
    std::vector<std::int32_t> ancestor_;
    std::vector<std::int32_t> number_;
};

bool horizontal(TreeDirection d) noexcept {
    return d == TreeDirection::LeftToRight || d == TreeDirection::RightToLeft;
}
bool reversed(TreeDirection d) noexcept {
    return d == TreeDirection::BottomToTop || d == TreeDirection::RightToLeft;
}

} // namespace

TreeLayoutResult layout_tree(std::span<const std::int32_t> parents,
                             std::span<const TreeNodeSize> sizes,
                             std::span<const std::uint8_t> collapsed_in,
                             const TreeLayoutOptions& options) {
    TreeLayoutResult out;
    const std::size_t n = parents.size();
    if (n == 0) {
        return out;
    }
    if (sizes.size() != n || (!collapsed_in.empty() && collapsed_in.size() != n)) {
        out.status = TreeLayoutStatus::SizeMismatch;
        return out;
    }
    std::vector<std::uint32_t> first(n + 1, 0);
    std::int32_t root = kNone;
    for (std::size_t i = 0; i < n; ++i) {
        const std::int32_t p = parents[i];
        if (p == kTreeNoParent) {
            if (root != kNone) {
                out.status = TreeLayoutStatus::MultipleRoots;
                return out;
            }
            root = static_cast<std::int32_t>(i);
        } else if (p < 0 || static_cast<std::size_t>(p) >= n || static_cast<std::size_t>(p) == i) {
            out.status = TreeLayoutStatus::BadParent;
            return out;
        } else {
            ++first[static_cast<std::size_t>(p) + 1];
        }
    }
    if (root == kNone) {
        out.status = TreeLayoutStatus::NoRoot;
        return out;
    }
    for (std::size_t i = 0; i < n; ++i) {
        first[i + 1] += first[i];
    }
    std::vector<std::int32_t> kids(first[n]);
    {
        std::vector<std::uint32_t> fill(first.begin(), first.end() - 1);
        for (std::size_t i = 0; i < n; ++i) {
            if (parents[i] != kTreeNoParent) {
                kids[fill[static_cast<std::size_t>(parents[i])]++] = static_cast<std::int32_t>(i);
            }
        }
    }
    std::vector<std::uint8_t> collapsed(n, 0);
    if (!collapsed_in.empty()) {
        std::copy(collapsed_in.begin(), collapsed_in.end(), collapsed.begin());
    }

    // Top-down pass over the whole tree: level, visibility, nearest visible ancestor.
    out.level.assign(n, 0);
    out.visible.assign(n, 1);
    std::vector<std::int32_t> anchor(n, kNone);
    std::vector<std::int32_t> order;
    order.reserve(n);
    order.push_back(root);
    for (std::size_t head = 0; head < order.size(); ++head) {
        const auto v = static_cast<std::size_t>(order[head]);
        for (std::uint32_t k = first[v]; k < first[v + 1]; ++k) {
            const auto c = static_cast<std::size_t>(kids[k]);
            out.level[c] = out.level[v] + 1;
            const bool hidden = out.visible[v] == 0 || collapsed[v] != 0;
            out.visible[c] = hidden ? 0 : 1;
            anchor[c] = out.visible[v] == 0 ? anchor[v] : static_cast<std::int32_t>(v);
            order.push_back(kids[k]);
        }
    }
    if (order.size() != n) {
        out.status = TreeLayoutStatus::Unreachable;
        return out;
    }

    const bool horiz = horizontal(options.direction);
    const double sibling_gap = clean(options.sibling_gap);
    const double level_gap = clean(options.level_gap);
    std::vector<double> breadth(n);
    std::vector<double> extent(n);
    for (std::size_t i = 0; i < n; ++i) {
        breadth[i] = clean(horiz ? sizes[i].height : sizes[i].width);
        extent[i] = clean(horiz ? sizes[i].width : sizes[i].height);
    }

    std::vector<double> x;
    Walker(parents, breadth, first, kids, collapsed, sibling_gap)
        .run(static_cast<std::size_t>(root), x);

    double min_b = 0.0;
    double max_b = 0.0;
    std::uint32_t levels = 0;
    bool seen = false;
    for (std::size_t i = 0; i < n; ++i) {
        if (out.visible[i] == 0) {
            continue;
        }
        const double lo = x[i] - breadth[i] * 0.5;
        const double hi = x[i] + breadth[i] * 0.5;
        min_b = seen ? std::min(min_b, lo) : lo;
        max_b = seen ? std::max(max_b, hi) : hi;
        seen = true;
        levels = std::max(levels, out.level[i] + 1);
        ++out.visible_count;
    }
    std::vector<double> thick(levels, 0.0);
    for (std::size_t i = 0; i < n; ++i) {
        if (out.visible[i] != 0) {
            thick[out.level[i]] = std::max(thick[out.level[i]], extent[i]);
        }
    }
    std::vector<double> start(levels, 0.0);
    double total = 0.0;
    for (std::uint32_t l = 0; l < levels; ++l) {
        start[l] = total;
        total += thick[l] + (l + 1 < levels ? level_gap : 0.0);
    }

    out.rects.assign(n, {});
    const auto place = [&](std::size_t i, double b_center, double d_start, double ext) {
        double d = d_start;
        if (reversed(options.direction)) {
            d = total - (d_start + ext);
        }
        const double b = b_center - breadth[i] * 0.5 - min_b;
        const auto w = static_cast<float>(clean(sizes[i].width));
        const auto h = static_cast<float>(clean(sizes[i].height));
        out.rects[i] =
            horiz ? rendering::rhi::Rect{static_cast<float>(d), static_cast<float>(b), w, h}
                  : rendering::rhi::Rect{static_cast<float>(b), static_cast<float>(d), w, h};
    };
    for (std::size_t i = 0; i < n; ++i) {
        if (out.visible[i] != 0) {
            place(i, x[i], start[out.level[i]] + (thick[out.level[i]] - extent[i]) * 0.5,
                  extent[i]);
        }
    }
    // Hidden nodes collapse onto their nearest visible ancestor, in BFS order so a hidden parent is
    // already placed when its child is.
    for (const std::int32_t v : order) {
        const auto i = static_cast<std::size_t>(v);
        if (out.visible[i] == 0) {
            const rendering::rhi::Rect& a = out.rects[static_cast<std::size_t>(anchor[i])];
            const auto w = static_cast<float>(clean(sizes[i].width));
            const auto h = static_cast<float>(clean(sizes[i].height));
            out.rects[i] = {a.x + a.width * 0.5f - w * 0.5f, a.y + a.height * 0.5f - h * 0.5f, w,
                            h};
        }
    }
    out.bounds = horiz ? rendering::rhi::Rect{0.0f, 0.0f, static_cast<float>(total),
                                              static_cast<float>(max_b - min_b)}
                       : rendering::rhi::Rect{0.0f, 0.0f, static_cast<float>(max_b - min_b),
                                              static_cast<float>(total)};
    out.root = static_cast<std::size_t>(root);
    out.status = TreeLayoutStatus::Ok;
    return out;
}

} // namespace tessera::ui::chart
