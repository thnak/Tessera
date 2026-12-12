// SPDX-License-Identifier: MIT

#include "wasm_project_stage.hpp"

#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::codegen::cli {

void ProjectStage::begin() {
    sources_.clear();
    stylesheets_.clear();
    packages_.clear();
    entry_.clear();
    services_manifest_.clear();
    catalog_.clear();
    catalog_locale_.clear();
    theme_asset_.clear();
    theme_id_.clear();
    catalog_path_.clear();
    preview_catalog_.clear();
    preview_locale_.clear();
}

void ProjectStage::set_catalog_path(std::string_view path) {
    catalog_path_ = std::string(path);
}

void ProjectStage::set_preview_catalog(std::string_view text, std::string_view locale) {
    preview_catalog_ = std::string(text);
    preview_locale_ = std::string(locale);
}

void ProjectStage::set_theme(std::string_view text, std::string_view theme_id) {
    theme_asset_ = std::string(text);
    theme_id_ = std::string(theme_id);
}

void ProjectStage::set_catalog(std::string_view text, std::string_view locale) {
    catalog_ = std::string(text);
    catalog_locale_ = std::string(locale);
}

void ProjectStage::set_services_manifest(std::string_view text) {
    services_manifest_ = std::string(text);
}

void ProjectStage::set_entry(std::string_view path) {
    entry_ = std::string(path);
}

void ProjectStage::add_source(std::string_view path, std::string_view text) {
    // A path staged twice is the later bytes: the page re-stages the file it edited, and two
    // entries for one path would make `lower_project` refuse the project as a duplicate.
    for (Entry& known : sources_) {
        if (known.path == path) {
            known.text = std::string(text);
            return;
        }
    }
    sources_.push_back(Entry{std::string(path), std::string(text)});
}

void ProjectStage::add_package(std::string_view name, std::string_view root) {
    for (auto& [known_name, known_root] : packages_) {
        if (known_name == name) {
            known_root = std::string(root);
            return;
        }
    }
    packages_.emplace_back(std::string(name), std::string(root));
}

void ProjectStage::add_stylesheet(std::string_view path, std::string_view text) {
    for (Entry& known : stylesheets_) {
        if (known.path == path) {
            known.text = std::string(text);
            return;
        }
    }
    stylesheets_.push_back(Entry{std::string(path), std::string(text)});
}

ProjectInput ProjectStage::input() const {
    source_views_.clear();
    stylesheet_views_.clear();
    package_views_.clear();
    for (const Entry& entry : sources_) {
        source_views_.push_back(ProjectFile{entry.path, entry.text});
    }
    for (const Entry& entry : stylesheets_) {
        stylesheet_views_.push_back(ProjectFile{entry.path, entry.text});
    }
    for (const auto& [name, root] : packages_) {
        package_views_.push_back(ProjectPackage{name, root});
    }
    ProjectInput input{source_views_, stylesheet_views_, entry_,         services_manifest_,
                       catalog_,      catalog_locale_,   theme_asset_,   theme_id_,
                       catalog_path_, preview_catalog_,  preview_locale_};
    input.packages = package_views_;
    return input;
}

ProjectStage& project_stage() {
    static ProjectStage stage;
    return stage;
}

} // namespace tessera::compiler::codegen::cli
