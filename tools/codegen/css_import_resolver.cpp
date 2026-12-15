// SPDX-License-Identifier: MIT

#include "css_import_resolver.hpp"

#include <expected>
#include <optional>
#include <system_error>
#include <utility>

namespace tessera::compiler::codegen::cli::internal {

namespace fs = std::filesystem;
namespace style = tessera::ui::style;

struct CssImportResolver::State {
    ProjectIdentity identity;
    fs::path canonical_root;
    std::map<std::string, std::string> texts;
};

namespace {

std::unexpected<style::ImportFailure> refuse(std::string code, std::string message) {
    return std::unexpected(style::ImportFailure{std::move(code), std::move(message)});
}

bool is_remote(std::string_view specifier) {
    return specifier.contains("://") || specifier.starts_with("//") ||
           specifier.starts_with("data:");
}

// `pkg/rest` -> the package whose name is the first segment(s) and the rest; nullptr otherwise.
// A relative specifier (`./`, `../`) never names a package, so a folder that shares a package's
// name stays reachable by its relative spelling.
const PackageRootSpec* package_of(const ProjectIdentity& identity, std::string_view specifier,
                                  std::string_view& rest) {
    if (specifier.starts_with("./") || specifier.starts_with("../")) {
        return nullptr;
    }
    for (const PackageRootSpec& package : identity.packages) {
        if (specifier.size() > package.name.size() + 1 && specifier.starts_with(package.name) &&
            specifier[package.name.size()] == '/') {
            rest = specifier.substr(package.name.size() + 1);
            return &package;
        }
    }
    return nullptr;
}

std::string posix(const fs::path& path) {
    return path.generic_string();
}

} // namespace

CssImportResolver::CssImportResolver(const ProjectIdentity& identity)
    : state_(std::make_shared<State>()) {
    state_->identity = identity;
    std::error_code error;
    state_->canonical_root = fs::weakly_canonical(identity.root, error);
    if (error) {
        state_->canonical_root = identity.root;
    }
}

std::string CssImportResolver::id_of(const fs::path& file) const {
    std::error_code error;
    const fs::path canonical = fs::weakly_canonical(file, error);
    if (error) {
        return {};
    }
    const fs::path relative = canonical.lexically_relative(state_->canonical_root);
    if (relative.empty() || *relative.begin() == "..") {
        return {};
    }
    return posix(relative);
}

const std::string* CssImportResolver::text_of(const std::string& id) const {
    const auto found = state_->texts.find(id);
    return found == state_->texts.end() ? nullptr : &found->second;
}

const std::map<std::string, std::string>& CssImportResolver::imported() const {
    return state_->texts;
}

style::PrepareOptions CssImportResolver::options_for(const fs::path& root_sheet) {
    style::PrepareOptions options;
    // A sheet with no file (a source built from text) has no identity and no base directory.
    options.root_id = root_sheet.empty() ? std::string{} : id_of(root_sheet);
    options.resolver = [state = state_](std::string_view specifier, std::string_view importer)
        -> std::expected<style::ImportedSource, style::ImportFailure> {
        if (specifier.empty() || is_remote(specifier)) {
            return refuse("TESSERA_CSS_IMPORT_UNRESOLVED",
                          "\"" + std::string(specifier) +
                              "\" is a remote or empty import; only project files and package "
                              "files can be inlined at build time");
        }
        if (specifier.front() == '/') {
            return refuse("TESSERA_CSS_IMPORT_OUTSIDE_ROOT",
                          "\"" + std::string(specifier) +
                              "\" is an absolute path; import a project file relative to this one "
                              "or through a package");
        }
        std::string_view rest;
        fs::path target;
        if (importer.empty() && package_of(state->identity, specifier, rest) == nullptr) {
            return refuse(
                "TESSERA_CSS_IMPORT_UNRESOLVED",
                "\"" + std::string(specifier) +
                    "\" is relative, but this stylesheet has no file to resolve it against");
        }
        if (const PackageRootSpec* package = package_of(state->identity, specifier, rest)) {
            target = state->canonical_root / fs::path(package->root) / fs::path(rest);
        } else {
            target = state->canonical_root / fs::path(importer);
            target = target.parent_path() / fs::path(specifier);
        }
        std::error_code error;
        const fs::path canonical = fs::weakly_canonical(target, error);
        const fs::path relative =
            error ? fs::path{} : canonical.lexically_relative(state->canonical_root);
        if (relative.empty() || *relative.begin() == "..") {
            return refuse("TESSERA_CSS_IMPORT_OUTSIDE_ROOT",
                          "\"" + std::string(specifier) +
                              "\" resolves outside the project root and its packages");
        }
        const std::string id = posix(relative);
        const auto cached = state->texts.find(id);
        if (cached != state->texts.end()) {
            return style::ImportedSource{id, cached->second};
        }
        std::optional<std::string> text = read_file(canonical);
        if (!text) {
            std::error_code exists_error;
            if (fs::exists(canonical, exists_error)) {
                return refuse("TESSERA_CSS_IMPORT_READ",
                              "cannot read \"" + std::string(specifier) + "\" (" + id + ")");
            }
            return refuse("TESSERA_CSS_IMPORT_UNRESOLVED",
                          "\"" + std::string(specifier) + "\" does not name a file (" + id + ")");
        }
        state->texts.emplace(id, *text);
        return style::ImportedSource{id, std::move(*text)};
    };
    return options;
}

} // namespace tessera::compiler::codegen::cli::internal
