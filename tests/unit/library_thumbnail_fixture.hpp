// SPDX-License-Identifier: MIT

// The fixture of the `library_thumbnail_states` test: the real library Thumbnail with the Skeleton
// and Icon it composes (packages/tessera-ui, text passed in by the emit tool) under a parent that
// renders every frame state. The emit tool compiles it to `*.g.hpp` at build time.

#pragma once

#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/module.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/compiler/rules/analyze.hpp"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace tessera::test::thumbnail_states {

namespace ir = tessera::compiler::ir;
namespace jsx = tessera::compiler::jsx;
namespace lowering = tessera::compiler::lowering;
namespace rules = tessera::compiler::rules;

inline constexpr const char* kHost =
    "import { useState } from \"tessera\";\n"
    "import { Thumbnail } from \"./Thumbnail\";\n"
    "export function Host() {\n"
    "  const [removed, setRemoved] = useState<int>(0);\n"
    "  return (\n"
    "    <View>\n"
    "      <Thumbnail label=\"idle\" src=\"assets/a.png\" />\n"
    "      <Thumbnail label=\"loading\" loading={true} />\n"
    "      <Thumbnail label=\"empty\" empty={true} placeholder=\"blank\" />\n"
    "      <Thumbnail label=\"both\" loading={true} empty={true} />\n"
    "      <Thumbnail label=\"uploading\" src=\"assets/a.png\" uploading={true} progress={40} />\n"
    "      <Thumbnail label=\"over\" src=\"assets/a.png\" uploading={true} progress={150} />\n"
    "      <Thumbnail label=\"removable\" src=\"assets/a.png\" removable={true}\n"
    "                 removeLabel=\"Remove photo\" onRemove={() => setRemoved(removed + 1)} />\n"
    "      <Text>{removed}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

struct Source {
    std::string name;
    std::string text;
};

// Compiles the host and the library sources through the real front end. Nullopt with `error`
// set on any diagnostic.
inline std::optional<ir::IrModule> compile(const std::vector<Source>& library, std::string& error) {
    std::vector<Source> all = library;
    all.push_back(Source{"ui/Host.tsx", kHost});
    std::vector<jsx::ModuleParseResult> parsed;
    std::vector<std::unique_ptr<jsx::SourceMap>> maps;
    std::vector<rules::AnalyzedModule> analyzed;
    parsed.reserve(all.size());
    analyzed.reserve(all.size());
    for (const Source& source : all) {
        parsed.push_back(jsx::parse_module(source.text));
        maps.push_back(std::make_unique<jsx::SourceMap>(source.text));
        if (!parsed.back().ok()) {
            error = source.name + " does not parse";
            return std::nullopt;
        }
        analyzed.push_back(rules::analyze_module(*parsed.back().root, *maps.back(), {}, nullptr,
                                                 nullptr, nullptr));
        if (analyzed.back().has_errors()) {
            error = source.name +
                    ": analysis: " + std::string(analyzed.back().diagnostics.front().code) + ": " +
                    analyzed.back().diagnostics.front().message;
            return std::nullopt;
        }
    }
    std::vector<lowering::ModuleSource> sources;
    for (std::size_t i = 0; i < all.size(); ++i) {
        sources.push_back(
            lowering::ModuleSource{all[i].name, parsed[i].root.get(), &analyzed[i], maps[i].get()});
    }
    lowering::ModuleLoweringResult lowered = lowering::lower_project(sources, "thumbnail_states");
    if (!lowered) {
        error = "lowering: " + std::string(lowered.error().front().code) + ": " +
                lowered.error().front().message;
        return std::nullopt;
    }
    ir::IrModule module;
    module.name = lowered->name;
    module.components = std::move(lowered->components);
    module.bindings = std::move(lowered->bindings);
    module.stylesheets = std::move(lowered->stylesheets);
    module.types = std::move(lowered->types);
    if (!tessera::compiler::ids::assign_identity(module, "thumbnail_states").has_value()) {
        error = "identity assignment failed";
        return std::nullopt;
    }
    return module;
}

} // namespace tessera::test::thumbnail_states
