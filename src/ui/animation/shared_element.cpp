// SPDX-License-Identifier: MIT

#include "tessera/ui/animation/shared_element.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <map>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace tessera::ui::animation {
namespace {

float clamp01(float value) {
    if (!std::isfinite(value)) {
        return value > 0.0f ? 1.0f : 0.0f;
    }
    return std::clamp(value, 0.0f, 1.0f);
}

float lerp(float a, float b, float t) {
    return a + (b - a) * t;
}

SharedElementRect lerp_rect(const SharedElementRect& a, const SharedElementRect& b, float t) {
    return SharedElementRect{lerp(a.x, b.x, t), lerp(a.y, b.y, t), lerp(a.width, b.width, t),
                             lerp(a.height, b.height, t)};
}

void duplicate_names(const SharedElementSnapshot& snapshot, std::map<std::string, int>& counts) {
    for (const SharedElementCapture& capture : snapshot.elements) {
        ++counts[capture.name];
    }
}

const SharedElementAncestor* find_ancestor(const std::vector<SharedElementAncestor>& ancestors,
                                           std::uint64_t node_id) {
    for (const SharedElementAncestor& ancestor : ancestors) {
        if (ancestor.node_id == node_id) {
            return &ancestor;
        }
    }
    return nullptr;
}

void resolve_clip(SharedElementGroup& group, const SharedElementPairOptions& options) {
    group.clip = group.has_new ? group.new_capture.clip : group.old_capture.clip;
    group.has_clip_rect = false;
    group.clip_rect = {};
    if (group.clip != SharedElementClip::CommonAncestor) {
        return;
    }
    group.has_clip_rect = true;
    if (group.has_old && group.has_new) {
        const SharedElementCapture& old_capture = group.old_capture;
        const SharedElementCapture& new_capture = group.new_capture;
        // The nearest ancestor of the old element that also exists in the new snapshot, by the
        // stable node id (the uiId analogue). Deepest old ancestor first; its new rect clips the
        // group because the new UI owns the final geometry.
        for (auto it = old_capture.ancestors.rbegin(); it != old_capture.ancestors.rend(); ++it) {
            if (it->node_id == 0) {
                continue;
            }
            if (const SharedElementAncestor* match =
                    find_ancestor(new_capture.ancestors, it->node_id);
                match != nullptr) {
                group.clip_rect = match->rect;
                return;
            }
        }
    }
    group.clip_rect = SharedElementRect{0.0f, 0.0f, options.window_width, options.window_height};
}

} // namespace

const SharedElementGroup* SharedElementPlan::find(std::string_view name) const noexcept {
    for (const SharedElementGroup& group : groups) {
        if (group.name == name) {
            return &group;
        }
    }
    return nullptr;
}

SharedElementRect shared_element_fit_rect(SharedElementRect box, SharedElementRect snapshot,
                                          SharedElementFit fit) noexcept {
    if (box.width <= 0.0f || box.height <= 0.0f) {
        return box;
    }
    if (fit == SharedElementFit::Fill || fit == SharedElementFit::Auto) {
        return box;
    }
    if (snapshot.width <= 0.0f || snapshot.height <= 0.0f) {
        return box;
    }
    const float sx = box.width / snapshot.width;
    const float sy = box.height / snapshot.height;
    const float scale = fit == SharedElementFit::Cover ? std::max(sx, sy) : std::min(sx, sy);
    const float width = snapshot.width * scale;
    const float height = snapshot.height * scale;
    return SharedElementRect{box.x + (box.width - width) * 0.5f,
                             box.y + (box.height - height) * 0.5f, width, height};
}

SharedElementPlan pair_shared_elements(const SharedElementSnapshot& old_snapshot,
                                       const SharedElementSnapshot& new_snapshot,
                                       SharedElementPairOptions options) {
    SharedElementPlan plan;
    std::map<std::string, int> old_counts;
    std::map<std::string, int> new_counts;
    duplicate_names(old_snapshot, old_counts);
    duplicate_names(new_snapshot, new_counts);

    std::map<std::string, const SharedElementCapture*> old_unique;
    std::map<std::string, const SharedElementCapture*> new_unique;
    for (const auto& [name, count] : old_counts) {
        if (count > 1) {
            ++plan.duplicates;
            options.diagnostics.report(kSharedElementDuplicateCode, name);
        }
    }
    for (const auto& [name, count] : new_counts) {
        if (count > 1) {
            ++plan.duplicates;
            options.diagnostics.report(kSharedElementDuplicateCode, name);
        }
    }
    for (const SharedElementCapture& capture : old_snapshot.elements) {
        if (old_counts[capture.name] == 1) {
            old_unique.emplace(capture.name, &capture);
        }
    }
    for (const SharedElementCapture& capture : new_snapshot.elements) {
        if (new_counts[capture.name] == 1) {
            new_unique.emplace(capture.name, &capture);
        }
    }

    std::vector<SharedElementGroup> candidates;
    for (const auto& [name, old_capture] : old_unique) {
        const auto new_it = new_unique.find(name);
        SharedElementGroup group;
        group.name = name;
        group.has_old = true;
        group.old_capture = *old_capture;
        if (new_it != new_unique.end()) {
            group.has_new = true;
            group.new_capture = *new_it->second;
        }
        resolve_clip(group, options);
        group.fit = group.has_new ? group.new_capture.fit : group.old_capture.fit;
        candidates.push_back(std::move(group));
    }
    for (const auto& [name, new_capture] : new_unique) {
        if (old_unique.find(name) != old_unique.end()) {
            continue;
        }
        SharedElementGroup group;
        group.name = name;
        group.has_new = true;
        group.new_capture = *new_capture;
        resolve_clip(group, options);
        group.fit = group.new_capture.fit;
        candidates.push_back(std::move(group));
    }

    // Admission order: the new UI's paint order first, only-old names after in old paint order.
    std::sort(candidates.begin(), candidates.end(),
              [](const SharedElementGroup& lhs, const SharedElementGroup& rhs) {
                  const auto key = [](const SharedElementGroup& group) {
                      const int order = group.has_new ? group.new_capture.paint_order
                                                      : group.old_capture.paint_order;
                      return std::make_tuple(group.has_new ? 0 : 1, order, group.name);
                  };
                  return key(lhs) < key(rhs);
              });

    plan.paired = 0;
    plan.only_old = 0;
    plan.only_new = 0;
    plan.over_budget = 0;
    for (SharedElementGroup& group : candidates) {
        if (plan.groups.size() >= options.max_shared_elements) {
            ++plan.over_budget;
            options.diagnostics.report(kSharedElementBudgetCode, group.name);
            continue;
        }
        group.order = static_cast<int>(plan.groups.size());
        if (group.has_old && group.has_new) {
            ++plan.paired;
        } else if (group.has_old) {
            ++plan.only_old;
        } else {
            ++plan.only_new;
        }
        plan.groups.push_back(std::move(group));
    }
    return plan;
}

void sample_shared_elements_into(const SharedElementPlan& plan, SharedElementSampleOptions options,
                                 SharedElementSample& out) {
    out.present = false;
    if (options.low_power || plan.groups.empty()) {
        out.groups.clear();
        return;
    }
    out.present = true;
    // Resize in place instead of clear()+push_back: a steady transition keeps each sample's name
    // string capacity, so sampling allocates nothing per composed frame (section 9). Clearing here
    // would destroy the elements - and free every name's heap buffer - which defeats the reuse.
    if (out.groups.size() != plan.groups.size()) {
        out.groups.resize(plan.groups.size());
    }
    const float progress = clamp01(options.progress);
    for (std::size_t index = 0; index < plan.groups.size(); ++index) {
        const SharedElementGroup& group = plan.groups[index];
        SharedElementGroupSample& sample = out.groups[index];
        sample.name = group.name;
        sample.draw_old = group.has_old;
        sample.draw_new = group.has_new;
        sample.old_fit = group.has_old ? group.old_capture.fit : SharedElementFit::Fill;
        sample.new_fit = group.has_new ? group.new_capture.fit : SharedElementFit::Fill;
        sample.clip = group.clip;
        sample.clip_rect = group.clip_rect;
        sample.has_clip_rect = group.has_clip_rect;
        sample.in_place = options.reduced_motion;
        sample.old_destination = {};
        sample.new_destination = {};
        sample.old_opacity = 0.0f;
        sample.new_opacity = 0.0f;

        if (options.reduced_motion) {
            sample.box = group.has_new ? group.new_capture.rect : group.old_capture.rect;
        } else if (group.has_old && group.has_new) {
            sample.box = lerp_rect(group.old_capture.rect, group.new_capture.rect, progress);
        } else {
            sample.box = group.has_old ? group.old_capture.rect : group.new_capture.rect;
        }
        if (group.has_old) {
            sample.old_destination =
                shared_element_fit_rect(sample.box, group.old_capture.rect, sample.old_fit);
            sample.old_opacity = 1.0f - progress;
        }
        if (group.has_new) {
            sample.new_destination =
                shared_element_fit_rect(sample.box, group.new_capture.rect, sample.new_fit);
            sample.new_opacity = progress;
        }
    }
}

SharedElementSample sample_shared_elements(const SharedElementPlan& plan,
                                           SharedElementSampleOptions options) {
    SharedElementSample sample;
    sample_shared_elements_into(plan, options, sample);
    return sample;
}

} // namespace tessera::ui::animation
