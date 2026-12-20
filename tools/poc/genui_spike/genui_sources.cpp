// SPDX-License-Identifier: MIT

// The host-staged source sets (ADR-122 decision 7, ADR-140 section 3.4): the package files every
// unit may reach and the closed unit-origin set a relative import resolves through. Both are plain
// in-memory maps; neither ever opens a file.

#include "genui_compile.hpp"

#include <algorithm>
#include <utility>

namespace tessera::genui_spike {

void UnitSources::add(std::string path, std::string text) {
    bytes_ += text.size();
    files_[std::move(path)] = std::move(text);
}

const std::string* UnitSources::find(std::string_view path) const {
    const auto found = files_.find(std::string(path));
    return found == files_.end() ? nullptr : &found->second;
}

std::vector<std::string> UnitSources::paths() const {
    std::vector<std::string> out;
    out.reserve(files_.size());
    for (const auto& entry : files_) {
        out.push_back(entry.first);
    }
    std::ranges::sort(out);
    return out;
}

void PackageSources::add(std::string path, std::string text) {
    bytes_ += text.size();
    files_[std::move(path)] = std::move(text);
}

const std::string* PackageSources::find(std::string_view path) const {
    const auto found = files_.find(std::string(path));
    return found == files_.end() ? nullptr : &found->second;
}

std::vector<std::string> PackageSources::paths() const {
    std::vector<std::string> out;
    out.reserve(files_.size());
    for (const auto& entry : files_) {
        out.push_back(entry.first);
    }
    std::ranges::sort(out);
    return out;
}

} // namespace tessera::genui_spike
