// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/jsx/value_namespace.hpp"

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

// Front-end switches (ADR-065, docs/specs/custom-hooks-v1.md).
namespace tessera::compiler::jsx {

// ADR-140 section 1: the tier a unit is compiled for. Every construct of the common subset keeps
// its meaning in both tiers; a dynamic feature is accepted only with `Interpreted` and is a
// `TESSERA_TIER_DYNAMIC_*` diagnostic with `Compiled` (docs/specs/jsx-subset-v1-jsx.md section 19).
enum class Tier : std::uint8_t { Compiled = 0, Interpreted = 1 };

struct FrontEndOptions {
    // The tier this unit is analysed for (ADR-140 section 1). Defaults to the compiled tier, so
    // every existing caller keeps its behavior.
    Tier tier = Tier::Compiled;
    // Accept a project-declared `use...` function as a custom hook and expand it at each call site
    // (docs/specs/custom-hooks-v1.md). On by default since the expansion pass landed (#645): a
    // custom hook is a source-to-source rewrite, so a project that uses one produces the IR of the
    // hand-written component and a project that uses none is byte-identical to before.
    //
    // The switch remains so a caller can pin the old rejection: with it off a `use...` function is
    // `TESSERA_REACT_CUSTOM_HOOK` (jsx-subset-v1.md section 7), which is what the pre-#645 goldens
    // record.
    bool custom_hooks = true;

    // Leave the spellings of issue #1533 as written (entry patterns, handler `switch`, `forEach`,
    // destructured fields) instead of rewriting them. For the source analysis, which needs every
    // name where the user wrote it; the result does not lower.
    bool keep_entry_patterns = false;

    // The key set of the default locale's catalog (i18n-v1.md section 8.1), owned by the caller, or
    // null when the build has no catalog input. With it, `t("key")` of the i18n shim must name a
    // key of the set; without it the key is only checked to be a literal.
    const std::set<std::string>* catalog_keys = nullptr;

    // Optional output: every key a `t("key")` literal read, added by the shim pass. A caller that
    // compiles a whole project reports the catalog keys that never show up here (#1105).
    std::set<std::string>* used_catalog_keys = nullptr;

    // Optional output: the catalog ids the catalog lacks but a `t("key", "Default")` call covers
    // with its default value, id to the default as written. `tessera_codegen --extract-catalog`
    // appends them to the catalog.
    std::map<std::string, std::string>* defaulted_catalog_keys = nullptr;

    // Optional output (issue #1559): every built-in hook name the module calls, as written and as
    // it survives source-to-source lowering (a shim spelling and the canonical hook it becomes, a
    // built-in spliced from an expanded custom hook). Used by the build to write the used-hook set
    // for the app variant manifest. Owned by the caller; null when not collected.
    std::set<std::string>* used_hooks = nullptr;

    // Value namespaces the file imports from other project files, keyed by the local name (#1034).
    // Owned by the caller; null when there are none. `collect_imported_namespaces` builds it.
    const NamespaceTable* imported_namespaces = nullptr;

    // The target platform whose image decoders decide build-time format filtering (#1299 decision
    // 2, #1359), one of `tessera.json` `app.targets` (`windows`, `linux`; the CLI validates it).
    // A `<source type>` this target cannot decode is dropped with `TESSERA_JSX_PICTURE_SOURCE`
    // naming the source and the target. Empty uses the baseline PNG/JPEG/WebP decoder set.
    std::string image_target;

    // `tessera.json` `ui.hooks.allowed` (project-config-v1.md, issue #1559), owned by the caller;
    // null when the project has no `ui.hooks` allowlist and every known hook is accepted. When set,
    // a known hook not in the list is `TESSERA_REACT_HOOK_NOT_ALLOWED`, an error when
    // `hooks_strict` is true and a warning otherwise.
    const std::vector<std::string>* allowed_hooks = nullptr;
    bool hooks_strict = true;
};

} // namespace tessera::compiler::jsx
