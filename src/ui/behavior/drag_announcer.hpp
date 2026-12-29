// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/accessibility/announcement_queue.hpp"
#include "tessera/ui/scene/drag_session.hpp"

// The one link between a drag session and the window's announcement queue: the scene does not link
// the accessibility library, so the drag behaviors connect the two.
namespace tessera::ui::behavior {

inline void announce_drag_on(DragSession& session, accessibility::AnnouncementQueue* queue) {
    if (queue == nullptr) {
        return;
    }
    session.set_announcer(
        [](void* user, std::string_view text) {
            (void)static_cast<accessibility::AnnouncementQueue*>(user)->announce(
                accessibility::LiveChannel::Assertive, text);
        },
        queue);
}

} // namespace tessera::ui::behavior
