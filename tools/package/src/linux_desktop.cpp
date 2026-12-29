// SPDX-License-Identifier: MIT

#include "linux_desktop.hpp"

#include <algorithm>
#include <system_error>
#include <vector>

namespace tessera::packaging {
namespace {

namespace fs = std::filesystem;

std::string field_code(const PackageConfig& config) {
    return config.protocols.empty() && config.associations.empty() ? "" : " %U";
}

std::string mime_types(const PackageConfig& config) {
    std::string types;
    for (const std::string& scheme : config.protocols) {
        types += "x-scheme-handler/" + scheme + ";";
    }
    for (const FileAssociation& association : config.associations) {
        types += association.mime + ";";
    }
    return types;
}

// shared-mime-info: names the custom types so the desktop can map an extension to the app.
std::string mime_xml(const PackageConfig& config) {
    std::string xml =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<mime-info xmlns=\"http://www.freedesktop.org/standards/shared-mime-info\">\n";
    for (const FileAssociation& association : config.associations) {
        xml += "  <mime-type type=\"" + association.mime + "\">\n";
        xml += "    <comment>" + association.name + "</comment>\n";
        xml += "    <glob pattern=\"*." + association.extension + "\"/>\n";
        xml += "  </mime-type>\n";
    }
    return xml + "</mime-info>\n";
}

} // namespace

std::string desktop_with_exec(const Payload& payload, std::string_view entry,
                              std::string_view command) {
    std::string out;
    std::size_t begin = 0;
    while (begin < entry.size()) {
        std::size_t end = entry.find('\n', begin);
        if (end == std::string_view::npos) {
            end = entry.size();
        }
        const std::string_view line = entry.substr(begin, end - begin);
        if (line.starts_with("Exec=")) {
            out += "Exec=" + std::string(command) + field_code(payload.config) + "\n";
        } else {
            out += std::string(line) + "\n";
        }
        begin = end + 1;
    }
    return out;
}

Result<Tree> desktop_share(const Payload& payload, const fs::path& identity_dir) {
    const std::string& id = payload.identity.id;
    const Result<std::string> generated = read_file(identity_dir / "linux" / (id + ".desktop"));
    if (!generated) {
        return std::unexpected(generated.error());
    }
    std::string desktop = desktop_with_exec(payload, *generated, payload.identity.name);
    const std::string types = mime_types(payload.config);
    if (!types.empty()) {
        desktop += "MimeType=" + types + "\n";
    }
    Tree share;
    share.push_back(Entry{"applications/" + id + ".desktop", std::move(desktop)});

    const fs::path icons = identity_dir / "linux" / "icons";
    std::vector<fs::path> files;
    std::error_code error;
    for (fs::recursive_directory_iterator it(icons, error), end; !error && it != end;
         it.increment(error)) {
        if (it->is_regular_file()) {
            files.push_back(it->path());
        }
    }
    std::sort(files.begin(), files.end());
    for (const fs::path& file : files) {
        Result<std::string> bytes = read_file(file);
        if (!bytes) {
            return std::unexpected(bytes.error());
        }
        share.push_back(
            Entry{"icons/" + fs::relative(file, icons).generic_string(), std::move(*bytes)});
    }
    if (!payload.config.associations.empty()) {
        share.push_back(Entry{"mime/packages/" + id + ".xml", mime_xml(payload.config)});
    }
    return share;
}

} // namespace tessera::packaging
