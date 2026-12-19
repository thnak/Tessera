// SPDX-License-Identifier: MIT

#pragma once

#include <expected>
#include <functional>
#include <string>
#include <string_view>

namespace tessera::ui::style {

// `@import <url-or-string> [layer | layer(<name>)] [supports(<condition>)] [<media-query-list>];`
// (CSS Cascade 5; ADR-141 section 1). The prelude is split here and nothing is evaluated: the
// `Preparer` decides what to do with each part, so a malformed prelude is one diagnostic.
struct ImportPrelude {
    std::string specifier;
    bool has_layer = false;
    // Empty with `has_layer` set is the anonymous `layer` keyword form.
    std::string layer_name;
    bool has_supports = false;
    // The text inside `supports(...)`, exactly as written.
    std::string supports;
    // The remaining media query list; empty when the import carries none.
    std::string media;
};

struct ImportPreludeResult {
    bool ok = false;
    ImportPrelude prelude;
    std::string error;
};

[[nodiscard]] ImportPreludeResult parse_import_prelude(std::string_view prelude);

// What a resolver hands back. `id` is the file's canonical identity (an absolute or
// project-relative normalised path): it keys cycle detection and the once-only rule, so two
// spellings of one file must produce one id.
struct ImportedSource {
    std::string id;
    std::string text;
};

// A resolver refusal. `code` is a stable `TESSERA_CSS_IMPORT_*` code (an unresolved file, a path
// outside the project and its packages); the `Preparer` adds the import chain to the message.
struct ImportFailure {
    std::string code;
    std::string message;
};

// Resolves `specifier` as written in the file `importer_id` (empty for the root of a prepare call
// that was given no root id). Called at most once per distinct import position, never at run time.
using ImportResolver = std::function<std::expected<ImportedSource, ImportFailure>(
    std::string_view specifier, std::string_view importer_id)>;

// Codes of the diagnostics the `Preparer` itself raises for an `@import`. A resolver adds its own
// (`TESSERA_CSS_IMPORT_UNRESOLVED`, `TESSERA_CSS_IMPORT_OUTSIDE_ROOT`) through `ImportFailure`.
inline constexpr std::string_view kImportInvalidCode = "TESSERA_CSS_IMPORT_INVALID";
inline constexpr std::string_view kImportLateCode = "TESSERA_CSS_IMPORT_LATE";
inline constexpr std::string_view kImportCycleCode = "TESSERA_CSS_IMPORT_CYCLE";
inline constexpr std::string_view kImportTooDeepCode = "TESSERA_CSS_IMPORT_TOO_DEEP";
inline constexpr std::string_view kImportNoResolverCode = "TESSERA_CSS_IMPORT_NO_RESOLVER";

} // namespace tessera::ui::style
