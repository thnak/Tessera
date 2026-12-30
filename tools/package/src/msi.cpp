// SPDX-License-Identifier: MIT

// MSI (docs/specs/packaging-v1.md section 5.6): a WiX v3 source over the install layout, compiled
// by wixl (msitools) or candle and light (WiX 3). Per-user by default; an app that declares
// package.perMachine also gets a per-machine installer for enterprise deployment.

#include "app_identity_emit.hpp"
#include "archive.hpp"
#include "formats.hpp"
#include "tessera/ui/automation/sha256.hpp"

#include <fstream>
#include <map>
#include <set>
#include <system_error>

namespace tessera::packaging {
namespace {

namespace fs = std::filesystem;
using identity::xml_escape;

// A stable GUID from a name, so a rebuild upgrades the same product and keeps component ids.
std::string guid(std::string_view name) {
    const auto digest = ui::automation::sha256(name);
    std::string hex = ui::automation::to_hex(digest).substr(0, 32);
    hex[12] = '5';
    hex[16] = '8';
    for (char& c : hex) {
        c = c >= 'a' && c <= 'f' ? static_cast<char>(c - 'a' + 'A') : c;
    }
    return hex.substr(0, 8) + "-" + hex.substr(8, 4) + "-" + hex.substr(12, 4) + "-" +
           hex.substr(16, 4) + "-" + hex.substr(20, 12);
}

std::string folder_name(const identity::AppIdentity& app) {
    std::string name;
    for (const char c : app.display_name) {
        if (std::string_view("<>:\"/\\|?*").find(c) == std::string_view::npos) {
            name += c;
        }
    }
    while (!name.empty() && (name.back() == '.' || name.back() == ' ')) {
        name.pop_back();
    }
    return name.empty() ? app.name : name;
}

struct Directory {
    std::map<std::string, Directory> children;
    std::vector<std::pair<std::string, std::string>> files; // name, path in the layout
};

Directory directory_tree(const Tree& tree) {
    Directory root;
    for (const Entry& entry : tree) {
        Directory* at = &root;
        std::size_t begin = 0;
        for (std::size_t slash = entry.path.find('/'); slash != std::string::npos;
             slash = entry.path.find('/', begin)) {
            at = &at->children[entry.path.substr(begin, slash - begin)];
            begin = slash + 1;
        }
        at->files.emplace_back(entry.path.substr(begin), entry.path);
    }
    return root;
}

class Source {
public:
    Source(const Payload& payload, bool per_machine)
        : payload_(payload),
          per_machine_(per_machine) {}

    [[nodiscard]] std::string text() {
        const identity::AppIdentity& app = payload_.identity;
        const std::string version = std::to_string(app.version.major) + "." +
                                    std::to_string(app.version.minor) + "." +
                                    std::to_string(app.version.patch);
        const std::string upgrade = guid(app.id + (per_machine_ ? "/machine" : "/user"));
        std::string xml = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                          "<Wix xmlns=\"http://schemas.microsoft.com/wix/2006/wi\">\n";
        xml += "  <Product Id=\"*\" Name=\"" + xml_escape(app.display_name) +
               "\" Language=\"1033\" Version=\"" + version + "\"\n           Manufacturer=\"" +
               xml_escape(app.publisher.empty() ? app.display_name : app.publisher) +
               "\" UpgradeCode=\"" + upgrade + "\">\n";
        xml += std::string("    <Package InstallerVersion=\"500\" Compressed=\"yes\" "
                           "InstallScope=\"") +
               (per_machine_ ? "perMachine" : "perUser") + "\"/>\n";
        xml += "    <MajorUpgrade DowngradeErrorMessage=\"A newer version is installed.\"/>\n"
               "    <Media Id=\"1\" Cabinet=\"app.cab\" EmbedCab=\"yes\"/>\n";
        if (find_entry(payload_.root, "app.ico") != nullptr) {
            xml += "    <Icon Id=\"app.ico\" SourceFile=\"files/app.ico\"/>\n"
                   "    <Property Id=\"ARPPRODUCTICON\" Value=\"app.ico\"/>\n";
        }
        xml += "    <Directory Id=\"TARGETDIR\" Name=\"SourceDir\">\n";
        const std::string folder =
            "<Directory Id=\"INSTALLDIR\" Name=\"" + xml_escape(folder_name(app)) + "\">\n";
        const Directory tree = directory_tree(payload_.root);
        if (per_machine_) {
            xml += "      <Directory Id=\"ProgramFiles64Folder\">\n        " + folder;
            body(xml, tree, "INSTALLDIR", "          ");
            xml += "        </Directory>\n      </Directory>\n";
        } else {
            xml += "      <Directory Id=\"LocalAppDataFolder\">\n"
                   "        <Directory Id=\"UserProgramsDir\" Name=\"Programs\">\n          " +
                   folder;
            remove_folder("UserProgramsDir");
            body(xml, tree, "INSTALLDIR", "            ");
            xml += "          </Directory>\n        </Directory>\n      </Directory>\n";
        }
        xml += "      <Directory Id=\"ProgramMenuFolder\"/>\n    </Directory>\n";
        xml += shortcut() + handlers() + cleanup();
        xml += "    <Feature Id=\"Main\" Level=\"1\">\n";
        for (const std::string& component : components_) {
            xml += "      <ComponentRef Id=\"" + component + "\"/>\n";
        }
        xml += "    </Feature>\n  </Product>\n</Wix>\n";
        return xml;
    }

private:
    [[nodiscard]] std::string registry_root() const {
        return per_machine_ ? "HKLM" : "HKCU";
    }

    // A per-user component is keyed by a registry value, a per-machine one by its file.
    [[nodiscard]] std::string component(const std::string& id, std::string_view extra) {
        components_.push_back(id);
        return "<Component Id=\"" + id + "\" Guid=\"" +
               guid(payload_.identity.id + (per_machine_ ? "/machine/" : "/user/") + id +
                    std::string(extra)) +
               "\" Win64=\"yes\">";
    }

    [[nodiscard]] std::string key_value(const std::string& name) const {
        return "<RegistryValue Root=\"" + registry_root() + "\" Key=\"Software\\" +
               payload_.identity.id + "\\Install\" Name=\"" + name +
               "\" Type=\"integer\" Value=\"1\" KeyPath=\"yes\"/>";
    }

    void body(std::string& xml, const Directory& directory, const std::string& id,
              const std::string& indent) {
        for (const auto& [name, path] : directory.files) {
            const std::string number = std::to_string(next_++);
            xml += indent + component("C" + number, path) + "\n";
            xml += indent + "  <File Id=\"F" + number + "\" Name=\"" + xml_escape(name) +
                   "\" Source=\"files/" + xml_escape(path) + "\"" +
                   (per_machine_ ? " KeyPath=\"yes\"" : "") + "/>\n";
            if (!per_machine_) {
                xml += indent + "  " + key_value("C" + number) + "\n";
            }
            xml += indent + "</Component>\n";
        }
        for (const auto& [name, child] : directory.children) {
            const std::string child_id = "D" + std::to_string(next_++);
            xml +=
                indent + "<Directory Id=\"" + child_id + "\" Name=\"" + xml_escape(name) + "\">\n";
            body(xml, child, child_id, indent + "  ");
            xml += indent + "</Directory>\n";
        }
        if (!per_machine_) {
            remove_folder(id);
        }
    }

    // A per-user directory has to be removed explicitly (ICE64).
    void remove_folder(const std::string& id) {
        folders_.push_back(id);
    }

    [[nodiscard]] std::string shortcut() {
        const identity::AppIdentity& app = payload_.identity;
        std::string xml = "    <DirectoryRef Id=\"ProgramMenuFolder\">\n      " +
                          component("CShortcut", "") + "\n";
        xml += "        <Shortcut Id=\"AppShortcut\" Name=\"" + xml_escape(folder_name(app)) +
               "\" Target=\"[INSTALLDIR]" + xml_escape(payload_.exe_name) +
               "\" WorkingDirectory=\"INSTALLDIR\"" +
               (find_entry(payload_.root, "app.ico") != nullptr ? " Icon=\"app.ico\"" : "") +
               "/>\n";
        xml += "        " + key_value("Shortcut") + "\n      </Component>\n    </DirectoryRef>\n";
        return xml;
    }

    [[nodiscard]] std::string registry_key(const std::string& key, const std::string& value,
                                           bool protocol) const {
        std::string xml = "        <RegistryKey Root=\"" + registry_root() +
                          "\" Key=\"Software\\Classes\\" + xml_escape(key) + "\">\n";
        xml += "          <RegistryValue Type=\"string\" Value=\"" + xml_escape(value) + "\"/>\n";
        if (protocol) {
            xml += "          <RegistryValue Type=\"string\" Name=\"URL Protocol\" "
                   "Value=\"\"/>\n";
        }
        return xml + "        </RegistryKey>\n";
    }

    [[nodiscard]] std::string handlers() {
        const PackageConfig& config = payload_.config;
        if (config.protocols.empty() && config.associations.empty()) {
            return {};
        }
        const std::string command = "\"[INSTALLDIR]" + payload_.exe_name + "\" \"%1\"";
        std::string xml = "    <DirectoryRef Id=\"INSTALLDIR\">\n      " +
                          component("CHandlers", "") + "\n        " + key_value("Handlers") + "\n";
        for (const std::string& scheme : config.protocols) {
            xml += registry_key(scheme, "URL:" + payload_.identity.display_name, true);
            xml += registry_key(scheme + "\\shell\\open\\command", command, false);
        }
        for (const FileAssociation& association : config.associations) {
            const std::string type = payload_.identity.id + "." + association.extension;
            xml += registry_key("." + association.extension, type, false);
            xml += registry_key(type, association.name, false);
            xml += registry_key(type + "\\shell\\open\\command", command, false);
        }
        return xml + "      </Component>\n    </DirectoryRef>\n";
    }

    [[nodiscard]] std::string cleanup() {
        if (folders_.empty()) {
            return {};
        }
        std::string xml = "    <DirectoryRef Id=\"INSTALLDIR\">\n      " +
                          component("CFolders", "") + "\n        " + key_value("Folders") + "\n";
        // A reinstall or upgrade starts from the installed payload, not an updater state left by
        // the one before it.
        int index = 0;
        for (const std::string_view name :
             {"state.json", "state.lock", "stage.lock", "state.json.*.tmp", "current.*.tmp"}) {
            xml += "        <RemoveFile Id=\"Updater" + std::to_string(index++) + "\" Name=\"" +
                   std::string(name) + "\" On=\"both\"/>\n";
        }
        for (const std::string& folder : folders_) {
            xml += "        <RemoveFolder Id=\"R" + folder + "\" Directory=\"" + folder +
                   "\" On=\"uninstall\"/>\n";
        }
        return xml + "      </Component>\n    </DirectoryRef>\n";
    }

    const Payload& payload_;
    bool per_machine_;
    std::uint32_t next_ = 1;
    std::vector<std::string> components_;
    std::vector<std::string> folders_;
};

// wixl (msitools) has no RemoveFile element and refuses the whole source. It gets a copy without
// those rows; the source archive keeps them for candle and light.
Result<std::string> wixl_source(const fs::path& work, const std::string& stem) {
    std::ifstream in(work / (stem + ".wxs"));
    std::string name = stem + ".wixl.wxs";
    std::ofstream out(work / name);
    for (std::string line; std::getline(in, line);) {
        if (line.find("<RemoveFile ") == std::string::npos) {
            out << line << '\n';
        }
    }
    out.close();
    if (in.bad() || !out) {
        return std::unexpected("cannot write " + name);
    }
    return name;
}

Result<void> compile(const BuildOptions& options, const Payload& payload, const fs::path& work,
                     const std::string& stem, BuildResult& result) {
    const std::string source = stem + ".wxs";
    const fs::path file = options.out / (stem + ".msi");
    std::error_code error;
    const fs::path absolute = fs::absolute(file, error);
    const std::string cd = "cd " + quote_argument(work) + " && ";
    const fs::path wixl = find_program("wixl");
    const fs::path candle = find_program("candle");
    const fs::path light = find_program("light");
    bool ok = false;
    if (!wixl.empty()) {
        const auto reduced = wixl_source(work, stem);
        if (!reduced) {
            return std::unexpected(reduced.error());
        }
        ok = run_command(cd + quote_argument(wixl) + " -a " +
                         (payload.arch == "aarch64" ? "arm64" : "x64") + " -o " +
                         quote_argument(absolute) + " " + *reduced);
        result.notes.push_back("msi: built with wixl, which cannot remove updater state files on "
                               "reinstall or uninstall; build with candle and light for that");
    } else if (!candle.empty() && !light.empty()) {
        ok = run_command(cd + quote_argument(candle) + " -nologo -arch x64 -out app.wixobj " +
                         source) &&
             run_command(cd + quote_argument(light) + " -nologo -sice:ICE91 -out " +
                         quote_argument(absolute) + " app.wixobj");
    } else {
        result.notes.push_back("msi: wrote the WiX source only; neither wixl nor candle/light is "
                               "installed");
        return {};
    }
    if (!ok) {
        return std::unexpected("the MSI compiler failed on " + source);
    }
    result.artifacts.push_back(file);
    return sign_file(options, file);
}

} // namespace

Result<void> build_msi(const Payload& payload, const BuildOptions& options, BuildResult& result) {
    for (const bool per_machine : {false, true}) {
        if (per_machine && !payload.config.per_machine) {
            continue;
        }
        const std::string stem = artifact_stem(payload) + (per_machine ? "-machine" : "");
        const fs::path work = options.work / (per_machine ? "msi-machine" : "msi");
        std::error_code error;
        fs::remove_all(work, error);
        Tree sources;
        append_under(sources, "files", payload.root);
        sources.push_back(Entry{stem + ".wxs", Source(payload, per_machine).text()});
        if (auto done = write_tree(work, sources); !done) {
            return done;
        }
        // The source archive builds the same MSI on any host with a compiler.
        Tree zipped;
        append_under(zipped, stem + "-wix", sources);
        const Result<std::string> zip =
            write_zip(std::move(zipped), options.mtime, Compression::Deflate);
        if (!zip) {
            return std::unexpected(zip.error());
        }
        const fs::path archive = options.out / (stem + "-wix.zip");
        if (auto done = write_file(archive, *zip); !done) {
            return done;
        }
        result.artifacts.push_back(archive);
        if (auto done = compile(options, payload, work, stem, result); !done) {
            return done;
        }
    }
    return {};
}

} // namespace tessera::packaging
