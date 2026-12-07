// SPDX-License-Identifier: MIT

// The project's compiled-in locale table (`<module>_locales.hpp`, issue #1234): one
// `tessera::appfw::SupportedLocale` per `tessera.json` `i18n.locales` entry, plus the default and
// fallback tags, so an app's composition root builds a `LocaleTable` from generated data instead
// of hand-keeping a `kLocales` array that duplicates the config.
//
// Only an `i18n` object emits the file: a project that never configures i18n gets exactly the
// output set it had before, with no empty file.

#pragma once

#include "project_identity.hpp"
#include "tessera/compiler/codegen/codegen.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::codegen::cli::internal {

// Emits `<module>_locales.hpp` for the project's `i18n` configuration, or an empty string when the
// config has no `i18n` object. `namespace_name` comes from `codegen.namespace` (the driver decides
// it, falling back to the per-component base namespace). Deterministic text.
[[nodiscard]] std::string emit_locales_header(std::string_view namespace_name,
                                              const ProjectIdentity& identity);

// Appends `<module>_locales.hpp` to `files` when the project has an `i18n` object, and does nothing
// otherwise. The namespace is `codegen.namespace` when set, else `module_name` (the name the
// generated bases use). The driver calls this so the assembly code stays a few lines.
void add_locales_file(std::string_view module_name, const ProjectIdentity& identity,
                      std::vector<tessera::compiler::codegen::GeneratedFile>& files);

} // namespace tessera::compiler::codegen::cli::internal
