// SPDX-License-Identifier: MIT

// Attached stylesheets of the scene style tree (ADR-141 section 2, issue #1805).

#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"

#include <algorithm>
#include <utility>

namespace tessera::ui::style {

void SceneStyleTree::attach_sheet(const Node& root, std::shared_ptr<const CompiledStyleSheet> sheet,
                                  bool restyle) {
    attach_sheet(root, std::move(sheet), AttachmentKind::Scoped, restyle);
}

void SceneStyleTree::attach_sheet(const Node& root, std::shared_ptr<const CompiledStyleSheet> sheet,
                                  AttachmentKind kind, bool restyle) {
    if (sheet == nullptr || slots_.find(&root) == kNoSlot) {
        return;
    }
    attachments_.push_back(Attachment{&root, std::move(sheet), kind});
    // Re-reads the views of the subtree (the root is flagged for `:scope` / boundary state) and
    // drops its memo.
    if (restyle) {
        restyle_subtree(root);
    }
}

void SceneStyleTree::set_slotted(const Node& node, bool slotted, bool restyle) {
    if (slots_.find(&node) == kNoSlot) {
        return;
    }
    if (slotted) {
        slotted_.insert(&node);
    } else {
        slotted_.erase(&node);
    }
    if (restyle) {
        restyle_subtree(node);
    }
}

void SceneStyleTree::detach_sheet(const Node& root, const CompiledStyleSheet* sheet, bool restyle) {
    const auto removed =
        std::remove_if(attachments_.begin(), attachments_.end(), [&](const Attachment& attachment) {
            return attachment.root == &root &&
                   (sheet == nullptr || attachment.sheet.get() == sheet);
        });
    if (removed == attachments_.end()) {
        return;
    }
    attachments_.erase(removed, attachments_.end());
    if (restyle) {
        restyle_subtree(root);
    }
}

bool SceneStyleTree::is_attachment_root(const Node& node) const {
    return std::any_of(attachments_.begin(), attachments_.end(),
                       [&](const Attachment& attachment) { return attachment.root == &node; });
}

bool SceneStyleTree::is_boundary_root_node(const Node& node) const {
    return std::any_of(attachments_.begin(), attachments_.end(), [&](const Attachment& attachment) {
        return attachment.root == &node && attachment.kind == AttachmentKind::Boundary;
    });
}

std::vector<AttachedSheet> SceneStyleTree::attached_for(const Node& node) const {
    std::vector<AttachedSheet> found;
    if (attachments_.empty()) {
        return found;
    }
    // Walk up collecting the path, then read it from the top so an outer root's sheets come first.
    std::vector<const Node*> path;
    for (const Node* current = &node; current != nullptr; current = current->parent()) {
        path.push_back(current);
    }
    // The nearest boundary root on the path is the first one found walking up. Attachments above
    // it are outside the boundary: only their theme and `::part()` rules cross.
    std::size_t boundary_index = path.size();
    for (std::size_t i = 0; i < path.size(); ++i) {
        if (is_boundary_root_node(*path[i])) {
            boundary_index = i;
            break;
        }
    }
    const bool inside_boundary = boundary_index != path.size();
    for (std::size_t i = path.size(); i-- > 0;) {
        const Node* root = path[i];
        const bool outer = inside_boundary && i > boundary_index;
        for (const Attachment& attachment : attachments_) {
            if (attachment.root != root) {
                continue;
            }
            const StyleNode* host = nullptr;
            if (!outer && attachment.kind == AttachmentKind::Boundary) {
                const std::size_t slot = slots_.find(root);
                if (slot != kNoSlot) {
                    host = &entries_[slot].view;
                }
            }
            found.push_back(AttachedSheet{attachment.sheet.get(), host, outer});
        }
    }
    return found;
}

} // namespace tessera::ui::style
