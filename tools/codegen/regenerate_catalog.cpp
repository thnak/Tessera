// SPDX-License-Identifier: MIT

#include "catalog_keys.hpp"
#include "regenerate_catalog.hpp"
#include "tessera/compiler/jsx/i18next_import.hpp"
#include "tessera/detail/write_if_changed.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <string_view>
#include <utility>

namespace tessera::compiler::codegen::cli::internal {
namespace {

namespace fs = std::filesystem;

// One BCP-47-ish tag is a non-empty sequence of `-_`-separated non-empty subtags of ASCII letters
// and digits. That is the reduced shape `normalize_locale_tag` accepts at runtime
// (include/tessera/appfw/i18n_locale.hpp); a tag with an empty subtag or a non-alphanumeric
// character folds to nothing there, so it is rejected here, and the generated table cannot fail
// `LocaleTable::create` at startup.
bool valid_locale_tag(std::string_view tag) {
    if (tag.empty() || tag.find_first_of("/\\") != std::string_view::npos ||
        tag.find("..") != std::string_view::npos) {
        return false;
    }
    std::size_t subtags = 0;
    std::size_t start = 0;
    while (true) {
        const std::size_t end = tag.find_first_of("-_", start);
        const std::string_view subtag =
            tag.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start);
        if (subtag.empty()) {
            return false;
        }
        for (const char value : subtag) {
            if (!std::isalnum(static_cast<unsigned char>(value))) {
                return false;
            }
        }
        ++subtags;
        if (end == std::string_view::npos) {
            break;
        }
        start = end + 1;
    }
    return subtags != 0;
}

// The case-and-separator fold used only for equality (`en-US` and `en_us` are one tag), applied to
// both the duplicate check and the default/fallback membership check. It is deliberately not the
// full runtime normalization: the tags are only compared here, never written.
std::string fold_locale_tag(std::string_view tag) {
    std::string key;
    key.reserve(tag.size());
    for (const char value : tag) {
        key.push_back(value == '-' ? '_' : value);
    }
    std::transform(key.begin(), key.end(), key.begin(),
                   [](unsigned char value) { return static_cast<char>(std::tolower(value)); });
    return key;
}

// A project-relative directory: not absolute, no drive letter, no `..` component.
bool project_relative(std::string& path) {
    std::replace(path.begin(), path.end(), '\\', '/');
    const bool absolute = path.front() == '/' || (path.size() > 1 && path[1] == ':');
    const bool escapes = path == ".." || path.starts_with("../") ||
                         path.find("/../") != std::string::npos || path.ends_with("/..");
    return !absolute && !escapes;
}

// The flat catalog at `path` as id -> pattern; an absent file is empty. False, with `why`, when the
// file is not a flat JSON object of strings.
bool read_flat_catalog(const fs::path& path, std::map<std::string, std::string>& out,
                       std::string& why) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return true;
    }
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const auto parsed = harness::parse_json(text);
    if (!parsed) {
        why = "not valid JSON (offset " + std::to_string(parsed.error().offset) + ")";
        return false;
    }
    const harness::JsonValue::Object* members = parsed->as_object();
    if (members == nullptr) {
        why = "a catalog is one JSON object of message id -> pattern";
        return false;
    }
    for (const auto& member : *members) {
        const std::optional<std::string_view> value = member.second.as_string();
        if (!value) {
            why = "message `" + member.first + "` is not a string pattern";
            return false;
        }
        out[member.first] = std::string(*value);
    }
    return true;
}

// Writes `merged` to `path` (directories created), or under `--check` reports a file that would
// change as drift (exit code 1) and writes nothing. `what` names the change for the message.
void write_catalog(const Options& options, const fs::path& path,
                   const std::map<std::string, std::string>& merged, std::string_view what,
                   Outcome& outcome) {
    const std::string text = jsx::flat_catalog_json(merged);
    // Closed before the write below: Windows cannot replace a file a stream still holds open.
    if (std::ifstream in(path, std::ios::binary); in) {
        const std::string current((std::istreambuf_iterator<char>(in)),
                                  std::istreambuf_iterator<char>());
        if (current == text) {
            return;
        }
    }
    if (options.check_only) {
        report(outcome, true,
               "tessera_codegen: " + path.generic_string() +
                   " is out of date: " + std::string(what));
        outcome.exit_code = 1;
        return;
    }
    std::error_code error;
    fs::create_directories(path.parent_path(), error);
    if (tessera::detail::write_if_changed(path, text) == tessera::detail::WriteResult::Failed) {
        report(outcome, true, "tessera_codegen: cannot write " + path.generic_string());
        outcome.exit_code = 2;
    } else if (options.verbose) {
        report(outcome, false, "tessera_codegen: wrote " + path.generic_string());
    }
}

fs::path under_base(const Options& options, const std::string& path) {
    return options.base_dir.empty() ? fs::path(path) : fs::path(options.base_dir) / fs::path(path);
}

} // namespace

void run_import_i18next(const Options& options, Outcome& outcome) {
    if (options.catalog_out_path.empty()) {
        report(outcome, true, "tessera_codegen: --import-i18next needs --catalog-out FILE");
        outcome.exit_code = 2;
        return;
    }
    std::ifstream in(under_base(options, options.import_i18next_path), std::ios::binary);
    if (!in) {
        report(outcome, true, "tessera_codegen: cannot read " + options.import_i18next_path);
        outcome.exit_code = 2;
        return;
    }
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::string error;
    const auto imported = jsx::import_i18next(text, options.import_ns, error);
    if (!imported) {
        report(outcome, true, "tessera_codegen: " + options.import_i18next_path + ": " + error);
        outcome.exit_code = 2;
        return;
    }
    for (const std::string& note : imported->notes) {
        report(outcome, false, options.import_i18next_path + ": note: " + note);
    }
    // The converted file is flat JSON by construction; read it back through the same reader.
    const auto parsed = harness::parse_json(imported->catalog_json);
    std::map<std::string, std::string> merged;
    const fs::path target = under_base(options, options.catalog_out_path);
    if (std::string why; !read_flat_catalog(target, merged, why)) {
        report(outcome, true,
               "tessera_codegen: catalog `" + options.catalog_out_path + "`: " + why);
        outcome.exit_code = 2;
        return;
    }
    if (parsed && parsed->as_object() != nullptr) {
        for (const auto& member : *parsed->as_object()) {
            if (const auto value = member.second.as_string()) {
                merged[member.first] = std::string(*value);
            }
        }
    }
    write_catalog(options, target, merged, "run --import-i18next", outcome);
}

void extract_defaulted_keys(const Options& options, const ProjectIdentity& identity,
                            const CatalogInput& catalog, Outcome& outcome) {
    if (!options.extract_catalog || catalog.defaulted.empty() || outcome.exit_code != 0) {
        return;
    }
    fs::path target;
    if (!options.catalog_path.empty()) {
        target = under_base(options, options.catalog_path);
    } else {
        target =
            identity.root / fs::path(identity.catalog_dir) / (identity.default_locale + ".json");
    }
    std::map<std::string, std::string> merged;
    if (std::string why; !read_flat_catalog(target, merged, why)) {
        report(outcome, true, "tessera_codegen: catalog `" + target.generic_string() + "`: " + why);
        outcome.exit_code = 2;
        return;
    }
    for (const auto& [id, text] : catalog.defaulted) {
        merged.emplace(id, jsx::i18next_to_icu(text));
    }
    write_catalog(options, target, merged, "run --extract-catalog", outcome);
}

void report_translation_gaps(const Options& options, const ProjectIdentity& identity,
                             const CatalogInput& catalog, Outcome& outcome) {
    if (!options.check_translations || !catalog.loaded) {
        return;
    }
    const auto say = [&](const std::string& text) {
        report(outcome, options.strict_catalog, text);
    };
    const std::string severity = options.strict_catalog ? ": error: " : ": warning: ";
    for (const std::string& tag : identity.locales) {
        if (fold_locale_tag(tag) == fold_locale_tag(identity.default_locale)) {
            continue;
        }
        const fs::path path = identity.root / fs::path(identity.catalog_dir) / (tag + ".json");
        const std::string shown =
            (fs::path(identity.catalog_dir) / (tag + ".json")).generic_string();
        std::error_code ignored;
        if (!fs::is_regular_file(path, ignored)) {
            say(shown + severity + "TESSERA_I18N_MISSING_TRANSLATION: no catalog for the locale `" +
                tag + "`");
            continue;
        }
        std::map<std::string, std::string> messages;
        if (std::string why; !read_flat_catalog(path, messages, why)) {
            report(outcome, true, "tessera_codegen: catalog `" + shown + "`: " + why);
            outcome.exit_code = 2;
            return;
        }
        for (const std::string& key : catalog.keys) {
            if (messages.count(key) == 0) {
                say(shown + severity + "TESSERA_I18N_MISSING_TRANSLATION: `" + key +
                    "` has no translation");
            }
        }
        for (const auto& entry : messages) {
            if (catalog.keys.count(entry.first) == 0) {
                say(shown + severity + "TESSERA_I18N_EXTRA_KEY: `" + entry.first +
                    "` is not in the default-locale catalog");
            }
        }
    }
}

bool read_i18n(const tessera::harness::JsonValue& config, ProjectIdentity& identity,
               std::string& why) {
    identity.catalog_dir = "locales";
    identity.default_locale = "en-US";
    const tessera::harness::JsonValue* i18n = config.find("i18n");
    if (i18n == nullptr || i18n->is_null()) {
        return true;
    }
    if (!i18n->is_object()) {
        why = "`i18n` must be an object";
        return false;
    }
    identity.has_i18n = true;
    if (const tessera::harness::JsonValue* dir = i18n->find("catalogDir");
        dir != nullptr && !dir->is_null()) {
        const std::optional<std::string_view> value = dir->as_string();
        std::string path = value ? std::string(*value) : std::string();
        if (path.empty() || !project_relative(path) || path == ".") {
            why = "`i18n.catalogDir` must be a non-empty project-relative directory";
            return false;
        }
        while (path.size() > 1 && path.back() == '/') {
            path.pop_back();
        }
        identity.catalog_dir = std::move(path);
    }
    if (const tessera::harness::JsonValue* locale = i18n->find("defaultLocale");
        locale != nullptr && !locale->is_null()) {
        const std::optional<std::string_view> value = locale->as_string();
        // The tag reaches generated C++ as a string literal and as the catalog file name, so it is
        // held to the same rule as `locales[]` entries (#1476).
        if (!value || !valid_locale_tag(*value)) {
            why = "`i18n.defaultLocale` must be a non-empty locale tag";
            return false;
        }
        identity.default_locale = std::string(*value);
    }
    // `i18n.locales`: the packaged tags, in document order. Absent means just the default locale
    // (project-config-v1.md `i18n`). Each tag must be non-empty and well formed, and no two may
    // fold to the same normalized tag (`en-US` and `en_us` are one locale).
    if (const tessera::harness::JsonValue* locales = i18n->find("locales");
        locales != nullptr && !locales->is_null()) {
        const tessera::harness::JsonValue::Array* entries = locales->as_array();
        if (entries == nullptr) {
            why = "`i18n.locales` must be an array of locale tags";
            return false;
        }
        for (const tessera::harness::JsonValue& entry : *entries) {
            const std::optional<std::string_view> value = entry.as_string();
            if (!value || !valid_locale_tag(*value)) {
                why = "`i18n.locales` entry `" + std::string(value ? *value : std::string_view()) +
                      "` must be a non-empty locale tag";
                return false;
            }
            identity.locales.emplace_back(*value);
        }
    }
    if (identity.locales.empty()) {
        identity.locales.push_back(identity.default_locale);
    }
    // Duplicates after the same reduced fold `normalize_locale_tag` applies at runtime, and the
    // default/fallback must be one of the listed tags exactly as `LocaleTable::create` requires;
    // checking here turns a table that would fail at startup into a setup error.
    std::vector<std::string> folded;
    folded.reserve(identity.locales.size());
    for (const std::string& tag : identity.locales) {
        std::string key = fold_locale_tag(tag);
        if (std::find(folded.begin(), folded.end(), key) != folded.end()) {
            why = "`i18n.locales` lists `" + tag + "` twice";
            return false;
        }
        folded.push_back(std::move(key));
    }
    if (const tessera::harness::JsonValue* fallback = i18n->find("fallbackLocale");
        fallback != nullptr && !fallback->is_null()) {
        const std::optional<std::string_view> value = fallback->as_string();
        if (!value || !valid_locale_tag(*value)) {
            why = "`i18n.fallbackLocale` must be a non-empty locale tag";
            return false;
        }
        identity.fallback_locale = std::string(*value);
    } else {
        identity.fallback_locale = identity.default_locale;
    }
    const std::string folded_default = fold_locale_tag(identity.default_locale);
    if (std::find(folded.begin(), folded.end(), folded_default) == folded.end()) {
        why =
            "`i18n.defaultLocale` (`" + identity.default_locale + "`) is not one of `i18n.locales`";
        return false;
    }
    if (!identity.fallback_locale.empty() &&
        std::find(folded.begin(), folded.end(), fold_locale_tag(identity.fallback_locale)) ==
            folded.end()) {
        why = "`i18n.fallbackLocale` (`" + identity.fallback_locale +
              "`) is not one of `i18n.locales`";
        return false;
    }
    return true;
}

bool load_catalog_input(const Options& options, const ProjectIdentity& identity, Outcome& outcome,
                        CatalogInput& catalog) {
    fs::path disk;
    if (!options.catalog_path.empty()) {
        catalog.file = options.catalog_path;
        disk = options.base_dir.empty()
                   ? fs::path(options.catalog_path)
                   : fs::path(options.base_dir) / fs::path(options.catalog_path);
    } else if (!identity.catalog_dir.empty()) {
        disk = identity.root / fs::path(identity.catalog_dir) / (identity.default_locale + ".json");
        std::error_code error;
        if (!fs::is_regular_file(disk, error)) {
            return true;
        }
        catalog.file = disk.generic_string();
    } else {
        return true;
    }
    auto keys = load_catalog_keys(disk);
    if (!keys) {
        report(outcome, true, "tessera_codegen: catalog `" + catalog.file + "`: " + keys.error());
        outcome.exit_code = 2;
        return false;
    }
    catalog.keys = std::move(*keys);
    catalog.loaded = true;
    return true;
}

void report_unused_catalog_keys(const Options& options, const CatalogInput& catalog,
                                Outcome& outcome) {
    if (!catalog.loaded) {
        return;
    }
    for (const std::string& key : catalog.keys) {
        if (catalog.used.count(key) != 0) {
            continue;
        }
        report(outcome, options.strict_catalog,
               catalog.file + (options.strict_catalog ? ": error: " : ": warning: ") +
                   "TESSERA_I18N_UNUSED_KEY: catalog key `" + key +
                   "` is not read by any t() call of the compiled sources");
    }
}

} // namespace tessera::compiler::codegen::cli::internal
