// SPDX-License-Identifier: MIT
//
// Attached stylesheets of AppHost (ADR-141 section 2, issue #1805). Split out of host.cpp, which is
// at its size budget.

#include "host_impl.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <utility>

namespace tessera::app {

void AppHost::attach_stylesheet(ui::Node& root,
                                std::shared_ptr<const ui::style::CompiledStyleSheet> sheet,
                                ui::style::AttachmentKind kind) {
    if (sheet == nullptr) {
        return;
    }
    impl_->attachments.push_back(Impl::StyleAttachment{&root, sheet, kind});
    if (impl_->tree != nullptr) {
        // Record only: the Style mark below makes the frame's restyle round recompute the subtree,
        // so the layout gate compares before and after of the same round.
        impl_->tree->attach_sheet(root, std::move(sheet), kind, false);
    }
    detail::mark_subtree(root, ui::Dirty::Style | ui::Dirty::Layout | ui::Dirty::Paint |
                                   ui::Dirty::Render);
    impl_->loop.mark_render_dirty();
}

void AppHost::detach_stylesheet(ui::Node& root, const ui::style::CompiledStyleSheet* sheet) {
    const auto removed =
        std::remove_if(impl_->attachments.begin(), impl_->attachments.end(),
                       [&](const Impl::StyleAttachment& attachment) {
                           return attachment.root == &root &&
                                  (sheet == nullptr || attachment.sheet.get() == sheet);
                       });
    if (removed == impl_->attachments.end()) {
        return;
    }
    impl_->attachments.erase(removed, impl_->attachments.end());
    if (impl_->tree != nullptr) {
        impl_->tree->detach_sheet(root, sheet, false);
    }
    detail::mark_subtree(root, ui::Dirty::Style | ui::Dirty::Layout | ui::Dirty::Paint |
                                   ui::Dirty::Render);
    impl_->loop.mark_render_dirty();
}

} // namespace tessera::app
