// SPDX-License-Identifier: MIT

#include "json_fields.hpp"
#include "tessera/appfw/update/manifest.hpp"
#include "tessera/appfw/update/semver.hpp"
#include "tessera/harness/json_write.hpp"

#include <algorithm>
#include <set>
#include <utility>

namespace tessera::appfw::update {
namespace {

using harness::JsonValue;

[[nodiscard]] std::unexpected<UpdateError> bad(std::string_view rule, std::string message) {
    return std::unexpected(
        UpdateError{UpdateErrorCode::BadManifest, std::string(rule), std::move(message)});
}

[[nodiscard]] char lower(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

[[nodiscard]] std::string lowered(std::string_view text) {
    std::string out(text);
    std::ranges::transform(out, out.begin(), lower);
    return out;
}

[[nodiscard]] bool device_name(std::string_view component) {
    std::string stem = lowered(component.substr(0, component.find('.')));
    while (!stem.empty() && stem.back() == ' ') {
        stem.pop_back();
    }
    if (stem == "con" || stem == "prn" || stem == "aux" || stem == "nul") {
        return true;
    }
    return stem.size() == 4 && (stem.starts_with("com") || stem.starts_with("lpt")) &&
           stem[3] >= '0' && stem[3] <= '9';
}

[[nodiscard]] bool valid_component(std::string_view component) {
    if (component.empty() || component == "." || component == ".." || component.back() == '.' ||
        component.back() == ' ' || device_name(component)) {
        return false;
    }
    return !lowered(component).starts_with(".tessera") && !lowered(component).ends_with(".part");
}

[[nodiscard]] bool hex_digest(std::string_view text) noexcept {
    return text.size() == 64 && std::ranges::all_of(text, [](char c) {
               return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
           });
}

// No two paths equal, and no file that is also a directory of another, ignoring case (the
// Windows file system would merge them).
[[nodiscard]] bool distinct_paths(const std::vector<ManifestFile>& files) {
    std::set<std::string> names;
    for (const ManifestFile& file : files) {
        if (!names.insert(lowered(file.path)).second) {
            return false;
        }
    }
    for (const std::string& name : names) {
        for (std::size_t slash = name.find('/'); slash != std::string::npos;
             slash = name.find('/', slash + 1)) {
            if (names.contains(name.substr(0, slash))) {
                return false;
            }
        }
    }
    return true;
}

[[nodiscard]] std::expected<std::vector<ManifestFile>, UpdateError>
read_files(const JsonValue* value) {
    const auto* array = value == nullptr ? nullptr : value->as_array();
    if (array == nullptr || array->empty() || array->size() > kMaxManifestFiles) {
        return bad("manifest.files", "files must be a bounded, non-empty array");
    }
    std::vector<ManifestFile> files;
    files.reserve(array->size());
    std::uint64_t total = 0;
    for (const JsonValue& item : *array) {
        JsonFields fields(item);
        ManifestFile file;
        file.path = fields.text("path");
        file.size = fields.number("size");
        file.sha256 = fields.text("sha256");
        file.executable = fields.flag("executable", false);
        if (!fields.complete() || !hex_digest(file.sha256)) {
            return bad("manifest.files", "a file entry does not have the strict shape");
        }
        if (!valid_release_path(file.path)) {
            return std::unexpected(UpdateError{UpdateErrorCode::BadPath, "manifest.path",
                                               "a file path is not allowed"});
        }
        if (file.size > kMaxPayloadBytes || (total += file.size) > kMaxPayloadBytes) {
            return std::unexpected(UpdateError{UpdateErrorCode::TooLarge, "manifest.size",
                                               "the payload is over the size limit"});
        }
        files.push_back(std::move(file));
    }
    if (!distinct_paths(files)) {
        return std::unexpected(
            UpdateError{UpdateErrorCode::BadPath, "manifest.path", "two file paths collide"});
    }
    return files;
}

[[nodiscard]] std::expected<std::string, UpdateError> write_document(const JsonValue& value) {
    auto text = harness::to_json(value);
    if (!text) {
        return bad("manifest.encode", "a string is not valid UTF-8");
    }
    text->push_back('\n');
    return std::move(*text);
}

} // namespace

bool valid_release_path(std::string_view path) noexcept {
    if (path.empty() || path.size() > kMaxPathBytes) {
        return false;
    }
    constexpr std::string_view kForbidden = "<>:\"\\|?*";
    for (const char c : path) {
        if (c < 0x20 || c > 0x7e || kForbidden.find(c) != std::string_view::npos) {
            return false;
        }
    }
    std::size_t depth = 0;
    for (;;) {
        const std::size_t slash = path.find('/');
        if (++depth > kMaxPathDepth || !valid_component(path.substr(0, slash))) {
            return false;
        }
        if (slash == std::string_view::npos) {
            return true;
        }
        path.remove_prefix(slash + 1);
    }
}

bool valid_token(std::string_view text) noexcept {
    if (text.empty() || text.size() > 64 || text.front() < 'a' || text.front() > 'z' ||
        text.back() == '.') {
        return false;
    }
    return std::ranges::all_of(text, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
    });
}

std::expected<Manifest, UpdateError> parse_manifest(std::string_view bytes) {
    if (bytes.size() > kMaxManifestBytes) {
        return std::unexpected(
            UpdateError{UpdateErrorCode::TooLarge, "manifest.size", "the manifest is too large"});
    }
    const auto json = harness::parse_json(bytes, 8);
    if (!json) {
        return bad("manifest.json", "the manifest is not strict JSON");
    }
    JsonFields fields(*json);
    const std::uint64_t format = fields.number("manifestVersion");
    Manifest manifest;
    manifest.id = fields.text("id");
    manifest.channel = fields.text("channel");
    manifest.version = fields.text("version");
    manifest.platform = fields.text("platform");
    manifest.executable = fields.text("executable");
    manifest.min_os = fields.optional_text("minOs");
    manifest.notes_url = fields.optional_text("notesUrl");
    manifest.security = fields.flag("security", false);
    manifest.downgrade_from = fields.optional_text("downgradeFrom");
    const JsonValue* files = fields.raw("files", true);
    if (!fields.complete() || format != 1) {
        return bad("manifest.field", "a field is missing, unknown, mistyped or of another version");
    }
    if (!valid_token(manifest.id) || !valid_token(manifest.channel) ||
        !valid_token(manifest.platform) || !SemVer::parse(manifest.version)) {
        return bad("manifest.field", "id, channel, platform or version is malformed");
    }
    auto entries = read_files(files);
    if (!entries) {
        return std::unexpected(std::move(entries.error()));
    }
    manifest.files = std::move(*entries);
    // payload.json is how an installed slot says what it is and what to start.
    for (const std::string_view needed :
         {std::string_view(manifest.executable), std::string_view("payload.json")}) {
        if (std::ranges::find(manifest.files, needed, &ManifestFile::path) ==
            manifest.files.end()) {
            return bad("manifest.executable", "the executable or payload.json is not a file");
        }
    }
    return manifest;
}

std::expected<KeyRotation, UpdateError> parse_rotation(std::string_view bytes) {
    const auto json = harness::parse_json(bytes, 4);
    if (!json || bytes.size() > 64 * 1024) {
        return bad("rotation.json", "the rotation is not bounded strict JSON");
    }
    JsonFields fields(*json);
    const std::uint64_t format = fields.number("rotationVersion");
    KeyRotation rotation;
    rotation.id = fields.text("id");
    rotation.sequence = fields.number("sequence");
    const JsonValue* keys = fields.raw("keys", true);
    const auto* array = keys == nullptr ? nullptr : keys->as_array();
    if (!fields.complete() || format != 1 || array == nullptr || array->empty() ||
        array->size() > kMaxTrustedKeys) {
        return bad("rotation.field", "the rotation does not have the strict shape");
    }
    for (const JsonValue& key : *array) {
        const auto text = key.as_string();
        if (!text || !hex_digest(*text)) {
            return bad("rotation.field", "a key is not 64 lowercase hex characters");
        }
        rotation.keys.emplace_back(*text);
    }
    return rotation;
}

std::expected<std::string, UpdateError> encode_manifest(const Manifest& manifest) {
    JsonValue::Array files;
    for (const ManifestFile& file : manifest.files) {
        JsonValue::Object entry{{"path", JsonValue::string(file.path)},
                                {"size", JsonValue::integer(static_cast<std::int64_t>(file.size))},
                                {"sha256", JsonValue::string(file.sha256)}};
        if (file.executable) {
            entry.emplace_back("executable", JsonValue::boolean(true));
        }
        files.push_back(JsonValue::object(std::move(entry)));
    }
    JsonValue::Object root{{"manifestVersion", JsonValue::integer(1)},
                           {"id", JsonValue::string(manifest.id)},
                           {"channel", JsonValue::string(manifest.channel)},
                           {"version", JsonValue::string(manifest.version)},
                           {"platform", JsonValue::string(manifest.platform)},
                           {"executable", JsonValue::string(manifest.executable)}};
    const auto optional = [&root](const char* key, const std::string& value) {
        if (!value.empty()) {
            root.emplace_back(key, JsonValue::string(value));
        }
    };
    optional("minOs", manifest.min_os);
    optional("notesUrl", manifest.notes_url);
    optional("downgradeFrom", manifest.downgrade_from);
    if (manifest.security) {
        root.emplace_back("security", JsonValue::boolean(true));
    }
    root.emplace_back("files", JsonValue::array(std::move(files)));
    return write_document(JsonValue::object(std::move(root)));
}

std::expected<std::string, UpdateError> encode_rotation(const KeyRotation& rotation) {
    JsonValue::Array keys;
    for (const std::string& key : rotation.keys) {
        keys.push_back(JsonValue::string(key));
    }
    return write_document(JsonValue::object(
        {{"rotationVersion", JsonValue::integer(1)},
         {"id", JsonValue::string(rotation.id)},
         {"sequence", JsonValue::integer(static_cast<std::int64_t>(rotation.sequence))},
         {"keys", JsonValue::array(std::move(keys))}}));
}

} // namespace tessera::appfw::update
