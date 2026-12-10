// SPDX-License-Identifier: MIT

// The platform emitters of the app identity (tools/identity): golden text for every generated file
// of a fixed identity, the ICO and ICNS containers read back, and the degraded output of a build
// with no rasterizer. The PNG payloads are stand-ins here (the real pixels are in
// identity_driver_tests.cpp), so these goldens do not depend on a rasterizer or an image codec.

#include "app_identity.hpp"
#include "app_identity_emit.hpp"
#include "identity_test_support.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace id = tessera::identity;
using identity_test::check;
using identity_test::contains;

namespace {

id::AppIdentity fixture() {
    id::AppIdentity identity;
    identity.name = "hello-world";
    identity.ns = "hello_world";
    identity.version = id::Version{1, 2, 3, "1.2.3-beta.1"};
    identity.display_name = "H\xC3\xA9llo W\xC3\xB6rld & Co";
    identity.id = "com.acme.helloworld";
    identity.publisher = "Acme \"Labs\" <Ltd>";
    identity.description = "A mosaic's demo, with \"quotes\" & a backslash \\.";
    identity.window_title = identity.display_name;
    identity.categories = {"Game", "Graphics", "Utility"};
    identity.display_name_defaulted = false;
    identity.id_defaulted = false;
    return identity;
}

// Distinct, size-tagged payloads: the containers must place each size's bytes where the format
// says, and a golden can pin the layout without a PNG encoder.
id::IconSet fake_icons() {
    id::IconSet icons;
    for (const std::uint32_t size : id::kIconSizes) {
        icons.png[size] = "PNG" + std::to_string(size);
    }
    icons.svg = "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 8 8\"/>\n";
    return icons;
}

std::uint32_t le16(const std::string& bytes, std::size_t at) {
    return static_cast<unsigned char>(bytes[at]) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[at + 1])) << 8U);
}
std::uint32_t le32(const std::string& bytes, std::size_t at) {
    return le16(bytes, at) | (le16(bytes, at + 2) << 16U);
}
std::uint32_t be32(const std::string& bytes, std::size_t at) {
    return (static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[at])) << 24U) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[at + 1])) << 16U) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[at + 2])) << 8U) |
           static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[at + 3]));
}

void test_ico() {
    const id::IconSet icons = fake_icons();
    const std::vector<std::uint32_t> sizes{16, 48, 256};
    const std::string ico = id::build_ico(icons, sizes);
    check(ico.size() == 6 + 3 * 16 + 5 + 5 + 6, "ico: header + directory + payloads");
    check(le16(ico, 0) == 0 && le16(ico, 2) == 1 && le16(ico, 4) == 3,
          "ico: reserved, type 1, count");
    check(static_cast<unsigned char>(ico[6]) == 16 && static_cast<unsigned char>(ico[7]) == 16,
          "ico: 16 px entry");
    check(static_cast<unsigned char>(ico[6 + 32]) == 0 &&
              static_cast<unsigned char>(ico[6 + 33]) == 0,
          "ico: 256 px is stored as 0");
    check(le16(ico, 6 + 4) == 1 && le16(ico, 6 + 6) == 32, "ico: planes 1, 32 bpp");
    for (std::size_t entry = 0; entry < 3; ++entry) {
        const std::size_t at = 6 + entry * 16;
        const std::string expected = "PNG" + std::to_string(sizes[entry]);
        check(le32(ico, at + 8) == expected.size(),
              "ico: byte count of entry " + std::to_string(entry));
        check(ico.substr(le32(ico, at + 12), expected.size()) == expected,
              "ico: payload offset of entry " + std::to_string(entry));
    }
    check(id::build_ico(icons, {16, 20}).empty(), "ico: a missing size yields nothing");
}

void test_icns() {
    const id::IconSet icons = fake_icons();
    const std::string icns = id::build_icns(icons);
    check(icns.substr(0, 4) == "icns" && be32(icns, 4) == icns.size(), "icns: magic and length");
    std::vector<std::string> types;
    std::size_t at = 8;
    while (at + 8 <= icns.size()) {
        types.push_back(icns.substr(at, 4));
        at += be32(icns, at + 4);
    }
    check(at == icns.size(), "icns: the chunks tile the file exactly");
    check(types == std::vector<std::string>{"icp4", "icp5", "icp6", "ic07", "ic08", "ic09", "ic10",
                                            "ic11", "ic12", "ic13", "ic14"},
          "icns: chunk types in order");
    check(be32(icns, 8 + 4) == 8 + 5 && icns.substr(16, 5) == "PNG16", "icns: the 16 px chunk");
    id::IconSet partial = icons;
    partial.png.erase(1024);
    check(id::build_icns(partial).empty(), "icns: a missing size yields nothing");
}

void emit_all_goldens(bool update) {
    const id::AppIdentity identity = fixture();
    const id::IconSet icons = fake_icons();
    for (const id::Platform platform : id::kAllPlatforms) {
        std::vector<id::Diagnostic> diagnostics;
        const std::vector<id::OutFile> files =
            id::emit_platform(platform, identity, icons, diagnostics);
        check(diagnostics.empty(), std::string(id::to_string(platform)) + ": no diagnostics");
        check(!files.empty(), std::string(id::to_string(platform)) + ": files emitted");
        for (const id::OutFile& file : files) {
            const bool text = !(file.path.ends_with(".png") || file.path.ends_with(".ico") ||
                                file.path.ends_with(".icns"));
            if (text) {
                identity_test::check_golden("emit/" + file.path, file.bytes, update);
            } else if (file.path.ends_with(".ico") || file.path.ends_with(".icns")) {
                identity_test::check_golden("emit/" + file.path + ".hex",
                                            identity_test::hex_dump(file.bytes), update);
            } else {
                check(file.bytes.starts_with("PNG"),
                      file.path + ": a stand-in png payload is copied");
            }
            check(file.path.find('\\') == std::string::npos && file.path.front() != '/',
                  file.path + ": relative POSIX path");
            if (text) {
                check(file.bytes.find('\r') == std::string::npos,
                      file.path + ": LF line endings only");
            }
        }
    }
}

void test_text_contents() {
    const id::AppIdentity identity = fixture();
    const id::IconSet icons = fake_icons();
    std::vector<id::Diagnostic> diagnostics;

    const auto find = [](const std::vector<id::OutFile>& files,
                         std::string_view path) -> std::string {
        for (const id::OutFile& file : files) {
            if (file.path == path) {
                return file.bytes;
            }
        }
        return "<missing " + std::string(path) + ">";
    };
    const std::vector<id::OutFile> windows = id::emit_windows(identity, icons, diagnostics);
    const std::string rc = find(windows, "windows/app.rc");
    check(contains(rc, "FILEVERSION 1,2,3,0") &&
              contains(rc, "VALUE \"ProductVersion\", \"1.2.3-beta.1\""),
          "rc: version numbers");
    check(contains(rc, "Acme \"\"Labs\"\" <Ltd>"), "rc: quotes are doubled");
    check(contains(rc, "\\\\.\""), "rc: a backslash is doubled");
    check(contains(rc, "1 ICON \"app.ico\"") && contains(rc, "1 24 \"app.manifest\""),
          "rc: icon and manifest resources");
    const std::string manifest = find(windows, "windows/app.manifest");
    check(contains(manifest, "name=\"com.acme.helloworld\"") &&
              contains(manifest, "version=\"1.2.3.0\""),
          "manifest: assembly identity");
    check(contains(manifest, "H\xC3\xA9llo W\xC3\xB6rld &amp; Co"),
          "manifest: the name is escaped");

    const std::vector<id::OutFile> web = id::emit_web(identity, icons, diagnostics);
    const std::string head = find(web, "web/head.html");
    check(contains(head, "<title>H\xC3\xA9llo W\xC3\xB6rld &amp; Co</title>"),
          "web: the title is escaped");
    const std::string webmanifest = find(web, "web/manifest.webmanifest");
    check(contains(webmanifest, "\"short_name\": \"H\xC3\xA9llo W\xC3\xB6rld\","),
          "web: short_name is cut to 12 characters and trimmed");
    check(contains(webmanifest, "\"categories\": [\"games\", \"photo\", \"utilities\"]"),
          "web: categories map to manifest tokens");

    const std::vector<id::OutFile> android = id::emit_android(identity, icons, diagnostics);
    check(contains(find(android, "android/res/values/strings.xml"),
                   "<string name=\"app_name\">H\xC3\xA9llo W\xC3\xB6rld &amp; Co</string>"),
          "android: app_name string");
    check(contains(find(android, "android/AndroidManifest.xml"), "android:appCategory=\"game\""),
          "android: the first category maps to appCategory");
    check(contains(find(android, "android/identity.properties"), "versionCode=1002003"),
          "android: versionCode");

    const std::vector<id::OutFile> cpp = id::emit_cpp(identity);
    check(contains(cpp.at(0).bytes, "namespace hello_world::identity") &&
              contains(cpp.at(0).bytes, "kWindowTitle = \"H\xC3\xA9llo"),
          "cpp: the names header");
    check(contains(cpp.at(0).bytes,
                   "kDescription = \"A mosaic's demo, with \\\"quotes\\\" & a backslash \\\\.\""),
          "cpp: string literal escapes");
}

void test_degraded_and_limits() {
    const id::AppIdentity identity = fixture();
    // No PNGs at all (a build with no rasterizer): text files stay, icon files and references go.
    id::IconSet svg_only;
    svg_only.svg = fake_icons().svg;
    for (const id::Platform platform : id::kAllPlatforms) {
        std::vector<id::Diagnostic> diagnostics;
        const std::vector<id::OutFile> files =
            id::emit_platform(platform, identity, svg_only, diagnostics);
        const bool needs_icons = !id::required_sizes(platform).empty();
        const std::string where = std::string(id::to_string(platform)) + ": ";
        check(!id::has_errors(diagnostics), where + "a missing raster is a warning, not an error");
        check(needs_icons ? (diagnostics.size() == 1 &&
                             diagnostics.front().code == "TESSERA_APP_ICON_NO_RASTER")
                          : diagnostics.empty(),
              where + "one warning names the cause, only where icons are needed");
        for (const id::OutFile& file : files) {
            check(!file.path.ends_with(".png") && !file.path.ends_with(".ico") &&
                      !file.path.ends_with(".icns"),
                  file.path + ": no binary icon without pixels");
            check(!contains(file.bytes, "app.ico"), file.path + ": no reference to a missing ico");
        }
    }
    std::vector<id::Diagnostic> diagnostics;
    const std::vector<id::OutFile> web =
        id::emit_platform(id::Platform::Web, identity, svg_only, diagnostics);
    bool has_favicon_svg = false;
    for (const id::OutFile& file : web) {
        has_favicon_svg = has_favicon_svg || file.path == "web/favicon.svg";
    }
    check(has_favicon_svg, "web: the svg favicon needs no rasterizer");

    id::AppIdentity big = identity;
    big.version = id::Version{1, 1000, 0, "1.1000.0"};
    diagnostics.clear();
    check(id::emit_android(big, fake_icons(), diagnostics).empty() && id::has_errors(diagnostics),
          "android: a MINOR above 999 cannot form a versionCode");
    diagnostics.clear();
    check(!id::emit_windows(big, fake_icons(), diagnostics).empty(),
          "windows: 1000 is a valid WORD");
    big.version = id::Version{70000, 0, 0, "70000.0.0"};
    diagnostics.clear();
    check(id::emit_windows(big, fake_icons(), diagnostics).empty() && id::has_errors(diagnostics),
          "windows: a component above 65535 is refused");
    id::Platform platform = id::Platform::Cpp;
    check(id::platform_from_string("macos", platform) && platform == id::Platform::MacOS &&
              !id::platform_from_string("ios", platform),
          "platform names");
}

} // namespace

int run_emit_tests(const std::filesystem::path& /*work*/, bool update) {
    test_ico();
    test_icns();
    test_text_contents();
    test_degraded_and_limits();
    emit_all_goldens(update);
    return identity_test::g_failures;
}
