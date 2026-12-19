// SPDX-License-Identifier: MIT
//
// Whether a media or environment change can alter a prepared sheet's cascade (split out of
// prepared_stylesheet.cpp so that file stays under the source-size gate).

#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"

#include <string>
#include <vector>

namespace tessera::ui::style {

bool PreparedStyleSheet::media_answer_can_change(const MediaContext& before,
                                                 const MediaContext& after) const {
    // The same `evaluate(list, context)` call the resolve step (`CompiledStyleSheet::resolve`)
    // makes, so this cannot disagree with the cascade about which rules apply: an item's
    // participation is determined by that boolean alone. Two contexts that agree on every list
    // produce the same cascade, so a resize between them is a layout pass and nothing more.
    for (const PreparedItem& item : items) {
        for (const MediaQueryList& list : item.media) {
            if (evaluate(list, before) != evaluate(list, after)) {
                return true;
            }
        }
    }
    return false;
}

bool PreparedStyleSheet::environment_answer_can_change(const StyleEnvironment& before,
                                                       const StyleEnvironment& after) const {
    if (before == after) {
        return false;
    }
    std::vector<std::string> names;
    for (const PreparedItem& item : items) {
        for (const Declaration& declaration : item.declarations) {
            if (declaration.value.find('(') == std::string::npos) {
                continue;
            }
            names.clear();
            collect_env_references(declaration.value, names);
            for (const std::string& name : names) {
                const std::string* old_value = before.find(name);
                const std::string* new_value = after.find(name);
                if ((old_value == nullptr) != (new_value == nullptr) ||
                    (old_value != nullptr && *old_value != *new_value)) {
                    return true;
                }
            }
        }
    }
    return false;
}

} // namespace tessera::ui::style
