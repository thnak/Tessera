// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/ir/component.hpp"
#include "tessera/compiler/ir/module.hpp"
#include "tessera/compiler/ir/types.hpp"
#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/lowering/custom_element.hpp"
#include "tessera/compiler/lowering/hook_lowering.hpp"
#include "tessera/compiler/rules/analyzed_module.hpp"

#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::ir::optimize {
struct PipelineConfig;
struct PipelineReport;
} // namespace tessera::compiler::ir::optimize

// Slice 7 of docs/design/jsx-ir-lowering.md: lower the returned JSX element of one analysed
// component to the IR node tree of docs/specs/ir-v1.md section 3, on top of the hook and binding
// data of slice 6. Component references (slice 9), conditionals and loops (slice 8), the type table
// (slice 4), custom elements (slice 11) and lowercase HTML aliases (slice 13) are rejected with
// TESSERA_IR_* diagnostics.
namespace tessera::compiler::lowering {

// One fully lowered component: the IR component plus the bindings that belong to the module rather
// than to the component (docs/specs/ir-v1.md sections 1 and 6).
struct LoweredComponent {
    ir::Component component;
    std::vector<ir::Binding> bindings; // sorted by id, from slice 6
    // Issue #463: the `styles.<class>` references this component resolved, so the module pass can
    // report a class of its CSS module that no TSX reads.
    std::vector<CssModuleUse> css_module_uses;
    // Issue #1209: non-fatal findings of this component, for example a document tag with no
    // effect (`TESSERA_JSX_HTML_DOCUMENT_TAG`). The module pass carries them to the project.
    std::vector<jsx::Diagnostic> warnings;
};

using NodeLoweringErrors = std::vector<jsx::Diagnostic>;
using LoweredComponentResult = std::expected<LoweredComponent, NodeLoweringErrors>;

// Lowers hooks (slice 6) and then the returned element. `analysis` and `component` must match and
// the analysis must have succeeded, as for `lower_hooks`. Node ids are `node::N` in source
// pre-order from 1 (decision 2); `componentId` and `uiId` are left empty for slice 10, and
// `automationId` is filled from the attribute of the same name when present. Handler records for
// arrows written directly in JSX continue the `handler::N` numbering of the declared handlers, and
// `Ref::target` is filled for every ref attribute.
//
// A failing component yields diagnostics and no component data at all (first error only).
[[nodiscard]] LoweredComponentResult lower_component(const HookLoweringContext& context);

// One parsed and analysed file of the project (slice 9; file reading stays with the caller,
// decision 13). `file` is the project-relative POSIX path without a leading "./".
struct ModuleSource {
    std::string_view file;
    const jsx::Module* module = nullptr;
    const rules::AnalyzedModule* analysis = nullptr;
    const jsx::SourceMap* source_map = nullptr;
    // ADR-122 decision 4: the source runs in a host that supplies `onAction(name, payload)`, so a
    // handler may call it. Off for every compiled project; the sandbox sets it on its own sources,
    // so the builtin is not a compiled-tier language feature.
    bool host_actions = false;
};

// One non-fatal finding of the project pass. `file` is the project-relative POSIX path the
// diagnostic's span is measured in, so a consumer prints the right location without guessing.
struct LoweringWarning {
    std::string file;
    jsx::Diagnostic diagnostic;
};

// All components of a project plus its module-level data. `components` are sorted by source file
// and then by name (ir-v1 section 11) and `bindings` by id; `componentId`/`uiId` stay empty for
// slice 10. `types` is the record type table of ADR-051, sorted by `name` and empty when the
// project declares no record (so a module without records is byte-identical to the IR before it
// existed).
struct LoweredModule {
    std::string name;
    std::vector<ir::Component> components;
    std::vector<ir::Binding> bindings;
    std::vector<ir::StylesheetRef> stylesheets; // sorted by path, one entry per file
    std::vector<ir::RecordType> types;          // sorted by name, empty when none is declared
    std::vector<ir::Store> stores;              // issue #1102: zustand-shim stores, sorted by name
    // ADR-140 section 1 (#1796): the union of the units' dynamic features, sorted and unique.
    // Empty for a common-subset project, so its IR is byte-identical to before.
    std::vector<std::string> dynamic_features;
    // Issue #463: non-fatal findings of the project pass, sorted by file then class, for example
    // `TESSERA_CSS_MODULE_UNUSED_CLASS`. Empty when there is nothing to report. The file is
    // carried alongside because a `jsx::Diagnostic` span is relative to the file it was resolved
    // through, and an unused-class warning points at the import site in the importing TSX.
    std::vector<LoweringWarning> warnings;
};

using ModuleLoweringResult = std::expected<LoweredModule, NodeLoweringErrors>;

// Lowers one file with no cross-file imports; a relative import is an error here (use
// `lower_project`). Component references resolve to components declared in the same file. Mutual
// recursion is supported because references are not inlined (a `Component` node names its target).
[[nodiscard]] ModuleLoweringResult lower_module(const ModuleSource& source,
                                                std::string_view module_name);

// One resolved package root (ADR-014 project config): a bare specifier imports files under `root`,
// so `from "tessera-ui/Button"` resolves to `<root>/Button` and a bare `from "tessera-ui"` to
// `<root>/index`. `root` is a project-relative POSIX path without a leading `./`, matching the
// `ModuleSource::file` form.
struct PackageRoot {
    std::string_view name;
    std::string_view root;
};

// Joins `base` and a relative import source and collapses `.`/`..` segments, producing the same
// project-relative POSIX form `ModuleSource::file` uses (no leading `./`, no extension handling).
// Shared with the driver so import discovery and lowering cannot disagree about a path.
[[nodiscard]] std::string join_project_path(std::string_view base, std::string_view relative);

// One stylesheet the caller has read for a side-effect `import "./x.css"` (issue #80). `path` is
// the project-relative POSIX path in the `ModuleSource::file` form; `text` is the file content,
// hashed into `ir::StylesheetRef::hash`. A CSS import that names no entry (missing or unreadable
// file) is `TESSERA_IR_STYLESHEET_MISSING` at the import span.
struct StylesheetFile {
    std::string_view path;
    std::string_view text;
};

// Lowers every file of a project. Relative imports (`./X`, `../X`) are resolved against `files`,
// each imported name must be a component, type alias or constant of the target (directly or through
// its type re-exports), and an import cycle is an error. A component reference resolves to the
// local component of that name first, then to an import; an unknown tag is a
// `TESSERA_IR_UNSUPPORTED` naming it. Type-only imports (`import type`), `as` renames and `export
// type { ... }` re-exports resolve for a component's props type exactly as a same-file alias does
// (issue #70).
[[nodiscard]] ModuleLoweringResult lower_project(std::span<const ModuleSource> files,
                                                 std::string_view module_name);

// As above, with the project's package roots: a bare specifier (`from "tessera-ui"`,
// `from "tessera-ui/Button"`) resolves inside the matching root and then follows the ordinary
// cross-file rules. `"tessera"` (framework hooks/intrinsics/library components) and `"react"`
// stay built-in and are never package imports. An unknown package is `TESSERA_IR_UNSUPPORTED`; a
// known package without the named file is `TESSERA_IR_UNRESOLVED`.
[[nodiscard]] ModuleLoweringResult lower_project(std::span<const ModuleSource> files,
                                                 std::string_view module_name,
                                                 std::span<const PackageRoot> packages);

// As above, with the stylesheets the project's CSS imports resolve against.
[[nodiscard]] ModuleLoweringResult lower_project(std::span<const ModuleSource> files,
                                                 std::string_view module_name,
                                                 std::span<const PackageRoot> packages,
                                                 std::span<const StylesheetFile> stylesheets);

// As above, with the optimize stage's settings (ADR-097; `compiler` of tessera.json). `report`,
// when not null, receives the remarks and dumps of the passes; a remark that is a warning is also
// in `LoweredModule::warnings` either way. The overloads above run the stage with its defaults.
[[nodiscard]] ModuleLoweringResult
lower_project(std::span<const ModuleSource> files, std::string_view module_name,
              std::span<const PackageRoot> packages, std::span<const StylesheetFile> stylesheets,
              const ir::optimize::PipelineConfig& optimize, ir::optimize::PipelineReport* report);

// As above, with the project's custom-element manifests (issue #1432 slice 6): `<CustomElement
// element="Id">` resolves against `custom_elements`, its props are checked against the manifest
// and its event bindings get the generated payload record in `LoweredModule::types`. The overload
// without manifests lowers `<CustomElement>` with no known element (every `element` is unknown).
[[nodiscard]] ModuleLoweringResult
lower_project(std::span<const ModuleSource> files, std::string_view module_name,
              std::span<const PackageRoot> packages, std::span<const StylesheetFile> stylesheets,
              std::span<const CustomElementSpec> custom_elements);

[[nodiscard]] ModuleLoweringResult
lower_project(std::span<const ModuleSource> files, std::string_view module_name,
              std::span<const PackageRoot> packages, std::span<const StylesheetFile> stylesheets,
              std::span<const CustomElementSpec> custom_elements,
              const ir::optimize::PipelineConfig& optimize, ir::optimize::PipelineReport* report);

} // namespace tessera::compiler::lowering
