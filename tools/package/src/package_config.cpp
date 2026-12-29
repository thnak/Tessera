// SPDX-License-Identifier: MIT

#include "package_config.hpp"

#include <algorithm>
#include <array>
#include <optional>

namespace tessera::packaging {
namespace {

using harness::JsonValue;

bool is_alnum(char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

bool made_of(std::string_view text, std::string_view extra) noexcept {
    return !text.empty() && std::all_of(text.begin(), text.end(), [extra](char c) {
        return is_alnum(c) || extra.find(c) != std::string_view::npos;
    });
}

std::string fail(std::string_view field, std::string_view message) {
    return "tessera.json: package." + std::string(field) + ": " + std::string(message);
}

Result<std::string> text_of(const JsonValue* value, std::string_view field) {
    if (value == nullptr || !value->as_string()) {
        return std::unexpected(fail(field, "must be a string"));
    }
    return std::string(*value->as_string());
}

Result<const JsonValue::Array*> array_of(const JsonValue& table, std::string_view key) {
    static const JsonValue::Array kEmpty;
    const JsonValue* value = table.find(key);
    if (value == nullptr) {
        return &kEmpty;
    }
    if (value->as_array() == nullptr) {
        return std::unexpected(fail(key, "must be an array"));
    }
    return value->as_array();
}

Result<bool> flag_of(const JsonValue& table, std::string_view key) {
    const JsonValue* value = table.find(key);
    if (value == nullptr) {
        return false;
    }
    if (!value->as_bool()) {
        return std::unexpected(fail(key, "must be true or false"));
    }
    return *value->as_bool();
}

Result<void> read_data(const JsonValue& table, PackageConfig& config) {
    const auto entries = array_of(table, "data");
    if (!entries) {
        return std::unexpected(entries.error());
    }
    for (const JsonValue& item : **entries) {
        const auto kind = text_of(item.find("kind"), "data[].kind");
        const auto path = text_of(item.find("path"), "data[].path");
        if (!kind || !path) {
            return std::unexpected(kind ? path.error() : kind.error());
        }
        DataEntry entry;
        if (*kind == "settings") {
            entry.kind = DataKind::Settings;
        } else if (*kind == "documents") {
            entry.kind = DataKind::Documents;
        } else if (*kind != "cache") {
            return std::unexpected(fail("data[].kind", "must be cache, settings or documents"));
        }
        if (!is_safe_relative_path(*path)) {
            return std::unexpected(fail("data[].path", "must be a relative path of letters, "
                                                       "digits, space, '.', '_' and '-'"));
        }
        entry.path = *path;
        config.data.push_back(std::move(entry));
    }
    return {};
}

Result<void> read_handlers(const JsonValue& table, PackageConfig& config) {
    const auto protocols = array_of(table, "protocols");
    const auto associations = array_of(table, "fileAssociations");
    if (!protocols || !associations) {
        return std::unexpected(protocols ? associations.error() : protocols.error());
    }
    for (const JsonValue& item : **protocols) {
        const auto scheme = text_of(&item, "protocols[]");
        if (!scheme) {
            return std::unexpected(scheme.error());
        }
        if (!made_of(*scheme, "+.-") || !is_alnum(scheme->front())) {
            return std::unexpected(fail("protocols[]", "is not a URI scheme"));
        }
        config.protocols.push_back(*scheme);
    }
    for (const JsonValue& item : **associations) {
        const auto extension = text_of(item.find("extension"), "fileAssociations[].extension");
        const auto mime = text_of(item.find("mimeType"), "fileAssociations[].mimeType");
        const auto name = text_of(item.find("name"), "fileAssociations[].name");
        if (!extension || !mime || !name) {
            return std::unexpected(!extension ? extension.error()
                                              : (!mime ? mime.error() : name.error()));
        }
        if (!made_of(*extension, "_-") || !made_of(*mime, "/+.-") ||
            mime->find('/') == std::string::npos || !made_of(*name, " ._-")) {
            return std::unexpected(fail("fileAssociations[]",
                                        "extension, mimeType or name has a character that is "
                                        "not allowed"));
        }
        config.associations.push_back(FileAssociation{*extension, *mime, *name});
    }
    return {};
}

Result<UpdatesConfig> read_updates(const JsonValue& table) {
    const auto wrong = [](std::string_view field, std::string_view message) {
        return std::unexpected("tessera.json: updates." + std::string(field) + ": " +
                               std::string(message));
    };
    if (table.as_object() == nullptr) {
        return std::unexpected("tessera.json: updates must be an object");
    }
    UpdatesConfig updates;
    for (const auto& [key, value] : *table.as_object()) {
        const std::string text(value.as_string().value_or(""));
        if (key == "enabled" && value.as_bool()) {
            updates.enabled = *value.as_bool();
        } else if (key == "channel" && made_of(text, "-")) {
            updates.channel = text;
        } else if ((key == "source" || key == "manifestUrl") && !text.empty() &&
                   updates.source.empty()) {
            updates.source = text;
        } else if (key == "publicKey" && text.size() == 72 && text.starts_with("ed25519:") &&
                   text.find_first_not_of("0123456789abcdef", 8) == std::string::npos) {
            updates.public_key = text.substr(8);
        } else if (key == "keySequence" && value.as_integer() && *value.as_integer() >= 0) {
            updates.key_sequence = static_cast<std::uint64_t>(*value.as_integer());
        } else if (key == "applyWithoutAsking" && value.as_bool()) {
            updates.auto_apply = *value.as_bool();
        } else if (key != "checkOnStart" && key != "autoDownload" &&
                   (key != "autoApply" ||
                    (text != "onRestart" && text != "prompt" && text != "manual"))) {
            return wrong(key, "is not a known field or has a malformed value");
        }
    }
    if (updates.enabled && (updates.source.empty() || updates.public_key.empty())) {
        return wrong("enabled", "needs a source and a publicKey (ed25519:<64 hex>)");
    }
    return updates;
}

} // namespace

std::string_view to_string(DataKind kind) noexcept {
    switch (kind) {
    case DataKind::Cache:
        return "cache";
    case DataKind::Settings:
        return "settings";
    case DataKind::Documents:
        return "documents";
    }
    return "cache";
}

bool is_safe_relative_path(std::string_view path) noexcept {
    std::size_t begin = 0;
    while (begin <= path.size()) {
        std::size_t end = path.find('/', begin);
        if (end == std::string_view::npos) {
            end = path.size();
        }
        const std::string_view segment = path.substr(begin, end - begin);
        if (!made_of(segment, " ._-") || segment == "." || segment == "..") {
            return false;
        }
        begin = end + 1;
    }
    return true;
}

Result<PackageConfig> read_package_config(const JsonValue& root) {
    PackageConfig config;
    if (const JsonValue* updates = root.find("updates")) {
        auto read = read_updates(*updates);
        if (!read) {
            return std::unexpected(read.error());
        }
        config.updates = std::move(*read);
    }
    const JsonValue* table = root.find("package");
    if (table == nullptr) {
        return config;
    }
    if (table->as_object() == nullptr) {
        return std::unexpected("tessera.json: package must be an object");
    }
    constexpr std::array<std::string_view, 7> kKeys{
        "include",       "data",       "protocols", "fileAssociations",
        "msixPublisher", "perMachine", "network"};
    for (const JsonValue::Member& member : *table->as_object()) {
        if (std::find(kKeys.begin(), kKeys.end(), member.first) == kKeys.end()) {
            return std::unexpected(fail(member.first, "is not a known field"));
        }
    }
    const auto include = array_of(*table, "include");
    if (!include) {
        return std::unexpected(include.error());
    }
    for (const JsonValue& item : **include) {
        const auto path = text_of(&item, "include[]");
        if (!path || !is_safe_relative_path(*path)) {
            return std::unexpected(fail("include[]", "must be a project-relative path"));
        }
        config.include.push_back(*path);
    }
    if (auto done = read_data(*table, config); !done) {
        return std::unexpected(done.error());
    }
    if (auto done = read_handlers(*table, config); !done) {
        return std::unexpected(done.error());
    }
    const auto per_machine = flag_of(*table, "perMachine");
    const auto network = flag_of(*table, "network");
    if (!per_machine || !network) {
        return std::unexpected(per_machine ? network.error() : per_machine.error());
    }
    config.per_machine = *per_machine;
    config.network = *network;
    if (const JsonValue* publisher = table->find("msixPublisher")) {
        const auto text = text_of(publisher, "msixPublisher");
        if (!text || !text->starts_with("CN=")) {
            return std::unexpected(fail("msixPublisher", "must be a certificate subject, CN=..."));
        }
        config.msix_publisher = *text;
    }
    return config;
}

} // namespace tessera::packaging
