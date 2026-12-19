// SPDX-License-Identifier: MIT

#pragma once

#include "project_identity.hpp"
#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"

#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <string_view>

// The build-time resolver of CSS `@import` (ADR-141 section 1, issue #1804). The stylesheet engine
// inlines through an `ImportResolver` and knows nothing of the file system; this is the file
// system half: a relative specifier resolves against the importing file, a `<package>/<path>`
// specifier through the project's `PackageRoot`s (the same table TSX imports use), and every result
// must stay inside the project root after symlinks are resolved (#1475).
namespace tessera::compiler::codegen::cli::internal {

class CssImportResolver {
public:
    explicit CssImportResolver(const ProjectIdentity& identity);

    // The options that prepare the sheet at `root_sheet` (an on-disk path inside the project
    // root). The resolver they carry shares this object's state, so the texts it reads stay
    // available to `text_of` after the prepare call.
    [[nodiscard]] ui::style::PrepareOptions options_for(const std::filesystem::path& root_sheet);

    // The id a file has in a diagnostic chain: its path relative to the canonical project root, in
    // POSIX form. Empty when the file is outside the root.
    [[nodiscard]] std::string id_of(const std::filesystem::path& file) const;

    // The text of an imported file read during resolution, or nullptr when `id` was not read.
    [[nodiscard]] const std::string* text_of(const std::string& id) const;

    // Every imported file read so far, by id, in id order. A build that tracks its inputs lists
    // these next to the sheets the TSX sources import.
    [[nodiscard]] const std::map<std::string, std::string>& imported() const;

private:
    struct State;
    std::shared_ptr<State> state_;
};

} // namespace tessera::compiler::codegen::cli::internal
