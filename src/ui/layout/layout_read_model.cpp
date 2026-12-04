// SPDX-License-Identifier: MIT

#include "tessera/ui/layout/layout_read_model.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <cassert>

namespace tessera::ui::layout {
namespace {

// The content box is derived when a snapshot is read, not when it is published: a publish copies
// every box of the scene, so the work it does per box has to be a plain copy.
rhi::Rect content_box_of(const rhi::Rect& bounds, const LayoutInsets& inset) {
    const float width = std::max(0.0f, bounds.width - inset.left - inset.right);
    const float height = std::max(0.0f, bounds.height - inset.top - inset.bottom);
    return rhi::Rect{bounds.x + inset.left, bounds.y + inset.top, width, height};
}

} // namespace

void LayoutReadModel::publish(const LayoutResult& result, float dpi_scale) {
    assert(std::this_thread::get_id() == owner_ &&
           "LayoutReadModel::publish must run on the UI thread");
    const std::vector<LayoutBox>& boxes = result.boxes;
    // How the new tree order differs from the last published one: a common prefix and suffix of
    // ids, and a middle run that changed. Every box is read once: the prefix going forward, the
    // suffix going backward, and the run in between; each entry is written to `next_`, which
    // replaces `entries_` at the end, so the old ids stay readable while the new ones are found.
    const std::size_t old_count = entries_.size();
    const std::size_t new_count = boxes.size();
    const std::size_t common = std::min(old_count, new_count);
    next_.resize(new_count); // keeps capacity: a steady tree publishes without allocating
    const auto entry_of = [&boxes](std::size_t i) {
        return Entry{boxes[i].id, boxes[i].bounds, boxes[i].content_insets};
    };
    std::size_t prefix = 0;
    while (prefix < common && entries_[prefix].id == boxes[prefix].id) {
        next_[prefix] = entry_of(prefix);
        ++prefix;
    }
    std::size_t suffix = 0;
    while (suffix < common - prefix &&
           entries_[old_count - 1 - suffix].id == boxes[new_count - 1 - suffix].id) {
        next_[new_count - 1 - suffix] = entry_of(new_count - 1 - suffix);
        ++suffix;
    }
    const std::size_t old_run = old_count - prefix - suffix;
    const std::size_t new_run = new_count - prefix - suffix;
    for (std::size_t i = prefix; i < prefix + new_run; ++i) {
        next_[i] = entry_of(i);
    }
    entries_.swap(next_);
    // The buffer that was just retired becomes the next build target; give it the room now so the
    // next publish of a steady tree does not allocate (the second publish used to).
    next_.reserve(entries_.capacity());
    if (old_run != 0 || new_run != 0) {
        if (!patch_index(prefix, old_run, new_run, old_count)) {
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

bool LayoutReadModel::patch_index(std::size_t prefix, std::size_t old_run, std::size_t new_run,
                                  std::size_t old_count) {
    // A run this large costs about as much to patch as to sort, and the patch assumes ids are
    // unique (a duplicate would be dropped from the index).
    constexpr std::size_t kMaxPatchRun = 256;
    if (old_run + new_run > kMaxPatchRun || index_.size() != old_count) {
        return false;
    }
    const auto by_id = [](const IndexItem& lhs, const IndexItem& rhs) { return lhs.id < rhs.id; };
    // One pass in place: the items that left the run go, those after it move by the change in its
    // length, and the rest keep their slot, so the index stays sorted without a copy or a sort.
    const std::size_t run_end = prefix + old_run;
    std::size_t kept = 0;
    // Positions follow the ids, not the tree, so every test below is unpredictable as a branch;
    // they are written as selects, and the slot is overwritten when the item left the run.
    const std::size_t shift = new_run - old_run; // wraps for a shrinking run, undone by the add
    for (std::size_t i = 0; i < index_.size(); ++i) {
        const std::size_t position = index_[i].position;
        const bool in_run = position >= prefix && position < run_end;
        const std::size_t moved = position >= run_end ? position + shift : position;
        index_[kept] = IndexItem{index_[i].id, static_cast<std::uint32_t>(moved)};
        kept += in_run ? 0 : 1;
    }
    index_.resize(kept);
    // The new ids are merged in from the back, so each survivor moves at most once.
    scratch_.clear();
    for (std::size_t i = 0; i < new_run; ++i) {
        scratch_.push_back(
            IndexItem{entries_[prefix + i].id, static_cast<std::uint32_t>(prefix + i)});
    }
    std::sort(scratch_.begin(), scratch_.end(), by_id);
    index_.resize(kept + new_run);
    std::size_t from = kept;
    std::size_t add = new_run;
    std::size_t to = kept + new_run;
    while (add != 0) {
        if (from != 0 && by_id(scratch_[add - 1], index_[from - 1])) {
            index_[--to] = index_[--from];
        } else {
            index_[--to] = scratch_[--add];
        }
    }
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
    return LayoutInfo{entry.border_box, content_box_of(entry.border_box, entry.insets),
                      node.world_bounds(), dpi_scale_, generation_};
}

} // namespace tessera::ui::layout
