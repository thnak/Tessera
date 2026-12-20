// SPDX-License-Identifier: MIT

// Merging add-on stylesheets, assets and native paths (ADR-082 slice 4); see add_on_resources.hpp.

#include "add_on_resources.hpp"
#include "package_manifest.hpp"
#include "regenerate_assets.hpp"
#include "regenerate_stylesheets.hpp"
#include "tessera/ui/style/syntax/token.hpp"
#include "tessera/ui/style/syntax/tokenizer.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <system_error>
#include <utility>

namespace tessera::compiler::codegen::cli::internal {
namespace {

namespace fs = std::filesystem;
namespace style = tessera::ui::style;

// A directory contribution is bounded so one stray `assets/` of a package cannot embed a disk.
constexpr std::size_t kMaxAssetFiles = 4096;

std::string lower(std::string_view text) {
    std::string out(text);
    std::ranges::transform(out, out.begin(), [](char c) {
        return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    });
    return out;
}

std::string join(const std::string& root, std::string_view path) {
    return root.empty() ? std::string(path) : root + "/" + std::string(path);
}

std::string trim(std::string_view text) {
    const std::size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) {
        return {};
    }
    const std::size_t last = text.find_last_not_of(" \t\r\n");
    return std::string(text.substr(first, last - first + 1));
}

// The application's own embed manifest is a CMake `name = path` file (cmake/embed_assets.cmake):
// comments and blank lines are skipped, and only the name on the left of `=` is needed here. The
// name is stored twice: lowercased as the lookup key, verbatim for the diagnostic. A malformed
// line is ignored, because the same file is parsed loudly by the embed step at build time.
std::map<std::string, std::string> read_app_asset_names(std::string_view text) {
    std::map<std::string, std::string> names;
    std::size_t at = 0;
    while (at <= text.size()) {
        const std::size_t end = text.find('\n', at);
        const std::string_view line(text.data() + at,
                                    (end == std::string_view::npos ? text.size() : end) - at);
        at = end == std::string_view::npos ? text.size() + 1 : end + 1;
        const std::string trimmed = trim(line);
        if (trimmed.empty() || trimmed.front() == '#') {
            continue;
        }
        const std::size_t equals = trimmed.find('=');
        if (equals == std::string::npos) {
            continue;
        }
        const std::string name = trim(std::string_view(trimmed).substr(0, equals));
        if (!name.empty()) {
            names.emplace(lower(name), name);
        }
    }
    return names;
}

std::string fnv_hex(std::string_view bytes) {
    std::uint64_t hash = 14695981039346656037ULL;
    for (const char c : bytes) {
        hash = (hash ^ static_cast<unsigned char>(c)) * 1099511628211ULL;
    }
    constexpr char kDigits[] = "0123456789abcdef";
    std::string text(16, '0');
    for (std::size_t i = 16; i-- > 0; hash >>= 4U) {
        text[i] = kDigits[hash & 0xFU];
    }
    return text;
}

// The embedded asset set's name charset (cmake/embed_assets.cmake, asset_bundle.hpp; the normative
// statement is `assets.images` in docs/specs/project-config-v1.md). On failure `reason` names the
// offending character (#1727).
bool embeddable_name(std::string_view name, std::string& reason) {
    for (const char c : name) {
        const auto byte = static_cast<unsigned char>(c);
        const bool allowed = std::isalnum(byte) != 0 || c == '.' || c == '_' || c == '/' ||
                             c == '-' || c == '+' || c == '@' || c == '~' || c == '(' || c == ')' ||
                             c == '[' || c == ']';
        if (!allowed) {
            if (byte < 0x20 || byte == 0x7F) {
                constexpr char kHex[] = "0123456789abcdef";
                reason = "the control character U+00";
                reason += kHex[(byte >> 4) & 0xF];
                reason += kHex[byte & 0xF];
            } else {
                reason = "the character `" + std::string(1, c) + "`";
            }
            reason += " is not allowed in an asset name";
            return false;
        }
    }
    return true;
}

std::string provider_text(const std::string& package) {
    return "package `" + package + "`";
}

// ADR-047: the `tessera-ui` layer (and everything nested under it) belongs to the first-party
// library, so a library default can always be beaten by application CSS. An add-on that wrote into
// it would sit below the application's unlayered rules by accident and above library rules by
// declaration, so it is rejected. Returns the 1-based line of the first such `@layer` name, 0 if
// none.
std::size_t reserved_layer_line(std::string_view text) {
    style::Tokenizer tokenizer(text);
    bool in_layer = false;
    while (true) {
        const style::Token token = tokenizer.next();
        switch (token.type) {
        case style::TokenType::Eof:
            return 0;
        case style::TokenType::AtKeyword:
            in_layer = lower(token.value) == "layer";
            break;
        case style::TokenType::Ident: {
            const std::string name = lower(token.value);
            if (in_layer && (name == "tessera-ui" || name.starts_with("tessera-ui."))) {
                return 1 + static_cast<std::size_t>(std::count(
                               text.begin(),
                               text.begin() + static_cast<std::ptrdiff_t>(token.offset), '\n'));
            }
            break;
        }
        case style::TokenType::LeftBrace:
        case style::TokenType::Semicolon:
            in_layer = false;
            break;
        default:
            break;
        }
    }
}

bool merge_stylesheets(const ProjectIdentity& identity, std::span<const LoadedAddOn> add_ons,
                       Outcome& outcome, AddOnResources& out) {
    std::vector<StylesheetSource> sources;
    std::vector<const std::string*> packages;
    for (const LoadedAddOn& add_on : add_ons) {
        for (const std::string& relative : add_on.manifest.contributes.stylesheets) {
            const std::string path = join(add_on.root, relative);
            const std::optional<fs::path> file = resolve_inside_root(identity, fs::path(path));
            if (!file) {
                return fail_add_on(outcome, "TESSERA_SEC_PATH_ESCAPE",
                                   "the stylesheet `" + path +
                                       "` resolves outside the project root");
            }
            const std::optional<std::string> text = read_file(*file);
            if (!text) {
                return fail_add_on(outcome, "TESSERA_CSS_READ",
                                   "cannot read the stylesheet `" + path + "`");
            }
            if (const std::size_t line = reserved_layer_line(*text); line != 0) {
                report(outcome, true,
                       path + ":" + std::to_string(line) +
                           ":1: TESSERA_PACKAGE_RESERVED_LAYER: package `" + add_on.package +
                           "` writes into `@layer tessera-ui`, which belongs to the first-party "
                           "library; use a layer of its own");
                outcome.exit_code = 1;
                return false;
            }
            sources.push_back(StylesheetSource{path, *text, *text, *file});
            packages.push_back(&add_on.package);
        }
    }
    if (sources.empty()) {
        return true;
    }
    const std::optional<std::vector<StylesheetEmbed>> embeds =
        build_stylesheet_embeds(sources, identity, outcome);
    if (!embeds) {
        return false;
    }
    for (std::size_t i = 0; i < sources.size(); ++i) {
        out.stylesheets.push_back(AddOnStylesheet{
            *packages[i], sources[i].path, fnv_hex(sources[i].file_text), (*embeds)[i].bytes});
    }
    return true;
}

bool merge_assets(const ProjectIdentity& identity, const LoadedAddOn& add_on, Outcome& outcome,
                  AddOnResources& out, std::map<std::string, std::size_t>& by_name,
                  const std::map<std::string, std::string>& app_names,
                  std::string_view app_manifest) {
    const fs::path package_dir = identity.root / fs::path(add_on.root);
    const auto add = [&](const std::string& name) {
        // The application keeps control of its own embedded set: a name it already embeds is a
        // build error, not a shadowed lookup (docs/specs/add-on-manifest-v1.md). The check runs
        // before the add-on/add-on one so the message names the file the name came from.
        if (!app_names.empty()) {
            const auto app = app_names.find(lower(name));
            if (app != app_names.end()) {
                return fail_add_on(outcome, "TESSERA_PACKAGE_COLLISION",
                                   "asset `" + name + "` of " + provider_text(add_on.package) +
                                       " collides with the application asset `" + app->second +
                                       "` in `" + std::string(app_manifest) + "`");
            }
        }
        const auto [at, fresh] = by_name.emplace(lower(name), out.assets.size());
        if (!fresh) {
            const AddOnAsset& other = out.assets[at->second];
            if (other.package == add_on.package) {
                return true; // one package listing a file twice is one asset
            }
            return fail_add_on(outcome, "TESSERA_PACKAGE_COLLISION",
                               "asset `" + name + "` of " + provider_text(add_on.package) +
                                   " collides with asset `" + other.name + "` of " +
                                   provider_text(other.package));
        }
        std::string reason;
        if (!embeddable_name(name, reason)) {
            return fail_add_on(outcome, "TESSERA_PACKAGE_ASSET_NAME",
                               "asset `" + name + "` of " + provider_text(add_on.package) +
                                   " is not a normalized asset name: " + reason +
                                   " ([A-Za-z0-9._/+@~()\\[\\]/] and `/` separators only), which "
                                   "the embedded asset set cannot hold");
        }
        if (out.assets.size() >= kMaxAssetFiles) {
            return fail_add_on(outcome, "TESSERA_PACKAGE_ASSET_LIMIT",
                               "the add-ons contribute more than " +
                                   std::to_string(kMaxAssetFiles) + " asset files");
        }
        out.assets.push_back(AddOnAsset{add_on.package, name, join(add_on.root, name)});
        return true;
    };
    for (const std::string& entry : add_on.manifest.contributes.assets) {
        std::string trimmed = entry;
        while (trimmed.ends_with('/')) {
            trimmed.pop_back();
        }
        std::error_code error;
        if (!fs::is_directory(package_dir / fs::path(trimmed), error)) {
            if (!add(trimmed)) {
                return false;
            }
            continue;
        }
        // A directory contribution is walked without following a symbolic link, and a link that
        // leaves the project root is a refusal (#1475): an asset bundle must not embed
        // `/etc` through one.
        std::vector<std::string> names;
        fs::recursive_directory_iterator it(package_dir / fs::path(trimmed), error);
        for (; !error && it != fs::recursive_directory_iterator(); it.increment(error)) {
            if (it->is_symlink(error)) {
                it.disable_recursion_pending();
                if (!inside_project_root(identity, it->path())) {
                    return fail_add_on(outcome, "TESSERA_SEC_PATH_ESCAPE",
                                       "asset path `" + it->path().generic_string() + "` of " +
                                           provider_text(add_on.package) +
                                           " is a symbolic link that leaves the project root");
                }
                continue;
            }
            if (it->is_regular_file()) {
                names.push_back(fs::relative(it->path(), package_dir).generic_string());
            }
        }
        std::ranges::sort(names);
        for (const std::string& name : names) {
            if (!add(name)) {
                return false;
            }
        }
    }
    return true;
}

// `*` matches any run of characters inside one path segment.
bool wildcard_match(std::string_view pattern, std::string_view text) {
    std::size_t p = 0;
    std::size_t t = 0;
    std::size_t star = std::string_view::npos;
    std::size_t resume = 0;
    while (t < text.size()) {
        if (p < pattern.size() && pattern[p] == '*') {
            star = p++;
            resume = t;
        } else if (p < pattern.size() && pattern[p] == text[t]) {
            ++p;
            ++t;
        } else if (star != std::string_view::npos) {
            p = star + 1;
            t = ++resume;
        } else {
            return false;
        }
    }
    while (p < pattern.size() && pattern[p] == '*') {
        ++p;
    }
    return p == pattern.size();
}

bool source_matches(const fs::path& package_dir, const std::string& pattern) {
    const fs::path path = package_dir / fs::path(pattern);
    std::error_code error;
    if (pattern.find('*') == std::string::npos) {
        return fs::is_regular_file(path, error);
    }
    for (fs::directory_iterator it(path.parent_path(), error), end; !error && it != end;
         it.increment(error)) {
        if (it->is_regular_file() && wildcard_match(path.filename().generic_string(),
                                                    it->path().filename().generic_string())) {
            return true;
        }
    }
    return false;
}

// The native sources and include directories must exist: the generated app CMake compiles them
// (cmake/TesseraAddOns.cmake), and a path that matches nothing would otherwise vanish silently.
bool check_native(const ProjectIdentity& identity, const LoadedAddOn& add_on, Outcome& outcome) {
    const fs::path package_dir = identity.root / fs::path(add_on.root);
    for (const std::string& pattern : add_on.manifest.native.sources) {
        if (!source_matches(package_dir, pattern)) {
            return fail_add_on(outcome, "TESSERA_PACKAGE_CONTRIBUTION_MISSING",
                               "`" + manifest_path(add_on.root) + "`: `native.sources` entry `" +
                                   pattern + "` matches no file");
        }
    }
    for (const std::string& include : add_on.manifest.native.include) {
        std::error_code error;
        if (!fs::is_directory(package_dir / fs::path(include), error)) {
            return fail_add_on(outcome, "TESSERA_PACKAGE_CONTRIBUTION_MISSING",
                               "`" + manifest_path(add_on.root) + "`: `native.include` entry `" +
                                   include + "` is not a directory");
        }
    }
    return true;
}

} // namespace

bool fail_add_on(Outcome& outcome, std::string_view code, const std::string& text) {
    report(outcome, true, "tessera.json:1:1: " + std::string(code) + ": " + text);
    outcome.exit_code = 1;
    return false;
}

bool merge_add_on_resources(const ProjectIdentity& identity, std::span<const LoadedAddOn> add_ons,
                            Outcome& outcome, AddOnResources& out,
                            std::string_view app_asset_manifest) {
    if (!merge_stylesheets(identity, add_ons, outcome, out)) {
        return false;
    }
    std::map<std::string, std::string> app_names;
    if (!app_asset_manifest.empty()) {
        const std::optional<std::string> text =
            read_file(std::filesystem::path(app_asset_manifest));
        if (!text) {
            return fail_add_on(outcome, "TESSERA_ASSET_MANIFEST",
                               "cannot read the application asset manifest `" +
                                   std::string(app_asset_manifest) + "`");
        }
        app_names = read_app_asset_names(*text);
    }
    std::map<std::string, std::size_t> asset_names;
    for (const LoadedAddOn& add_on : add_ons) {
        if (!merge_assets(identity, add_on, outcome, out, asset_names, app_names,
                          app_asset_manifest) ||
            !merge_add_on_shaders(identity, add_on, outcome, out) ||
            !check_native(identity, add_on, outcome)) {
            return false;
        }
    }
    return true;
}

} // namespace tessera::compiler::codegen::cli::internal
