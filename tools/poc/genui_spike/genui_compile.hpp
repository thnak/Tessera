// SPDX-License-Identifier: MIT

#pragma once

#include "genui_types.hpp"
#include "tessera/compiler/ir/module.hpp"
#include "tessera/compiler/services/manifest_types.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace tessera::genui_spike {

// The package sources the sandbox can resolve at run time (ADR-122 decision 7), keyed by the
// project-relative path the lowering expects (`packages/tessera-ui/Button.tsx`). The host owns the
// bytes and shares them between every compile; this is the "embedded sources" path the spike
// measures against a pre-lowered one.
class PackageSources {
public:
    static constexpr std::string_view kName = "tessera-ui";
    static constexpr std::string_view kRoot = "packages/tessera-ui";

    void add(std::string path, std::string text);
    [[nodiscard]] const std::string* find(std::string_view path) const;
    [[nodiscard]] std::size_t count() const noexcept {
        return files_.size();
    }
    [[nodiscard]] std::size_t bytes() const noexcept {
        return bytes_;
    }
    [[nodiscard]] std::vector<std::string> paths() const;
    // Every `*.tsx` of `directory` (the repository's packages/tessera-ui), the way a desktop host
    // would stage them. Defined in genui_package_fs.cpp so the rest of the library never opens a
    // file.
    [[nodiscard]] static PackageSources from_directory(const std::string& directory);

private:
    std::unordered_map<std::string, std::string> files_;
    std::size_t bytes_ = 0;
};

// What the sandbox lets a source import (ADR-122 decision 3). A source may import only the built-in
// modules, and from the package only the components in `components` (empty means every one).
struct Policy {
    std::vector<std::string> modules = {"tessera", "react"};
    bool allow_package = true;
    std::vector<std::string> components;
};

struct CompileOptions {
    SandboxLimits limits;
    Policy policy;
    // The project salt the automation ids are hashed with; ids must be assigned for a scene to have
    // handlers, so it is never empty here.
    std::string salt = "genui";
    // The component to show; empty takes the first one the source declares.
    std::string component;
    // The services the host grants (ADR-122 decision 5): the front end type-checks the source
    // against this manifest, so a method that is not granted is a diagnostic before anything runs.
    // Null grants none.
    const compiler::services::ServicesManifest* grant = nullptr;
    // Absent means untimed.
    Clock clock;
};

// The immutable result of compiling one source: the lowered IR and the component to show. Shared
// by every instance of that source (the compile cache's value) and never mutated after creation.
struct CompiledUnit {
    compiler::ir::IrModule module;
    std::size_t component = 0;
    std::size_t source_bytes = 0;
    std::size_t ir_nodes = 0;
    StageTimes times;

    [[nodiscard]] const compiler::ir::Component& selected() const {
        return module.components[component];
    }
};

// parse -> policy -> analyze -> lower -> identity, in process, from text. Every failure is one
// Diagnostic; nothing throws and nothing partially succeeds.
[[nodiscard]] std::expected<std::shared_ptr<const CompiledUnit>, Diagnostic>
compile(std::string_view source, const PackageSources& package, const CompileOptions& options);

// Counts the nodes of an IR tree (children, fallbacks and list templates), for the memory report.
[[nodiscard]] std::size_t count_ir_nodes(const compiler::ir::IrModule& module);

} // namespace tessera::genui_spike
