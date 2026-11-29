// SPDX-License-Identifier: MIT

// Add-on fields of the package manifest (ADR-082); see add_on_manifest.hpp.

#include "add_on_manifest.hpp"
#include "tessera/harness/json_parse.hpp"

#include <algorithm>
#include <utility>

namespace tessera::compiler::codegen::cli::internal {
namespace {

namespace json = tessera::harness;

// One parse in flight: the manifest path for messages and the first error, if any.
class Reader {
public:
    explicit Reader(std::string_view path)
        : path_(path) {}

    bool failed() const {
        return error_.has_value();
    }
    const ManifestError& error() const {
        return *error_;
    }

    // Records the first problem only, so the earliest field in document order is the one reported.
    void fail(std::string code, const std::string& text) {
        if (!error_) {
            error_ = ManifestError{std::move(code), "`" + path_ + "`: " + text};
        }
    }

    // A package path, or std::nullopt after a recorded failure.
    std::optional<std::string> path(const json::JsonValue& node, std::string_view field,
                                    bool allow_glob = false) {
        const std::optional<std::string_view> text = node.as_string();
        if (!text) {
            fail("TESSERA_PACKAGE_CONTRIBUTION_TYPE",
                 "`" + std::string(field) + "` entry is not a string");
            return std::nullopt;
        }
        std::expected<std::string, std::string> normal = normalize_package_path(*text, allow_glob);
        if (!normal) {
            fail("TESSERA_PACKAGE_PATH", "`" + std::string(field) + "` entry `" +
                                             std::string(*text) + "` " + normal.error());
            return std::nullopt;
        }
        return std::move(*normal);
    }

    // An array of distinct package paths.
    std::vector<std::string> path_list(const json::JsonValue& node, std::string_view field,
                                       std::string_view code, bool allow_glob = false) {
        std::vector<std::string> out;
        const json::JsonValue::Array* items = node.as_array();
        if (items == nullptr) {
            fail(std::string(code), "`" + std::string(field) + "` must be an array of paths");
            return out;
        }
        for (const json::JsonValue& item : *items) {
            std::optional<std::string> normal = path(item, field, allow_glob);
            if (!normal) {
                return {};
            }
            if (std::ranges::find(out, *normal) != out.end()) {
                fail("TESSERA_PACKAGE_DUPLICATE",
                     "`" + std::string(field) + "` lists `" + *normal + "` twice");
                return {};
            }
            out.push_back(std::move(*normal));
        }
        return out;
    }

private:
    std::string path_;
    std::optional<ManifestError> error_;
};

// The members of the object `node`, or null after a recorded failure.
const json::JsonValue::Object* members(Reader& reader, const json::JsonValue& node,
                                       std::string_view field, std::string_view code) {
    const json::JsonValue::Object* object = node.as_object();
    if (object == nullptr) {
        reader.fail(std::string(code), "`" + std::string(field) + "` must be an object");
    }
    return object;
}

void read_requires(Reader& reader, const json::JsonValue& node, AddOnManifest& out) {
    const json::JsonValue::Object* object =
        members(reader, node, "requires", "TESSERA_PACKAGE_REQUIRES");
    if (object == nullptr) {
        return;
    }
    for (const auto& [key, value] : *object) {
        std::optional<VersionRequirement>* target = key == "tessera" ? &out.requires_tessera
                                                    : key == "extensionApi"
                                                        ? &out.requires_extension_api
                                                        : nullptr;
        if (target == nullptr) {
            reader.fail("TESSERA_PACKAGE_REQUIRES", "`requires." + key +
                                                        "` is unknown; the keys are `tessera` and "
                                                        "`extensionApi`");
            return;
        }
        const std::optional<std::string_view> text = value.as_string();
        const std::optional<VersionRequirement> range =
            text ? parse_requirement(*text) : std::nullopt;
        if (!range) {
            reader.fail("TESSERA_PACKAGE_REQUIRES",
                        "`requires." + key + "` must be a string `X.Y.Z` or `^X.Y.Z`");
            return;
        }
        *target = *range;
    }
}

void read_contributes(Reader& reader, const json::JsonValue& node, AddOnContributions& out) {
    constexpr std::string_view kType = "TESSERA_PACKAGE_CONTRIBUTION_TYPE";
    const json::JsonValue::Object* object = members(reader, node, "contributes", kType);
    if (object == nullptr) {
        return;
    }
    for (const auto& [key, value] : *object) {
        const std::string field = "contributes." + key;
        std::string* single = key == "elements"   ? &out.elements
                              : key == "services" ? &out.services
                              : key == "shaders"  ? &out.shaders
                                                  : nullptr;
        std::vector<std::string>* list = key == "components"    ? &out.components
                                         : key == "stylesheets" ? &out.stylesheets
                                         : key == "assets"      ? &out.assets
                                                                : nullptr;
        if (single != nullptr) {
            if (!value.is_string()) {
                reader.fail(std::string(kType), "`" + field + "` must be a path string");
                return;
            }
            std::optional<std::string> normal = reader.path(value, field);
            if (!normal) {
                return;
            }
            *single = std::move(*normal);
        } else if (list != nullptr) {
            *list = reader.path_list(value, field, kType);
        } else {
            reader.fail("TESSERA_PACKAGE_CONTRIBUTION_KIND",
                        "`contributes." + key +
                            "` is not a contribution kind; the kinds are "
                            "`components`, `stylesheets`, `elements`, `services`, `shaders` and "
                            "`assets`");
        }
        if (reader.failed()) {
            return;
        }
    }
}

void read_native(Reader& reader, const json::JsonValue& node, AddOnNative& out) {
    const json::JsonValue::Object* object =
        members(reader, node, "native", "TESSERA_PACKAGE_NATIVE");
    if (object == nullptr) {
        return;
    }
    for (const auto& [key, value] : *object) {
        if (key == "sources") {
            out.sources = reader.path_list(value, "native.sources", "TESSERA_PACKAGE_NATIVE", true);
        } else if (key == "include") {
            out.include = reader.path_list(value, "native.include", "TESSERA_PACKAGE_NATIVE");
        } else {
            reader.fail("TESSERA_PACKAGE_NATIVE",
                        "`native." + key + "` is unknown; the keys are `sources` and `include`");
        }
        if (reader.failed()) {
            return;
        }
    }
}

bool is_capability_name(std::string_view text) {
    return !text.empty() && text.front() >= 'a' && text.front() <= 'z' &&
           std::ranges::all_of(text, [](char c) {
               return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
           });
}

void read_capabilities(Reader& reader, const json::JsonValue& node, std::vector<std::string>& out) {
    const json::JsonValue::Array* items = node.as_array();
    if (items == nullptr) {
        reader.fail("TESSERA_PACKAGE_CAPABILITY", "`capabilities` must be an array of names");
        return;
    }
    for (const json::JsonValue& item : *items) {
        const std::optional<std::string_view> text = item.as_string();
        if (!text || !is_capability_name(*text)) {
            reader.fail("TESSERA_PACKAGE_CAPABILITY",
                        "`capabilities` entries are lowercase names such as `storage`");
            return;
        }
        if (std::ranges::find(out, *text) != out.end()) {
            reader.fail("TESSERA_PACKAGE_DUPLICATE",
                        "`capabilities` lists `" + std::string(*text) + "` twice");
            return;
        }
        out.emplace_back(*text);
    }
}

} // namespace

std::expected<std::string, std::string> normalize_package_path(std::string_view path,
                                                               bool allow_glob) {
    if (path.empty()) {
        return std::unexpected("is empty");
    }
    if (path.front() == '/' || path.find(':') != std::string_view::npos) {
        return std::unexpected("is not relative to the package root");
    }
    if (path.find('\\') != std::string_view::npos) {
        return std::unexpected("uses a backslash; paths are POSIX with `/`");
    }
    if (std::ranges::any_of(path, [](char c) { return static_cast<unsigned char>(c) < 0x20; })) {
        return std::unexpected("contains a control character");
    }
    const bool directory = path.back() == '/';
    if (directory) {
        path.remove_suffix(1);
    }
    std::string out;
    for (;;) {
        const std::size_t cut = path.find('/');
        const std::string_view segment = path.substr(0, cut);
        const bool last = cut == std::string_view::npos;
        if (segment.empty()) {
            return std::unexpected(last && out.empty() ? "names no file" : "has an empty segment");
        }
        if (segment == "..") {
            return std::unexpected("escapes the package root with `..`");
        }
        if (segment.find('*') != std::string_view::npos && !(allow_glob && last)) {
            return std::unexpected("uses `*` where no glob is allowed");
        }
        if (segment != ".") {
            out += out.empty() ? "" : "/";
            out += segment;
        }
        if (last) {
            break;
        }
        path.remove_prefix(cut + 1);
    }
    if (out.empty()) {
        return std::unexpected("names no file");
    }
    if (directory) {
        out += '/';
    }
    return out;
}

std::expected<AddOnManifest, ManifestError> parse_add_on_manifest(std::string_view text,
                                                                  std::string_view path) {
    Reader reader(path);
    const auto parsed = json::parse_json(text);
    if (!parsed) {
        reader.fail("TESSERA_PACKAGE_MANIFEST",
                    "is not valid JSON (offset " + std::to_string(parsed.error().offset) + ")");
        return std::unexpected(reader.error());
    }
    if (!parsed->is_object()) {
        reader.fail("TESSERA_PACKAGE_MANIFEST", "must be a JSON object");
        return std::unexpected(reader.error());
    }
    AddOnManifest out;
    const json::JsonValue* name = parsed->find("name");
    const json::JsonValue* version = parsed->find("version");
    const std::optional<std::string_view> name_text =
        name != nullptr ? name->as_string() : std::nullopt;
    const std::optional<std::string_view> version_text =
        version != nullptr ? version->as_string() : std::nullopt;
    if (!name_text || name_text->empty() || !version_text) {
        reader.fail("TESSERA_PACKAGE_MANIFEST", "needs a string `name` and a string `version`");
        return std::unexpected(reader.error());
    }
    const std::optional<SemVer> semver = parse_semver(*version_text);
    if (!semver) {
        reader.fail("TESSERA_PACKAGE_MANIFEST",
                    "version `" + std::string(*version_text) + "` is not `X.Y.Z`");
        return std::unexpected(reader.error());
    }
    out.name = std::string(*name_text);
    out.version = *semver;

    // Document order, so the first problem of the file is the one reported.
    for (const auto& [key, value] : *parsed->as_object()) {
        if (key == "requires") {
            read_requires(reader, value, out);
        } else if (key == "contributes") {
            read_contributes(reader, value, out.contributes);
        } else if (key == "native") {
            read_native(reader, value, out.native);
        } else if (key == "capabilities") {
            read_capabilities(reader, value, out.capabilities);
        } else {
            continue;
        }
        out.is_add_on = true;
        if (reader.failed()) {
            return std::unexpected(reader.error());
        }
    }
    return out;
}

} // namespace tessera::compiler::codegen::cli::internal
