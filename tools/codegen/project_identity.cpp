// SPDX-License-Identifier: MIT

// Project identity and import resolution for the codegen CLI (docs/specs/project-config-v1.md,
// docs/specs/automation-ids-v1.md section 2, issue #70).

#include "project_identity.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"

#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>

namespace tessera::compiler::codegen::cli::internal {
namespace {

namespace fs = std::filesystem;
namespace lowering = tessera::compiler::lowering;

} // namespace

void report(Outcome& outcome, bool is_error, std::string text) {
    DiagnosticRecord record;
    // A message with no structured diagnostic behind it is still an entry in the document: a page
    // that showed an empty list for a failed run would be lying about what happened.
    record.severity = is_error ? "error" : "warning";
    record.message = text;
    report(outcome, is_error, std::move(text), std::move(record));
}

void report(Outcome& outcome, bool is_error, std::string text, DiagnosticRecord record) {
    if (is_error) {
        record.severity = "error";
    }
    outcome.messages.push_back(Message{is_error, std::move(text), std::move(record)});
    if (is_error) {
        outcome.exit_code = outcome.exit_code == 0 ? 1 : outcome.exit_code;
    }
}

std::optional<std::string> read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

bool inside_project_root(const ProjectIdentity& identity, const fs::path& target) {
    std::error_code error;
    const fs::path canonical_root = fs::weakly_canonical(identity.root, error);
    if (error) {
        return false;
    }
    const fs::path canonical_target = fs::weakly_canonical(target, error);
    if (error) {
        return false;
    }
    // Compare whole path components, so `/project-x` is not read as inside `/project`.
    auto root_it = canonical_root.begin();
    auto target_it = canonical_target.begin();
    for (; root_it != canonical_root.end(); ++root_it, ++target_it) {
        if (target_it == canonical_target.end() || *root_it != *target_it) {
            return false;
        }
    }
    return true;
}

std::optional<fs::path> resolve_inside_root(const ProjectIdentity& identity,
                                            const fs::path& relative) {
    const fs::path target = identity.root / relative;
    if (!inside_project_root(identity, target)) {
        return std::nullopt;
    }
    return target;
}

bool is_package_source(const ProjectIdentity& identity, std::string_view path) {
    for (const PackageRootSpec& package : identity.packages) {
        if (path.size() > package.root.size() && path.starts_with(package.root) &&
            path[package.root.size()] == '/') {
            return true;
        }
    }
    return false;
}

std::optional<std::string> import_target(std::string_view from_file, std::string_view specifier,
                                         const ProjectIdentity& identity) {
    if (specifier == "tessera" || specifier == "react") {
        return std::nullopt;
    }
    if (specifier.starts_with("./") || specifier.starts_with("../")) {
        const std::size_t slash = from_file.rfind('/');
        const std::string_view base =
            slash == std::string_view::npos ? std::string_view() : from_file.substr(0, slash);
        return lowering::join_project_path(base, specifier) + ".tsx";
    }
    for (const PackageRootSpec& package : identity.packages) {
        if (specifier == package.name) {
            return lowering::join_project_path(package.root, "index") + ".tsx";
        }
        if (specifier.size() > package.name.size() &&
            specifier.compare(0, package.name.size(), package.name) == 0 &&
            specifier[package.name.size()] == '/') {
            return lowering::join_project_path(package.root,
                                               specifier.substr(package.name.size() + 1)) +
                   ".tsx";
        }
    }
    return std::nullopt;
}

} // namespace tessera::compiler::codegen::cli::internal
