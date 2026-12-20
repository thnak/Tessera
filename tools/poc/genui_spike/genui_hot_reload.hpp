// SPDX-License-Identifier: MIT

#pragma once

// Debug-build hot reload (ADR-140 section 7, issue #1801). The declarations and the implementation
// are compiled only when the build defines TESSERA_GENUI_HOT_RELOAD; CMake defines it for Debug
// configurations (or when TESSERA_GENUI_HOT_RELOAD is forced on for a test build), so a release
// artifact contains none of this code.

#if defined(TESSERA_GENUI_HOT_RELOAD)

#include "genui_instance.hpp"

#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::genui_spike {

// A stable signature of the hooks a module declares: per component, the state, ref, animated,
// effect, environment, behavior, service, resource, observable and mutation lists, with the ids,
// types and dependency counts that make a state slot addressable. Two units with the same signature
// share an instance's state; any hook that is added, removed, reordered or retyped changes it.
// Initial values are deliberately absent: editing `useState(0)` to `useState(5)` keeps the state.
[[nodiscard]] std::string hook_layout(const compiler::ir::Component& component);
[[nodiscard]] std::string hook_layout(const compiler::ir::IrModule& module);

// Re-lowers a changed TSX source and re-evaluates the instance in the running app (ADR-140 section
// 7, host 4): state survives a text edit when the hook layout is unchanged and is reset when the
// layout changes. A compile or build failure leaves the previous instance and tree in place.
class HotReloader {
public:
    struct Options {
        // Outlive the reloader: the package sources imports resolve through, and compile options
        // whose `units`/`grant` pointers the caller owns.
        const PackageSources* package = nullptr;
        CompileOptions compile;
        std::shared_ptr<const HostStyle> style;
        Instance::Options instance;
    };
    struct Report {
        bool kept_state = false;
        bool hook_layout_changed = false;
    };

    explicit HotReloader(Options options);
    ~HotReloader();
    HotReloader(const HotReloader&) = delete;
    HotReloader& operator=(const HotReloader&) = delete;

    // The first compile and build. A failure returns its diagnostic and leaves no instance.
    [[nodiscard]] std::optional<Diagnostic> load(std::string_view source);
    // Re-compile `source`, then replace the instance. State is restored only when the module's hook
    // layout matches the loaded one.
    [[nodiscard]] std::expected<Report, Diagnostic> reload(std::string_view source);

    [[nodiscard]] Instance* instance() noexcept {
        return instance_.get();
    }
    [[nodiscard]] const Instance* instance() const noexcept {
        return instance_.get();
    }
    [[nodiscard]] const std::shared_ptr<const CompiledUnit>& unit() const noexcept {
        return unit_;
    }

private:
    [[nodiscard]] std::unique_ptr<Instance>
    make_instance(std::shared_ptr<const CompiledUnit> unit) const;

    Options options_;
    std::shared_ptr<const CompiledUnit> unit_;
    std::unique_ptr<Instance> instance_;
};

} // namespace tessera::genui_spike

#endif // TESSERA_GENUI_HOT_RELOAD
