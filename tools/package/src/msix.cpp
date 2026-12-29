// SPDX-License-Identifier: MIT

// MSIX (docs/specs/packaging-v1.md section 5.5): an OPC ZIP with AppxManifest.xml, a content-type
// table and a block map of SHA-256 hashes over 64 KiB blocks. Entries are stored, not compressed,
// so each block is a plain slice of the file. The package is unsigned unless the signing hook
// signs it.

#include "app_identity_emit.hpp"
#include "archive.hpp"
#include "formats.hpp"
#include "icon_render.hpp"
#include "tessera/ui/automation/sha256.hpp"

#include <algorithm>
#include <array>
#include <set>

namespace tessera::packaging {
namespace {

constexpr std::size_t kBlockBytes = 65536;
constexpr std::string_view kXmlHeader = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";

using identity::xml_escape;

// A part name in the ZIP is a URI: everything outside the unreserved set is percent-encoded.
std::string part_name(std::string_view path) {
    constexpr std::string_view kKept = "._~!$&'()+,;=@-/";
    constexpr std::string_view kHex = "0123456789ABCDEF";
    std::string out;
    for (const char c : path) {
        const bool alnum =
            (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
        if (alnum || kKept.find(c) != std::string_view::npos) {
            out += c;
        } else {
            const auto byte = static_cast<unsigned char>(c);
            out += '%';
            out += kHex[byte >> 4];
            out += kHex[byte & 15U];
        }
    }
    return out;
}

// Package identity names allow letters, digits, '.' and '-', 3 to 50 characters.
std::string package_name(std::string_view id) {
    std::string name;
    for (const char c : id.substr(0, 50)) {
        name += c == '_' ? '-' : c;
    }
    return name;
}

std::string publisher_subject(const Payload& payload) {
    if (!payload.config.msix_publisher.empty()) {
        return payload.config.msix_publisher;
    }
    std::string name;
    for (const char c : payload.identity.publisher) {
        const bool keep = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                          (c >= '0' && c <= '9') || c == ' ' || c == '.' || c == '-';
        if (keep) {
            name += c;
        }
    }
    // The OID marks a package Windows may install unsigned (Add-AppxPackage -AllowUnsigned).
    return "CN=" + (name.empty() ? payload.identity.name : name) +
           ", OID.2.25.311729368913984317654407730594956997722=1";
}

std::string extensions(const PackageConfig& config) {
    std::string xml;
    for (const std::string& scheme : config.protocols) {
        xml += "        <uap:Extension Category=\"windows.protocol\">\n"
               "          <uap:Protocol Name=\"" +
               xml_escape(scheme) +
               "\"/>\n"
               "        </uap:Extension>\n";
    }
    for (const FileAssociation& association : config.associations) {
        std::string name;
        for (const char c : association.extension) {
            name += c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
        }
        xml += "        <uap:Extension Category=\"windows.fileTypeAssociation\">\n"
               "          <uap:FileTypeAssociation Name=\"" +
               xml_escape(name) +
               "\">\n"
               "            <uap:SupportedFileTypes><uap:FileType>." +
               xml_escape(name) +
               "</uap:FileType></uap:SupportedFileTypes>\n"
               "          </uap:FileTypeAssociation>\n"
               "        </uap:Extension>\n";
    }
    return xml.empty() ? xml : "      <Extensions>\n" + xml + "      </Extensions>\n";
}

std::string appx_manifest(const Payload& payload) {
    const identity::AppIdentity& app = payload.identity;
    const std::string name = xml_escape(app.display_name);
    const std::string publisher = app.publisher.empty() ? app.display_name : app.publisher;
    const std::string description = app.description.empty() ? app.display_name : app.description;
    const identity::Version& v = app.version;
    std::string xml(kXmlHeader);
    xml +=
        "<Package xmlns=\"http://schemas.microsoft.com/appx/manifest/foundation/windows10\"\n"
        "         xmlns:uap=\"http://schemas.microsoft.com/appx/manifest/uap/windows10\"\n"
        "         xmlns:rescap=\"http://schemas.microsoft.com/appx/manifest/foundation/windows10/"
        "restrictedcapabilities\"\n"
        "         IgnorableNamespaces=\"uap rescap\">\n";
    xml += "  <Identity Name=\"" + xml_escape(package_name(app.id)) + "\" Publisher=\"" +
           xml_escape(publisher_subject(payload)) + "\" Version=\"" + std::to_string(v.major) +
           "." + std::to_string(v.minor) + "." + std::to_string(v.patch) +
           ".0\" ProcessorArchitecture=\"" + (payload.arch == "aarch64" ? "arm64" : "x64") +
           "\"/>\n";
    xml += "  <Properties>\n    <DisplayName>" + name + "</DisplayName>\n" +
           "    <PublisherDisplayName>" + xml_escape(publisher) + "</PublisherDisplayName>\n" +
           "    <Logo>Assets\\StoreLogo.png</Logo>\n  </Properties>\n";
    xml += "  <Dependencies>\n    <TargetDeviceFamily Name=\"Windows.Desktop\" "
           "MinVersion=\"10.0.17763.0\" MaxVersionTested=\"10.0.22621.0\"/>\n  </Dependencies>\n";
    xml += "  <Resources>\n    <Resource Language=\"en-us\"/>\n  </Resources>\n";
    xml += "  <Applications>\n    <Application Id=\"App\" Executable=\"" +
           xml_escape(payload.exe_name) + "\" EntryPoint=\"Windows.FullTrustApplication\">\n";
    xml += "      <uap:VisualElements DisplayName=\"" + name + "\" Description=\"" +
           xml_escape(description) +
           "\"\n        BackgroundColor=\"transparent\" "
           "Square150x150Logo=\"Assets\\Square150x150Logo.png\"\n        "
           "Square44x44Logo=\"Assets\\Square44x44Logo.png\"/>\n";
    xml += extensions(payload.config);
    xml += "    </Application>\n  </Applications>\n";
    xml += "  <Capabilities>\n    <rescap:Capability Name=\"runFullTrust\"/>\n"
           "  </Capabilities>\n</Package>\n";
    return xml;
}

std::string content_types(const Tree& tree) {
    std::set<std::string> extensions_seen;
    std::string overrides;
    for (const Entry& entry : tree) {
        const std::size_t slash = entry.path.rfind('/');
        const std::size_t dot = entry.path.rfind('.');
        const bool has_extension =
            dot != std::string::npos && (slash == std::string::npos || dot > slash);
        if (entry.path == "AppxManifest.xml") {
            continue;
        }
        if (has_extension) {
            std::string extension = part_name(entry.path.substr(dot + 1));
            std::transform(extension.begin(), extension.end(), extension.begin(), [](char c) {
                return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
            });
            extensions_seen.insert(std::move(extension));
        } else {
            overrides += "  <Override PartName=\"/" + xml_escape(part_name(entry.path)) +
                         "\" ContentType=\"application/octet-stream\"/>\n";
        }
    }
    std::string xml(kXmlHeader);
    xml += "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">\n";
    for (const std::string& extension : extensions_seen) {
        xml += "  <Default Extension=\"" + xml_escape(extension) +
               "\" ContentType=\"application/octet-stream\"/>\n";
    }
    xml += overrides;
    xml += "  <Override PartName=\"/AppxManifest.xml\" "
           "ContentType=\"application/vnd.ms-appx.manifest+xml\"/>\n";
    xml += "  <Override PartName=\"/AppxBlockMap.xml\" "
           "ContentType=\"application/vnd.ms-appx.blockmap+xml\"/>\n";
    return xml + "</Types>\n";
}

std::string block_map(const Tree& tree) {
    std::string xml(kXmlHeader);
    xml += "<BlockMap xmlns=\"http://schemas.microsoft.com/appx/2010/blockmap\" "
           "HashMethod=\"http://www.w3.org/2001/04/xmlenc#sha256\">\n";
    for (const Entry& entry : tree) {
        std::string name = entry.path;
        std::replace(name.begin(), name.end(), '/', '\\');
        // LfhSize is the local file header: 30 bytes and the stored name.
        xml += "  <File Name=\"" + xml_escape(name) + "\" Size=\"" +
               std::to_string(entry.data.size()) + "\" LfhSize=\"" +
               std::to_string(30 + part_name(entry.path).size()) + "\">\n";
        for (std::size_t at = 0; at < entry.data.size(); at += kBlockBytes) {
            const auto digest =
                ui::automation::sha256(std::string_view(entry.data).substr(at, kBlockBytes));
            xml += "    <Block Hash=\"" +
                   base64(std::string_view(reinterpret_cast<const char*>(digest.bytes.data()),
                                           digest.bytes.size())) +
                   "\"/>\n";
        }
        xml += "  </File>\n";
    }
    return xml + "</BlockMap>\n";
}

Result<void> add_logos(Tree& tree, const BuildOptions& options) {
    if (!identity::render_available()) {
        return std::unexpected("MSIX needs rendered logos: this build has no SVG rasterizer "
                               "(TESSERA_ENABLE_THORVG=OFF)");
    }
    constexpr std::array<std::pair<std::string_view, std::uint32_t>, 3> kLogos{
        {{"StoreLogo", 50}, {"Square44x44Logo", 44}, {"Square150x150Logo", 150}}};
    for (const auto& [logo, size] : kLogos) {
        const auto png = identity::render_svg_png(options.icon_svg, size);
        if (!png) {
            return std::unexpected("MSIX logo: " + png.error());
        }
        tree.push_back(Entry{"Assets/" + std::string(logo) + ".png", *png});
    }
    return {};
}

} // namespace

Result<void> build_msix(const Payload& payload, const BuildOptions& options, BuildResult& result) {
    Tree files = payload.root;
    if (auto done = add_logos(files, options); !done) {
        return done;
    }
    files.push_back(Entry{"AppxManifest.xml", appx_manifest(payload)});
    std::sort(files.begin(), files.end(),
              [](const Entry& a, const Entry& b) { return a.path < b.path; });
    const std::string map = block_map(files);
    const std::string types = content_types(files);
    Tree zipped;
    for (const Entry& entry : files) {
        zipped.push_back(Entry{part_name(entry.path), entry.data, entry.mode});
    }
    zipped.push_back(Entry{"AppxBlockMap.xml", map});
    zipped.push_back(Entry{"[Content_Types].xml", types});
    const Result<std::string> zip =
        write_zip(std::move(zipped), options.mtime, Compression::Stored, true);
    if (!zip) {
        return std::unexpected(zip.error());
    }
    const std::filesystem::path file = options.out / (artifact_stem(payload) + ".msix");
    if (auto done = write_file(file, *zip); !done) {
        return done;
    }
    result.artifacts.push_back(file);
    if (options.sign_command.empty()) {
        result.notes.push_back("msix: unsigned; Windows installs it only after signing (or with "
                               "Add-AppxPackage -AllowUnsigned from an elevated prompt)");
    }
    return sign_file(options, file);
}

} // namespace tessera::packaging
