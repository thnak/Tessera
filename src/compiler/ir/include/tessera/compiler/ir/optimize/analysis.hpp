// SPDX-License-Identifier: MIT

// ADR-097 section 2: analyses are named, computed on first request and cached until a pass that
// changed the module does not preserve them.

#pragma once

#include "tessera/compiler/ir/module.hpp"

#include <concepts>
#include <cstddef>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

namespace tessera::compiler::ir::optimize {

// One stylesheet the project imports, as lowering saw it. The text is borrowed.
struct StylesheetText {
    std::string_view path;
    std::string_view text;
};

// What a pass may read besides the module: facts of the project the IR does not carry. An
// analysis is a pure function of the module and these inputs.
struct ProjectInputs {
    std::span<const StylesheetText> stylesheets;
};

// An analysis names itself with `kName` (the typed key), says what it computes in `Result` and
// computes it from a const module.
template<class A>
concept Analysis = requires(const IrModule& module, const ProjectInputs& inputs) {
    { A::kName } -> std::convertible_to<std::string_view>;
    typename A::Result;
    { A::compute(module, inputs) } -> std::same_as<typename A::Result>;
};

// What stays valid after a pass reported a change.
class PreservedAnalyses {
public:
    [[nodiscard]] static PreservedAnalyses all() {
        PreservedAnalyses preserved;
        preserved.all_ = true;
        return preserved;
    }
    [[nodiscard]] static PreservedAnalyses none() {
        return {};
    }

    template<Analysis A> PreservedAnalyses& keep() {
        names_.push_back(A::kName);
        return *this;
    }

    [[nodiscard]] bool preserves(std::string_view name) const;

private:
    bool all_ = false;
    std::vector<std::string_view> names_;
};

class AnalysisManager {
public:
    // `module` is held by reference: the manager always computes against the module's current
    // state, which is why a changing pass must invalidate what it does not preserve.
    AnalysisManager(const IrModule& module, ProjectInputs inputs)
        : module_(&module),
          inputs_(inputs) {}

    [[nodiscard]] const ProjectInputs& inputs() const noexcept {
        return inputs_;
    }

    template<Analysis A> [[nodiscard]] const typename A::Result& get() {
        Entry& entry = entry_for(A::kName);
        if (!entry.value) {
            entry.value = std::make_shared<typename A::Result>(A::compute(*module_, inputs_));
            ++entry.computations;
        }
        return *static_cast<const typename A::Result*>(entry.value.get());
    }

    // Drops every cached result `preserved` does not keep and starts a new module revision.
    void invalidate(const PreservedAnalyses& preserved);

    // The number of module states a pass has changed so far; 0 for the lowered module.
    [[nodiscard]] std::size_t revision() const noexcept {
        return revision_;
    }
    [[nodiscard]] bool cached(std::string_view name) const;
    // How often `name` was computed, across invalidations: the cache's observable effect.
    [[nodiscard]] std::size_t compute_count(std::string_view name) const;

private:
    struct Entry {
        std::string_view name;
        std::shared_ptr<void> value;
        std::size_t computations = 0;
    };

    Entry& entry_for(std::string_view name);

    const IrModule* module_;
    ProjectInputs inputs_;
    std::size_t revision_ = 0;
    std::vector<Entry> entries_;
};

} // namespace tessera::compiler::ir::optimize
