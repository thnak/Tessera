// SPDX-License-Identifier: MIT

#include "project_load_packages.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/schema/project_files.hpp"

#include <fstream>
#include <iterator>
#include <set>
#include <string_view>

namespace tessera::compiler::codegen::cli::internal {
namespace {

namespace fs = std::filesystem;
namespace jsx = tessera::compiler::jsx;
namespace lowering = tessera::compiler::lowering;
namespace schema = tessera::schema;

// The most package files one project may import: the bundled library alone has a few hundred.
constexpr std::size_t kMaxPackageFiles = 1000;

// The package whose root holds `key`, or null: `key` is then one of the project's own files.
const PackageRootSpec* owner_of(const std::vector<PackageRootSpec>& packages,
                                std::string_view key) {
    for (const PackageRootSpec& package : packages) {
        if (key.size() > package.root.size() && key.starts_with(package.root) &&
            key[package.root.size()] == '/') {
            return &package;
        }
    }
    return nullptr;
}

// The project-relative key `specifier` names from `from`, without a source extension; empty for a
// built-in module or a package the config does not name.
std::string import_key(const std::vector<PackageRootSpec>& packages, std::string_view from,
                       std::string_view specifier) {
    if (specifier.starts_with("./") || specifier.starts_with("../")) {
        const std::size_t slash = from.rfind('/');
        return lowering::join_project_path(slash == std::string_view::npos ? std::string_view()
                                                                           : from.substr(0, slash),
                                           specifier);
    }
    for (const PackageRootSpec& package : packages) {
        if (specifier == package.name) {
            return lowering::join_project_path(package.root, "index");
        }
        if (specifier.size() > package.name.size() && specifier.starts_with(package.name) &&
            specifier[package.name.size()] == '/') {
            return lowering::join_project_path(package.root,
                                               specifier.substr(package.name.size() + 1));
        }
    }
    return {};
}

struct Closure {
    const fs::path& root;
    const std::vector<PackageRootSpec>& packages;
    const fs::path& packages_dir;
    std::vector<std::pair<std::string, std::string>>& texts;
    std::set<std::string> loaded;
    std::size_t package_files = 0;
    std::uint64_t bytes = 0;

    // The folder `package` is read from, or empty when there is none.
    [[nodiscard]] fs::path directory_of(const PackageRootSpec& package) const {
        std::error_code error;
        const fs::path staged = root / fs::path(package.root);
        if (fs::is_directory(staged, error)) {
            return staged;
        }
        if (!packages_dir.empty() && fs::is_directory(packages_dir / package.name, error)) {
            return packages_dir / package.name;
        }
        return {};
    }

    // Reads `key` when it names a file of a package and was not read yet.
    std::optional<ProjectLoadError> add(const std::string& key) {
        const PackageRootSpec* package = owner_of(packages, key);
        if (package == nullptr || loaded.contains(key)) {
            return std::nullopt;
        }
        const fs::path directory = directory_of(*package);
        if (directory.empty()) {
            return std::nullopt;
        }
        const std::string inside = key.substr(package->root.size() + 1);
        if (auto bad = schema::check_project_path(inside)) {
            return ProjectLoadError{bad->code, bad->message};
        }
        std::error_code error;
        const fs::path canonical = fs::weakly_canonical(directory, error);
        const fs::path target = fs::weakly_canonical(directory / fs::path(inside), error);
        if (error || !fs::is_regular_file(target, error)) {
            return std::nullopt;
        }
        const fs::path relative = target.lexically_relative(canonical);
        if (relative.empty() || *relative.begin() == "..") {
            return ProjectLoadError{std::string(schema::kPathEscapeCode),
                                    "`" + key + "` resolves outside its package root"};
        }
        const std::uintmax_t size = fs::file_size(target, error);
        if (error || size > schema::kMaxProjectFileBytes) {
            return ProjectLoadError{std::string(schema::kFileLimitCode),
                                    "`" + key + "` is larger than the per-file limit"};
        }
        bytes += size;
        if (++package_files > kMaxPackageFiles || bytes > schema::kMaxProjectBytes) {
            return ProjectLoadError{std::string(schema::kFileLimitCode),
                                    "the imported package files exceed the limit at `" + key + "`"};
        }
        std::ifstream in(target, std::ios::binary);
        if (!in) {
            return std::nullopt;
        }
        std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        loaded.insert(key);
        texts.emplace_back(key, std::move(text));
        return std::nullopt;
    }

    // Follows the imports of the source at `texts[index]`.
    std::optional<ProjectLoadError> follow(std::size_t index) {
        const std::string path = texts[index].first;
        const std::string_view name = path;
        if (!name.ends_with(".tsx") && !name.ends_with(".jsx") && !name.ends_with(".ts")) {
            return std::nullopt;
        }
        // Parsed in place: `add` grows `texts`, so the specifiers are copied out first.
        std::vector<std::pair<std::string, bool>> imports; // specifier, is a stylesheet
        {
            const jsx::ModuleParseResult parsed = jsx::parse_module(texts[index].second);
            if (parsed.root == nullptr) {
                return std::nullopt; // the preview walk reports the parse error
            }
            for (const jsx::ModuleItem& item : parsed.root->items) {
                if ((item.kind != jsx::ItemKind::Import && item.kind != jsx::ItemKind::ReExport) ||
                    item.source.empty()) {
                    continue;
                }
                const bool sheet = item.kind == jsx::ItemKind::Import &&
                                   (item.side_effect || !item.css_module_binding.empty());
                imports.emplace_back(item.source, sheet);
                // The forms shim imports the library Form and Field after this walk (ADR-107).
                if (item.source == "react-hook-form") {
                    imports.emplace_back("tessera-ui/Field", false);
                    imports.emplace_back("tessera-ui/Form", false);
                }
            }
        }
        for (const auto& [specifier, sheet] : imports) {
            const std::string key = import_key(packages, path, specifier);
            if (key.empty()) {
                continue;
            }
            if (sheet) {
                if (auto bad = add(key)) {
                    return bad;
                }
                continue;
            }
            for (const std::string_view extension : {".tsx", ".jsx", ".ts"}) {
                const std::size_t before = texts.size();
                const std::string file = key + std::string(extension);
                if (auto bad = add(file)) {
                    return bad;
                }
                if (texts.size() != before || loaded.contains(file)) {
                    break;
                }
            }
        }
        return std::nullopt;
    }
};

} // namespace

std::optional<ProjectLoadError>
load_package_closure(const fs::path& root, const std::vector<PackageRootSpec>& packages,
                     const fs::path& packages_dir,
                     std::vector<std::pair<std::string, std::string>>& texts) {
    if (packages.empty()) {
        return std::nullopt;
    }
    Closure closure{root, packages, packages_dir, texts, {}, 0, 0};
    for (const auto& [path, text] : texts) {
        closure.loaded.insert(path);
        closure.bytes += text.size();
    }
    // `texts` grows while it is walked, so the loop is by index.
    for (std::size_t index = 0; index < texts.size(); ++index) {
        if (auto bad = closure.follow(index)) {
            return bad;
        }
    }
    return std::nullopt;
}

} // namespace tessera::compiler::codegen::cli::internal
