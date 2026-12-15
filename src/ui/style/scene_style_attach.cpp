// SPDX-License-Identifier: MIT

// Attached stylesheets of the scene style tree (ADR-141 section 2, issue #1805).

#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/scene_style.hpp"

#include <algorithm>
#include <utility>

namespace tessera::ui::style {

void SceneStyleTree::attach_sheet(const Node& root, std::shared_ptr<const CompiledStyleSheet> sheet,
                                  bool restyle) {
    if (sheet == nullptr || slots_.find(&root) == kNoSlot) {
        return;
    }
    attachments_.push_back(Attachment{&root, std::move(sheet)});
    // Re-reads the views of the subtree (the root is flagged for `:scope`) and drops its memo.
    if (restyle) {
        restyle_subtree(root);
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

std::vector<const CompiledStyleSheet*> SceneStyleTree::attached_for(const Node& node) const {
    std::vector<const CompiledStyleSheet*> found;
    if (attachments_.empty()) {
        return found;
    }
    // Walk up collecting the path, then read it from the top so an outer root's sheets come first.
    std::vector<const Node*> path;
    for (const Node* current = &node; current != nullptr; current = current->parent()) {
        path.push_back(current);
    }
    for (auto it = path.rbegin(); it != path.rend(); ++it) {
        for (const Attachment& attachment : attachments_) {
            if (attachment.root == *it) {
                found.push_back(attachment.sheet.get());
            }
        }
    }
    return found;
}

} // namespace tessera::ui::style
