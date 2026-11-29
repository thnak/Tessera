// SPDX-License-Identifier: MIT
//
// Developer-owned (ADR-040).

#include "NoteList.hpp"

#include "NotesUiStore.store.hpp"
#include "notes_service.hpp"

namespace notes {
namespace {

// The scroll container the VirtualList lowers to: the first node under `node` that scrolls in y.
const tessera::ui::Node* find_scrollable(const tessera::ui::Node& node) {
    if (node.scrollable_y()) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (const tessera::ui::Node* found = find_scrollable(*child)) {
            return found;
        }
    }
    return nullptr;
}

} // namespace

void NoteList::sync_rows(const tessera::ui::Node& scene_root) {
    const tessera::ui::Node* list = find_scrollable(scene_root);
    float scroll = list != nullptr ? list->scroll_y() : 0.0f;
    const float viewport = list != nullptr ? list->world_bounds().height : 0.0f;
    (void)scroll_virtual_9(scroll, viewport);
}

// bind::search_changed -- the text goes to the store (so it survives a restart) and to the service,
// which filters. A service call cannot take an event payload in a TSX handler, hence this member.
void NoteList::search_changed(const tessera::ui::TextChangeEvent& e) {
    const std::string text(e.value);
    store_notesUi().setQuery(text);
    notes().search(text);
}

} // namespace notes
