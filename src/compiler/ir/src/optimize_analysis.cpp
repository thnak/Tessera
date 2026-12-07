// SPDX-License-Identifier: MIT

#include "tessera/compiler/ir/optimize/analysis.hpp"

#include <algorithm>
#include <utility>

namespace tessera::compiler::ir::optimize {

bool PreservedAnalyses::preserves(std::string_view name) const {
    return all_ || std::ranges::find(names_, name) != names_.end();
}

AnalysisManager::Entry& AnalysisManager::entry_for(std::string_view name) {
    for (Entry& entry : entries_) {
        if (entry.name == name) {
            return entry;
        }
    }
    entries_.push_back(Entry{name, nullptr, 0});
    return entries_.back();
}

void AnalysisManager::invalidate(const PreservedAnalyses& preserved) {
    ++revision_;
    for (Entry& entry : entries_) {
        if (!preserved.preserves(entry.name)) {
            entry.value.reset();
        }
    }
}

bool AnalysisManager::cached(std::string_view name) const {
    return std::ranges::any_of(
        entries_, [&](const Entry& entry) { return entry.name == name && entry.value != nullptr; });
}

std::size_t AnalysisManager::compute_count(std::string_view name) const {
    for (const Entry& entry : entries_) {
        if (entry.name == name) {
            return entry.computations;
        }
    }
    return 0;
}

} // namespace tessera::compiler::ir::optimize
