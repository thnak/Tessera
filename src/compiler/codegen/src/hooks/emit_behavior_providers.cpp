// SPDX-License-Identifier: MIT

#include "emit_behavior_callbacks.hpp"
#include "emit_behavior_providers.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

// A behavior added to src/compiler/analyzer/hooks-manifest.json must get a row here and a
// `create_<behavior>()` in the engine; `hook_provider_manifest` holds the three lists together.
constexpr BehaviorProvider kBehaviorProviders[] = {
    {"press_feedback", "tessera/ui/behavior/press_feedback.hpp",
     "tessera::ui::behavior::create_press_feedback"},
    {"focus_trap", "tessera/ui/behavior/focus_trap.hpp",
     "tessera::ui::behavior::create_focus_trap"},
    {"roving_focus", "tessera/ui/behavior/roving_focus.hpp",
     "tessera::ui::behavior::create_roving_focus"},
    {"scroll_lock", "tessera/ui/behavior/scroll_lock.hpp",
     "tessera::ui::behavior::create_scroll_lock"},
    {"hotkeys", "tessera/ui/behavior/hotkeys.hpp", "tessera::ui::behavior::create_hotkeys"},
    {"clipboard_copy", "tessera/ui/behavior/clipboard_copy.hpp",
     "tessera::ui::behavior::create_clipboard_copy"},
    {"clipboard_read", "tessera/ui/behavior/clipboard_read.hpp",
     "tessera::ui::behavior::create_clipboard_read"},
    {"overflow", "tessera/ui/behavior/overflow.hpp", "tessera::ui::behavior::create_overflow"},
    {"interactive_role", "tessera/ui/behavior/interactive_role.hpp",
     "tessera::ui::behavior::create_interactive_role"},
    {"announce", "tessera/ui/behavior/announce.hpp", "tessera::ui::behavior::create_announce"},
    {"transition", "tessera/ui/behavior/transition.hpp",
     "tessera::ui::behavior::create_transition"},
    {"deferred_value", "tessera/ui/behavior/deferred_value.hpp",
     "tessera::ui::behavior::create_deferred_value"},
    {"document_title", "tessera/ui/behavior/document_title.hpp",
     "tessera::ui::behavior::create_document_title"},
    {"element_size", "tessera/ui/behavior/element_size.hpp",
     "tessera::ui::behavior::create_element_size"},
    {"window_event", "tessera/ui/behavior/window_event.hpp",
     "tessera::ui::behavior::create_window_event"},
    {"intersection", "tessera/ui/behavior/intersection.hpp",
     "tessera::ui::behavior::create_intersection"},
    {"menu_aim", "tessera/ui/behavior/menu_aim.hpp", "tessera::ui::behavior::create_menu_aim"},
    {"draggable", "tessera/ui/behavior/draggable.hpp", "tessera::ui::behavior::create_draggable"},
    {"drop_target", "tessera/ui/behavior/drop_target.hpp",
     "tessera::ui::behavior::create_drop_target"},
    {"file_dialog", "tessera/ui/behavior/file_dialog.hpp",
     "tessera::ui::behavior::create_file_dialog"},
};

} // namespace

const BehaviorProvider* find_behavior_provider(std::string_view name) {
    for (const BehaviorProvider& provider : kBehaviorProviders) {
        if (provider.name == name) {
            return &provider;
        }
    }
    return nullptr;
}

bool check_behavior_providers(const ir::Component& component, std::string& error) {
    for (const ir::Behavior& behavior : component.behaviors) {
        if (find_behavior_provider(behavior.behavior) == nullptr) {
            error = "TESSERA_BEHAVIOR_UNKNOWN: behavior `" + behavior.id + "` of component `" +
                    component.name + "` names `" + behavior.behavior +
                    "`, which is not an engine behavior";
            return false;
        }
    }
    return true;
}

std::vector<std::string> behavior_headers(const ir::Component& component) {
    std::vector<std::string> headers;
    for (const ir::Behavior& behavior : component.behaviors) {
        if (model_backed_behavior(behavior)) {
            continue;
        }
        if (const BehaviorProvider* provider = find_behavior_provider(behavior.behavior)) {
            headers.emplace_back(provider->header);
        }
    }
    std::sort(headers.begin(), headers.end());
    headers.erase(std::unique(headers.begin(), headers.end()), headers.end());
    return headers;
}

} // namespace tessera::compiler::codegen::internal
