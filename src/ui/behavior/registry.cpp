// SPDX-License-Identifier: MIT

#include "tessera/ui/behavior/announce.hpp"
#include "tessera/ui/behavior/clipboard_copy.hpp"
#include "tessera/ui/behavior/clipboard_read.hpp"
#include "tessera/ui/behavior/deferred_value.hpp"
#include "tessera/ui/behavior/document_title.hpp"
#include "tessera/ui/behavior/draggable.hpp"
#include "tessera/ui/behavior/drop_target.hpp"
#include "tessera/ui/behavior/element_size.hpp"
#include "tessera/ui/behavior/file_dialog.hpp"
#include "tessera/ui/behavior/focus_trap.hpp"
#include "tessera/ui/behavior/hotkeys.hpp"
#include "tessera/ui/behavior/interactive_role.hpp"
#include "tessera/ui/behavior/intersection.hpp"
#include "tessera/ui/behavior/menu_aim.hpp"
#include "tessera/ui/behavior/overflow.hpp"
#include "tessera/ui/behavior/press_feedback.hpp"
#include "tessera/ui/behavior/registry.hpp"
#include "tessera/ui/behavior/roving_focus.hpp"
#include "tessera/ui/behavior/scroll_lock.hpp"
#include "tessera/ui/behavior/transition.hpp"
#include "tessera/ui/behavior/window_event.hpp"

#include <array>

namespace tessera::ui::behavior {
namespace {

// The registry is a fixed array rather than a map: the set is closed (the library hook manifest is
// the only place that may declare a behavior hook), so a lookup is a linear scan over a handful of
// entries and the build allocates nothing to answer it.
constexpr std::array<Registration, 20> kRegistry{{
    {"press_feedback", &create_press_feedback},
    {"focus_trap", &create_focus_trap},
    {"roving_focus", &create_roving_focus},
    {"scroll_lock", &create_scroll_lock},
    {"hotkeys", &create_hotkeys},
    {"clipboard_copy", &create_clipboard_copy},
    {"overflow", &create_overflow},
    {"interactive_role", &create_interactive_role},
    {"announce", &create_announce},
    {"transition", &create_transition},
    {"deferred_value", &create_deferred_value},
    {"document_title", &create_document_title},
    {"element_size", &create_element_size},
    {"window_event", &create_window_event},
    {"intersection", &create_intersection},
    {"clipboard_read", &create_clipboard_read},
    {"menu_aim", &create_menu_aim},
    {"draggable", &create_draggable},
    {"drop_target", &create_drop_target},
    {"file_dialog", &create_file_dialog},
}};

} // namespace

std::span<const Registration> registry() {
    return kRegistry;
}

std::unique_ptr<Behavior> create_behavior(std::string_view name) {
    for (const Registration& entry : kRegistry) {
        if (entry.name == name) {
            return entry.create();
        }
    }
    return nullptr;
}

bool is_registered(std::string_view name) {
    for (const Registration& entry : kRegistry) {
        if (entry.name == name) {
            return true;
        }
    }
    return false;
}

} // namespace tessera::ui::behavior
