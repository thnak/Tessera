// SPDX-License-Identifier: MIT

#include "linux_desktop.hpp"
#include "payload.hpp"
#include "tessera/appfw/update/install_settings.hpp"
#include "tessera/harness/json_write.hpp"
#include "tessera/ui/automation/sha256.hpp"

#include <algorithm>
#include <array>
#include <system_error>

namespace tessera::packaging {
namespace {

namespace fs = std::filesystem;

constexpr std::array<std::string_view, 4> kLicenseFiles{
    "LICENSE", "THIRD_PARTY_NOTICES.md", "THIRD_PARTY_LICENSES.txt", "sbom.spdx.json"};
// The resource directories of a project; sources inside them are compiled in, not shipped.
constexpr std::array<std::string_view, 4> kResourceDirs{"assets", "locales", "packages", "ui"};
constexpr std::array<std::string_view, 7> kSourceExtensions{".tsx", ".ts",  ".jsx", ".js",
                                                            ".cpp", ".hpp", ".h"};

bool is_binary_for(std::string_view bytes, Os os) {
    return os == Os::Linux ? bytes.starts_with("\x7f"
                                               "ELF")
                           : bytes.starts_with("MZ");
}

Result<void> add_file(Tree& tree, const fs::path& source, std::string path,
                      std::uint32_t mode = kModeFile) {
    Result<std::string> bytes = read_file(source);
    if (!bytes) {
        return std::unexpected(bytes.error());
    }
    tree.push_back(Entry{std::move(path), std::move(*bytes), mode});
    return {};
}

Result<void> add_binary(Tree& tree, const fs::path& source, std::string path, Os os) {
    if (auto done = add_file(tree, source, std::move(path), kModeExecutable); !done) {
        return done;
    }
    if (!is_binary_for(tree.back().data, os)) {
        return std::unexpected(source.generic_string() + " is not a " + std::string(to_string(os)) +
                               " executable");
    }
    return {};
}

// Adds `project/relative` (a file, or a directory walked in path order). Links are refused: they
// could name a file outside the project.
Result<void> add_resource(Tree& tree, const fs::path& project, const std::string& relative,
                          bool skip_sources) {
    const fs::path start = project / fs::path(relative);
    std::error_code error;
    if (fs::is_regular_file(start, error)) {
        return add_file(tree, start, "slots/a/" + relative);
    }
    std::vector<fs::path> files;
    for (fs::recursive_directory_iterator it(start, error), end; !error && it != end;
         it.increment(error)) {
        if (it->is_symlink()) {
            return std::unexpected("symbolic link in the payload: " + it->path().generic_string());
        }
        if (it->is_regular_file()) {
            files.push_back(it->path());
        }
    }
    if (error) {
        return std::unexpected("cannot list " + start.generic_string());
    }
    std::sort(files.begin(), files.end());
    for (const fs::path& file : files) {
        const std::string extension = file.extension().string();
        if (skip_sources && std::find(kSourceExtensions.begin(), kSourceExtensions.end(),
                                      extension) != kSourceExtensions.end()) {
            continue;
        }
        const std::string path = "slots/a/" + fs::relative(file, project).generic_string();
        if (find_entry(tree, path) != nullptr) {
            continue;
        }
        if (auto done = add_file(tree, file, path); !done) {
            return done;
        }
    }
    return {};
}

bool is_font(std::string_view path) {
    return path.ends_with(".ttf") || path.ends_with(".otf");
}

// The caches the framework itself writes are keyed by the sanitized window title
// (appfw/net_image_host.cpp), so it is a default beside the app id.
std::vector<DataEntry> default_data(const identity::AppIdentity& identity) {
    std::string title;
    for (const char c : identity.window_title) {
        const bool keep = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                          (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
        title.push_back(keep ? c : '-');
    }
    std::vector<DataEntry> data{{DataKind::Cache, identity.id},
                                {DataKind::Settings, identity.id},
                                {DataKind::Documents, identity.id}};
    if (title.find_first_not_of(".-") != std::string::npos && title != identity.id) {
        data.push_back({DataKind::Cache, title});
    }
    return data;
}

// The path rules the updater applies to a release (printable ASCII and names every file system
// accepts), checked here so a package that could not be updated is never produced.
bool is_portable_path(std::string_view path) {
    if (path.ends_with(".part") || path.starts_with(".tessera")) {
        return false;
    }
    std::size_t begin = 0;
    while (begin <= path.size()) {
        std::size_t end = path.find('/', begin);
        if (end == std::string_view::npos) {
            end = path.size();
        }
        const std::string_view segment = path.substr(begin, end - begin);
        if (segment.empty() || segment.back() == '.' || segment.back() == ' ') {
            return false;
        }
        std::string stem;
        for (const char c : segment.substr(0, segment.find('.'))) {
            stem.push_back(c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c);
        }
        const bool numbered = stem.size() == 4 &&
                              (stem.starts_with("COM") || stem.starts_with("LPT")) &&
                              stem[3] >= '1' && stem[3] <= '9';
        if (stem == "CON" || stem == "PRN" || stem == "AUX" || stem == "NUL" || numbered) {
            return false;
        }
        for (const char c : segment) {
            if (c < 0x20 || c > 0x7e ||
                std::string_view("<>:\"\\|?*").find(c) != std::string_view::npos) {
                return false;
            }
        }
        begin = end + 1;
    }
    return true;
}

// What the launcher and the app read to update this install.
std::string updater_settings(const Payload& payload) {
    namespace update = appfw::update;
    const UpdatesConfig& from = payload.config.updates;
    update::InstallSettings settings;
    settings.install.id = payload.identity.id;
    settings.install.platform = std::string(to_string(payload.os)) + "-" + payload.arch;
    settings.install.channel = from.channel;
    settings.install.key_sequence = from.key_sequence;
    // read_package_config accepted the key's shape.
    settings.install.keys = {
        update::parse_public_key(from.public_key).value_or(update::PublicKey{})};
    settings.source = from.source;
    settings.auto_apply = from.auto_apply;
    return update::encode_install_settings(settings);
}

Result<std::string> manifest_json(const Payload& payload) {
    using harness::JsonValue;
    JsonValue::Array data;
    for (const DataEntry& entry : payload.config.data) {
        data.push_back(
            JsonValue::object({{"kind", JsonValue::string(std::string(to_string(entry.kind)))},
                               {"path", JsonValue::string(entry.path)}}));
    }
    JsonValue::Array files;
    for (const Entry& entry : payload.root) {
        constexpr std::string_view kSlot = "slots/a/";
        if (!entry.path.starts_with(kSlot)) {
            continue;
        }
        files.push_back(JsonValue::object(
            {{"path", JsonValue::string(entry.path.substr(kSlot.size()))},
             {"size", JsonValue::integer(static_cast<std::int64_t>(entry.data.size()))},
             {"sha256", JsonValue::string(ui::automation::to_hex(
                            ui::automation::sha256(std::string_view(entry.data))))}}));
    }
    const JsonValue document = JsonValue::object(
        {{"manifestVersion", JsonValue::integer(1)},
         {"id", JsonValue::string(payload.identity.id)},
         {"version", JsonValue::string(payload.identity.version.text)},
         {"platform", JsonValue::string(std::string(to_string(payload.os)) + "-" + payload.arch)},
         {"executable", JsonValue::string(payload.exe_name)},
         {"data", JsonValue::array(std::move(data))},
         {"files", JsonValue::array(std::move(files))}});
    const auto text = harness::to_json(document);
    if (!text) {
        return std::unexpected("payload.json: a value is not valid UTF-8");
    }
    return *text + "\n";
}

} // namespace

std::string_view to_string(Os os) noexcept {
    return os == Os::Linux ? "linux" : "windows";
}

std::string artifact_stem(const Payload& payload) {
    return payload.identity.name + "-" + payload.identity.version.text + "-" +
           std::string(to_string(payload.os)) + "-" + payload.arch;
}

const Entry* find_entry(const Tree& tree, std::string_view path) {
    for (const Entry& entry : tree) {
        if (entry.path == path) {
            return &entry;
        }
    }
    return nullptr;
}

Result<Payload> build_payload(const PayloadInput& input) {
    Payload payload;
    payload.identity = input.identity;
    payload.config = input.config;
    payload.os = input.os;
    payload.arch = input.arch;
    payload.exe_name = input.identity.name + (input.os == Os::Windows ? ".exe" : "");
    if (payload.config.data.empty()) {
        payload.config.data = default_data(input.identity);
    }
    Tree& root = payload.root;
    if (auto done = add_binary(root, input.launcher, payload.exe_name, input.os); !done) {
        return std::unexpected(done.error());
    }
    root.push_back(Entry{"current", "a\n"});
    if (auto done = add_binary(root, input.executable, "slots/a/" + payload.exe_name, input.os);
        !done) {
        return std::unexpected(done.error());
    }
    for (const std::string_view name : kLicenseFiles) {
        if (auto done =
                add_file(root, input.licenses / name, "slots/a/licenses/" + std::string(name));
            !done) {
            return std::unexpected("license files: " + done.error() + " (pass --licenses)");
        }
    }
    std::error_code error;
    if (fs::is_regular_file(input.project / "LICENSE", error)) {
        if (auto done = add_file(root, input.project / "LICENSE", "slots/a/licenses/APP-LICENSE");
            !done) {
            return std::unexpected(done.error());
        }
    }
    for (const std::string_view directory : kResourceDirs) {
        if (!fs::is_directory(input.project / directory, error)) {
            continue;
        }
        if (auto done = add_resource(root, input.project, std::string(directory), true); !done) {
            return std::unexpected(done.error());
        }
    }
    for (const std::string& extra : input.config.include) {
        if (!fs::exists(input.project / fs::path(extra), error)) {
            return std::unexpected("package.include names a missing path: " + extra);
        }
        if (auto done = add_resource(root, input.project, extra, false); !done) {
            return std::unexpected(done.error());
        }
    }
    if (std::none_of(root.begin(), root.end(), [](const Entry& e) { return is_font(e.path); })) {
        payload.warnings.push_back(
            "the payload holds no font file; a `tessera new` app needs one under assets/fonts");
    }
    if (input.os == Os::Linux) {
        Result<Tree> share = desktop_share(payload, input.identity_dir);
        if (!share) {
            return std::unexpected(share.error());
        }
        payload.share = std::move(*share);
        append_under(root, "slots/a/share", payload.share);
    } else {
        const fs::path icon = input.identity_dir / "windows" / "app.ico";
        if (fs::is_regular_file(icon, error)) {
            if (auto done = add_file(root, icon, "app.ico"); !done) {
                return std::unexpected(done.error());
            }
        }
    }
    for (const Entry& entry : root) {
        if (!is_portable_path(entry.path)) {
            return std::unexpected("file name not allowed in a package (printable ASCII, no "
                                   "trailing '.' or space, no device name, not *.part): " +
                                   entry.path);
        }
    }
    if (payload.config.updates.enabled) {
        root.push_back(Entry{"slots/a/updater.json", updater_settings(payload)});
    }
    Result<std::string> manifest = manifest_json(payload);
    if (!manifest) {
        return std::unexpected(manifest.error());
    }
    root.push_back(Entry{"slots/a/payload.json", std::move(*manifest)});
    return payload;
}

} // namespace tessera::packaging
