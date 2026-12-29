// SPDX-License-Identifier: MIT

#pragma once

#include "scene_project.hpp"

#include <span>
#include <string>
#include <string_view>

// The path rules of the preview's project walk (project_walk.hpp).
namespace tessera::compiler::codegen::cli {

// POSIX separators and no leading `./` (automation-ids-v1 section 2.1), so a `\` from a Windows
// path does not give a document no Linux run reproduces.
[[nodiscard]] inline std::string normalize_project_path(std::string_view file) {
    std::string path(file);
    for (char& character : path) {
        if (character == '\\') {
            character = '/';
        }
    }
    while (path.rfind("./", 0) == 0) {
        path.erase(0, 2);
    }
    return path;
}

[[nodiscard]] inline const ProjectFile* find_file(std::span<const ProjectFile> files,
                                                  std::string_view path) {
    for (const ProjectFile& file : files) {
        if (normalize_project_path(file.path) == path) {
            return &file;
        }
    }
    return nullptr;
}

[[nodiscard]] inline std::string directory_of(std::string_view path) {
    const std::size_t slash = path.rfind('/');
    return slash == std::string_view::npos ? std::string() : std::string(path.substr(0, slash));
}

[[nodiscard]] inline std::string without_source_extension(std::string_view path) {
    for (const std::string_view extension :
         {std::string_view(".tsx"), std::string_view(".jsx"), std::string_view(".ts")}) {
        if (path.size() > extension.size() &&
            path.compare(path.size() - extension.size(), extension.size(), extension) == 0) {
            return std::string(path.substr(0, path.size() - extension.size()));
        }
    }
    return std::string(path);
}

// The source file an extension-less relative import names, or null. Mirrors the lowering's rule
// (`find_project_file`: the path without its extension), so the walk reaches exactly the files
// the lowering will ask for.
[[nodiscard]] inline const ProjectFile* find_import_target(std::span<const ProjectFile> sources,
                                                           std::string_view key) {
    for (const ProjectFile& file : sources) {
        if (without_source_extension(normalize_project_path(file.path)) == key) {
            return &file;
        }
    }
    return nullptr;
}

[[nodiscard]] inline bool is_relative(std::string_view specifier) {
    return specifier.rfind("./", 0) == 0 || specifier.rfind("../", 0) == 0;
}

} // namespace tessera::compiler::codegen::cli
