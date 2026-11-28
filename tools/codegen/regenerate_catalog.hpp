// SPDX-License-Identifier: MIT

#pragma once

#include "project_identity.hpp"
#include "regenerate.hpp"
#include "tessera/harness/json_value.hpp"

#include <filesystem>
#include <set>
#include <string>

// The default-locale catalog input of a codegen run (docs/specs/i18n-v1.md section 8.1,
// store-i18n-shims-v1.md section 4.2): where the file is, the key set a `t("key")` is checked
// against, and the report of keys no `t()` reads.
namespace tessera::compiler::codegen::cli::internal {

// Reads the optional `i18n.catalogDir` and `i18n.defaultLocale` of tessera.json into `identity`
// (defaults `locales` and `en-US`); the other i18n fields belong to the runtime catalog build. Both
// name a path component, so an absolute path, a separator in the locale or a `..` escape is an
// error and `why` says which.
[[nodiscard]] bool read_i18n(const tessera::harness::JsonValue& config, ProjectIdentity& identity,
                             std::string& why);

struct CatalogInput {
    // False when the run has no catalog: no `--catalog` and no file at the derived location.
    bool loaded = false;
    std::string file; // as printed in a message
    std::set<std::string> keys;
    // Filled by the shim pass while the sources are parsed: every key a `t("key")` literal read.
    std::set<std::string> used;
};

// `--catalog FILE` (relative to `options.base_dir` when set), else
// `<root>/<catalogDir>/<defaultLocale>.json` of the project config when that file exists. An
// unreadable or malformed file is an error (reported, exit code 2); a missing derived file is not,
// since a project may not have a catalog yet.
[[nodiscard]] bool load_catalog_input(const Options& options, const ProjectIdentity& identity,
                                      Outcome& outcome, CatalogInput& catalog);

// One `TESSERA_I18N_UNUSED_KEY` finding per catalog key the sources never read, in key order: a
// warning, or an error with `Options::strict_catalog`.
void report_unused_catalog_keys(const Options& options, const CatalogInput& catalog,
                                Outcome& outcome);

} // namespace tessera::compiler::codegen::cli::internal
