// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_sankey_tween.hpp"

#include <algorithm>
#include <vector>

namespace tessera::ui::chart {

namespace {

bool same_records(const std::vector<ChartTweenRecord>& a, const std::vector<ChartTweenRecord>& b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (a[i].key != b[i].key || a[i].rect.x != b[i].rect.x || a[i].rect.y != b[i].rect.y ||
            a[i].rect.width != b[i].rect.width || a[i].rect.height != b[i].rect.height ||
            a[i].center.x != b[i].center.x || a[i].center.y != b[i].center.y ||
            a[i].start_angle != b[i].start_angle || a[i].end_angle != b[i].end_angle ||
            a[i].radius != b[i].radius || a[i].opacity != b[i].opacity) {
            return false;
        }
    }
    return true;
}

} // namespace

void SankeyTween::set_options(ChartAnimationOptions options) {
    nodes_.set_options(options);
    links_.set_options(std::move(options));
}

void SankeyTween::set_target(const SankeyLayout& layout, const SankeyHighlight* highlight) {
    const SankeyScene scene = make_sankey_scene(layout, highlight);
    // Keys: reuse the old key of an id that survives, mint a new one otherwise, so a removed id's
    // key stays unique to the leaving record.
    std::unordered_map<std::string, std::size_t> node_keys;
    std::unordered_map<std::string, std::size_t> link_keys;
    std::vector<ChartTweenRecord> node_records;
    std::vector<ChartTweenRecord> link_records;
    node_records.reserve(layout.nodes.size());
    link_records.reserve(layout.links.size());
    const auto key_for = [&](std::unordered_map<std::string, std::size_t>& next,
                             const std::unordered_map<std::string, std::size_t>& prev,
                             const std::string& name) {
        const auto old = prev.find(name);
        const std::size_t key = old != prev.end() ? old->second : next_key_++;
        next.emplace(name, key);
        return key;
    };
    for (std::size_t i = 0; i < layout.nodes.size(); ++i) {
        const SankeyDrawNode& n = scene.nodes[i];
        ChartTweenRecord r;
        r.key = key_for(node_keys, node_keys_, layout.nodes[i].id);
        r.rect = {n.x, n.y, n.width, n.height};
        r.opacity = n.opacity;
        node_records.push_back(r);
        node_info_[r.key] = NodeInfo{n.color};
    }
    std::unordered_map<std::string, std::size_t> occurrences;
    for (std::size_t i = 0; i < layout.links.size(); ++i) {
        const SankeyLinkLayout& l = layout.links[i];
        const SankeyDrawLink& d = scene.links[i];
        std::string name = layout.nodes[l.source].id;
        name += '\n';
        name += layout.nodes[l.target].id;
        const std::size_t occurrence = occurrences[name]++;
        name += '\n';
        name += std::to_string(occurrence);
        ChartTweenRecord r;
        r.key = key_for(link_keys, link_keys_, name);
        r.center = {d.ribbon.x0, d.ribbon.x1};
        r.start_angle = d.ribbon.y0;
        r.end_angle = d.ribbon.y1;
        r.radius = d.ribbon.width;
        r.opacity = d.opacity;
        link_records.push_back(r);
        link_info_[r.key] = LinkInfo{d.from, d.to, d.ribbon.loop};
    }
    node_keys_ = std::move(node_keys);
    link_keys_ = std::move(link_keys);
    // The same target again (a repeated hover, a layout that did not change) must not restart the
    // tween.
    if (started_ && same_records(node_records, node_target_) &&
        same_records(link_records, link_target_)) {
        return;
    }
    node_target_ = node_records;
    link_target_ = link_records;
    if (!started_) {
        nodes_.start(node_records, ChartInitialDraw::None);
        links_.start(link_records, ChartInitialDraw::None);
        started_ = true;
    } else {
        nodes_.update(node_records);
        links_.update(link_records);
    }
    prune();
}

bool SankeyTween::advance(double dt_ms) {
    const bool a = nodes_.advance(dt_ms);
    const bool b = links_.advance(dt_ms);
    if (!is_active()) {
        prune();
    }
    return a || b;
}

void SankeyTween::finish() {
    nodes_.finish();
    links_.finish();
    prune();
}

// Info of keys that are neither current nor leaving is dead weight; this keeps the maps bounded by
// the live element count.
void SankeyTween::prune() {
    const auto keep = [](auto& info, std::span<const ChartTweenRecord> records) {
        std::vector<std::size_t> live;
        live.reserve(records.size());
        for (const ChartTweenRecord& r : records) {
            live.push_back(r.key);
        }
        std::ranges::sort(live);
        std::erase_if(info, [&](const auto& entry) {
            return !std::ranges::binary_search(live, entry.first);
        });
    };
    keep(node_info_, nodes_.records());
    keep(link_info_, links_.records());
}

SankeyScene SankeyTween::scene() const {
    SankeyScene out;
    out.nodes.reserve(nodes_.records().size());
    out.links.reserve(links_.records().size());
    for (const ChartTweenRecord& r : nodes_.records()) {
        const auto info = node_info_.find(r.key);
        if (info == node_info_.end()) {
            continue;
        }
        out.nodes.push_back(
            {r.rect.x, r.rect.y, r.rect.width, r.rect.height, info->second.color, r.opacity});
    }
    for (const ChartTweenRecord& r : links_.records()) {
        const auto info = link_info_.find(r.key);
        if (info == link_info_.end()) {
            continue;
        }
        out.links.push_back({SankeyRibbon{r.center.x, r.start_angle, r.center.y, r.end_angle,
                                          r.radius, info->second.loop},
                             info->second.from, info->second.to, r.opacity});
    }
    return out;
}

} // namespace tessera::ui::chart
