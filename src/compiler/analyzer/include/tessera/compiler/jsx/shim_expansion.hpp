// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/jsx/module_ast.hpp"

#include <map>
#include <set>
#include <string>

// Shim packages (ADR-058 class B; docs/specs/router-shim-v1.md, docs/specs/store-i18n-shims-v1.md).
//
// A shim keeps a popular npm package's import specifier and a documented API subset and is
// implemented natively. This pass is the front-end half: it checks every import of a shim package
// against that package's coverage table and rewrites the covered forms into constructs the rules,
// lowering and code generation already accept, so no shim reaches the IR.
//
// It never emulates silently. A name outside the table, a covered name written in a form outside
// the table, and a covered name whose lowering has not landed are each a diagnostic that names the
// supported form (`TESSERA_SHIM_UNSUPPORTED`, `TESSERA_SHIM_FORM`).
namespace tessera::compiler::jsx {

// Checks and rewrites `module` in place; the import items of shim packages are removed, because
// the package has no source to resolve. Runs before the rules, from `expand_custom_hooks`.
//
// `catalog` is the default locale's catalog key set (null: not checked): a `t("key")` literal
// outside it is `TESSERA_SHIM_FORM` naming the nearest keys (store-i18n-shims-v1.md section 4.2).
// `used` (null: not collected) receives every key a `t("key")` literal reads. `defaulted` (null:
// not collected) receives each catalog id the catalog lacks that a call covers with a default
// value, with that default as written (`{{name}}` placeholders intact): what an extraction adds.
void expand_shims(Module& module, DiagnosticSink& sink,
                  const std::set<std::string>* catalog = nullptr,
                  std::set<std::string>* used = nullptr,
                  std::map<std::string, std::string>* defaulted = nullptr);

// Binds the stores `declaring` (already expanded, so its `stores` is filled) exports to the names
// `importer` imports from `import_source` (issue #1113). Call it for each project import before
// `expand_shims(importer)`; the pass then rewrites the importer's hook calls against the store and
// drops the import names. `declaring` must outlive the importer's analysis.
void import_stores(Module& importer, const Module& declaring, std::string_view import_source);

// Binds the record aliases `declaring` exports that `importer` imports from `import_source`
// (issue #1187 item 1): one `ImportedOutletType` per imported name, holding a clone of the
// declaring record's object type under the import's local name. Call it for each project import
// before `expand_shims(importer)`; the router shim then synthesizes the reader's outlet context
// from the clone, keyed by the declaring record's canonical name. The clone owns its shape, so
// `declaring` need only outlive this call.
void import_outlet_types(Module& importer, const Module& declaring, std::string_view import_source);

// Binds the contexts `declaring` exports that `importer` imports from `import_source` (issue
// #1533), with the object types their values name. An `as` alias is not bound: a provider and a
// consumer meet by the context's name. The clones own their shape.
void import_contexts(Module& importer, const Module& declaring, std::string_view import_source);

// ADR-128: binds the pure helpers `declaring` exports that `importer` imports from
// `import_source`, under the local names. `declaring` must already be expanded. Runs before
// `expand_custom_hooks` of the importer, which inlines the calls.
void import_helpers(Module& importer, const Module& declaring, std::string_view import_source);

// True for a package specifier this pass owns (`react-router-dom`, `zustand`, ...).
[[nodiscard]] bool is_shim_package(std::string_view specifier) noexcept;

} // namespace tessera::compiler::jsx
