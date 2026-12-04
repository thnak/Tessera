// SPDX-License-Identifier: MIT

#include "tessera/ui/layout/layout_read_model.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <cassert>

namespace tessera::ui::layout {
namespace {

rhi::Rect content_box_of(const LayoutBox& box) {
    const LayoutInsets& inset = box.content_insets;
    const float width = std::max(0.0f, box.bounds.width - inset.left - inset.right);
    const float height = std::max(0.0f, box.bounds.height - inset.top - inset.bottom);
    return rhi::Rect{box.bounds.x + inset.left, box.bounds.y + inset.top, width, height};
}

} // namespace

void LayoutReadModel::publish(const LayoutResult& result, float dpi_scale) {
    assert(std::this_thread::get_id() == owner_ &&
           "LayoutReadModel::publish must run on the UI thread");
    const std::vector<LayoutBox>& boxes = result.boxes;
    // How the new tree order differs from the last published one: a common prefix and suffix of
    // ids, and a middle run that changed. Computed before `entries_` is overwritten.
    const std::size_t old_count = entries_.size();
    const std::size_t new_count = boxes.size();
    const std::size_t common = std::min(old_count, new_count);
    std::size_t prefix = 0;
    while (prefix < common && entries_[prefix].id == boxes[prefix].id) {
        ++prefix;
    }
    std::size_t suffix = 0;
    while (suffix < common - prefix &&
           entries_[old_count - 1 - suffix].id == boxes[new_count - 1 - suffix].id) {
        ++suffix;
    }
    const std::size_t old_run = old_count - prefix - suffix;
    const std::size_t new_run = new_count - prefix - suffix;

    entries_.resize(new_count); // keeps capacity: a steady tree publishes without allocating
    for (std::size_t i = 0; i < new_count; ++i) {
        entries_[i] = Entry{boxes[i].id, boxes[i].bounds, content_box_of(boxes[i])};
    }
    if (old_run != 0 || new_run != 0) {
        if (!patch_index(prefix, old_run, new_run)) {
            rebuild_index();
        }
    }
    dpi_scale_ = dpi_scale;
    ++generation_;
}

void LayoutReadModel::rebuild_index() {
    index_.clear();
    index_.reserve(entries_.size());
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        index_.push_back(IndexItem{entries_[i].id, static_cast<std::uint32_t>(i)});
    }
    std::sort(index_.begin(), index_.end(),
              [](const IndexItem& lhs, const IndexItem& rhs) { return lhs.id < rhs.id; });
}

bool LayoutReadModel::patch_index(std::size_t prefix, std::size_t old_run, std::size_t new_run) {
    // A run this large costs about as much to patch as to sort, and the patch assumes ids are
    // unique (a duplicate would be dropped from the index).
    constexpr std::size_t kMaxPatchRun = 256;
    if (old_run + new_run > kMaxPatchRun || index_.size() != entries_.size() - new_run + old_run) {
        return false;
    }
    const auto by_id = [](const IndexItem& lhs, const IndexItem& rhs) { return lhs.id < rhs.id; };
    // The surviving items keep their order; those after the run move by the change in its length.
    scratch_.clear();
    scratch_.reserve(entries_.size());
    for (const IndexItem& item : index_) {
        if (item.position >= prefix && item.position < prefix + old_run) {
            continue; // left the run
        }
        const std::size_t position =
            item.position < prefix ? item.position : item.position - old_run + new_run;
        scratch_.push_back(IndexItem{item.id, static_cast<std::uint32_t>(position)});
    }
    const std::size_t survivors = scratch_.size();
    for (std::size_t i = 0; i < new_run; ++i) {
        const std::size_t position = prefix + i;
        scratch_.push_back(IndexItem{entries_[position].id, static_cast<std::uint32_t>(position)});
    }
    std::sort(scratch_.begin() + static_cast<std::ptrdiff_t>(survivors), scratch_.end(), by_id);
    std::inplace_merge(scratch_.begin(), scratch_.begin() + static_cast<std::ptrdiff_t>(survivors),
                       scratch_.end(), by_id);
    index_.swap(scratch_);
    return index_.size() == entries_.size();
}

std::optional<LayoutInfo> LayoutReadModel::find(const Node& node) const {
    assert(std::this_thread::get_id() == owner_ &&
           "LayoutReadModel::find must run on the UI thread");
    const std::uint64_t id = node.id();
    const auto found =
        std::lower_bound(index_.begin(), index_.end(), id,
                         [](const IndexItem& item, std::uint64_t key) { return item.id < key; });
    if (found == index_.end() || found->id != id) {
        return std::nullopt;
    }
    const Entry& entry = entries_[found->position];
    return LayoutInfo{entry.border_box, entry.content_box, node.world_bounds(), dpi_scale_,
                      generation_};
}

} // namespace tessera::ui::layout
