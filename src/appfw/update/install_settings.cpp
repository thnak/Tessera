// SPDX-License-Identifier: MIT

#include "json_fields.hpp"
#include "tessera/appfw/update/install_settings.hpp"
#include "tessera/appfw/update/policy.hpp"
#include "tessera/appfw/update/slot_files.hpp"
#include "tessera/harness/json_write.hpp"

#include <utility>

namespace tessera::appfw::update {
namespace {

using harness::JsonValue;

[[nodiscard]] std::unexpected<UpdateError> bad() {
    return std::unexpected(UpdateError{UpdateErrorCode::BadManifest, "settings.shape",
                                       "updater.json does not have the expected shape"});
}

[[nodiscard]] std::optional<InstallSettings> read_slot(hal::FileSystem& files,
                                                       const std::string& slot_dir) {
    const auto bytes = files.read(join_path(slot_dir, kSettingsFile), 64 * 1024);
    if (!bytes) {
        return std::nullopt;
    }
    auto parsed = parse_install_settings(*bytes);
    return parsed ? std::optional<InstallSettings>(std::move(*parsed)) : std::nullopt;
}

} // namespace

std::expected<InstallSettings, UpdateError> parse_install_settings(std::string_view json) {
    const auto document = harness::parse_json(json, 4);
    if (!document) {
        return bad();
    }
    JsonFields fields(*document);
    const std::uint64_t format = fields.number("updaterVersion");
    InstallSettings settings;
    settings.install.id = fields.text("id");
    settings.install.platform = fields.text("platform");
    settings.install.channel = fields.text("channel");
    settings.install.key_sequence = fields.number("keySequence");
    settings.source = fields.text("source");
    settings.auto_apply = fields.flag("autoApply", false);
    const JsonValue* keys = fields.raw("keys", true);
    const auto* array = keys == nullptr ? nullptr : keys->as_array();
    if (!fields.complete() || format != 1 || array == nullptr || array->empty() ||
        array->size() > kMaxTrustedKeys || !valid_token(settings.install.id) ||
        !valid_token(settings.install.platform) || !valid_token(settings.install.channel)) {
        return bad();
    }
    for (const JsonValue& item : *array) {
        const auto key = parse_public_key(item.as_string().value_or(""));
        if (!key) {
            return std::unexpected(key.error());
        }
        settings.install.keys.push_back(*key);
    }
    return settings;
}

std::string encode_install_settings(const InstallSettings& settings) {
    JsonValue::Array keys;
    for (const PublicKey& key : settings.install.keys) {
        keys.push_back(JsonValue::string(to_hex(key)));
    }
    const auto text = harness::to_json(JsonValue::object(
        {{"updaterVersion", JsonValue::integer(1)},
         {"id", JsonValue::string(settings.install.id)},
         {"platform", JsonValue::string(settings.install.platform)},
         {"channel", JsonValue::string(settings.install.channel)},
         {"keys", JsonValue::array(std::move(keys))},
         {"keySequence",
          JsonValue::integer(static_cast<std::int64_t>(settings.install.key_sequence))},
         {"source", JsonValue::string(settings.source)},
         {"autoApply", JsonValue::boolean(settings.auto_apply)}}));
    return text ? *text + "\n" : std::string();
}

std::optional<InstallSettings> find_install_settings(hal::FileSystem& files, UpdateHost& host,
                                                     const std::string& root) {
    const auto current = files.read(join_path(root, "current"), 16);
    const Slot slot = current && current->starts_with("b") ? Slot::B : Slot::A;
    auto settings = read_slot(files, slot_path(root, slot));
    if (!settings && files.exists(join_path(root, "state.json"))) {
        settings = read_slot(files, slot_path(root, other_slot(slot)));
    }
    if (settings) {
        settings->install.root = root;
        settings->install.enabled =
            !system_policy(files, settings->install.id).disabled && !host.managed_package(root);
    }
    return settings;
}

std::expected<void, UpdateError> report_healthy(hal::FileSystem& files, UpdateHost& host,
                                                const std::string& slot_dir) {
    // <root>/slots/<a|b>: the root is two names up.
    std::string_view root = slot_dir;
    for (int level = 0; level < 2; ++level) {
        const std::size_t slash = root.find_last_of("/\\");
        if (slash == std::string_view::npos) {
            return {}; // not inside an install
        }
        root = root.substr(0, slash);
    }
    const auto settings = find_install_settings(files, host, std::string(root));
    if (!settings) {
        return {};
    }
    const auto payload = files.read(join_path(slot_dir, "payload.json"), kMaxManifestBytes);
    const auto json = harness::parse_json(payload ? *payload : std::string(), 8);
    const auto* version = json ? json->find("version") : nullptr;
    if (version == nullptr || !version->as_string()) {
        return bad();
    }
    return confirm_healthy(settings->install, files, host, *version->as_string());
}

} // namespace tessera::appfw::update
