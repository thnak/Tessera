// SPDX-License-Identifier: MIT

// The app identity rules, the tessera.json reader and the icon file checks (tools/identity,
// docs/specs/app-identity-v1.md). No rasterizer: the container and text emitters are in
// identity_emit_tests.cpp.

#include "app_identity.hpp"
#include "app_identity_emit.hpp"
#include "icon_probe.hpp"
#include "identity_test_support.hpp"
#include "tessera/harness/json_parse.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace fs = std::filesystem;
namespace id = tessera::identity;
using identity_test::check;
using identity_test::contains;

int run_emit_tests(const fs::path& work, bool update);

namespace {

id::ParseResult parse(std::string_view json) {
    auto document = tessera::harness::parse_json(json);
    check(document.has_value(), "fixture is valid JSON: " + std::string(json));
    if (!document) {
        return {};
    }
    return id::read_app_identity(*document);
}

bool has_code(const id::ParseResult& result, std::string_view code, std::string_view field = {}) {
    return std::any_of(result.diagnostics.begin(), result.diagnostics.end(),
                       [&](const id::Diagnostic& d) {
                           return d.code == code && (field.empty() || d.field == field);
                       });
}

std::string app_with(std::string_view extra) {
    return R"({"schemaVersion":2,"app":{"name":"hello-world","version":"1.2.3","entry":"ui/App.tsx",)"
           R"("namespace":"hello_world",)" +
           std::string(extra) + R"("targets":["windows"],"renderer":"vulkan"}})";
}

void test_app_id() {
    for (const char* good : {"com.example.app", "a.b", "org.my_org.app2", "io.github.user.tool"}) {
        check(id::is_valid_app_id(good), std::string("valid id: ") + good);
    }
    for (const char* bad :
         {"app", "", "Com.example.app", "com.exa-mple.app", "com..app", "com.1x.app",
          "com.example.class", ".com.app", "com.app.", "com.é.app"}) {
        std::string why;
        check(!id::is_valid_app_id(bad, &why) && !why.empty(), std::string("invalid id: ") + bad);
    }
    check(!id::is_valid_app_id("a." + std::string(160, 'b')),
          "an id over 155 characters is invalid");
    std::string why;
    check(!id::is_valid_app_id("com.example.class", &why) && contains(why, "Java keyword"),
          "the keyword rule names itself");
}

void test_defaults_and_text_rules() {
    check(id::default_display_name("hello-world") == "Hello World", "title-cased name");
    check(id::default_display_name("notes") == "Notes", "one word");
    check(id::default_display_name("x1-y2-z") == "X1 Y2 Z", "digits stay, each word capitalised");
    check(id::default_app_id("hello_world") == "com.example.hello_world", "placeholder id");
    check(id::is_valid_app_id(id::default_app_id("a")), "the placeholder id is valid");
    check(id::code_point_count("H\xC3\xA9llo") == 5, "code points, not bytes");
    check(id::has_control_character("a\nb") && !id::has_control_character("a b"), "control chars");

    id::Version v;
    check(id::parse_semver("1.2.3", v) && v.major == 1 && v.minor == 2 && v.patch == 3, "semver");
    check(id::parse_semver("10.0.7-beta.1+build5", v) && v.text == "10.0.7-beta.1+build5",
          "pre-release and build metadata");
    for (const char* bad : {"1.2", "01.2.3", "1.2.3-", "1.2.3x", "a.b.c", "", "1.2.3.4"}) {
        check(!id::parse_semver(bad, v), std::string("not semver: ") + bad);
    }
    check(id::find_category("Game") != nullptr && id::find_category("Game")->web == "games" &&
              id::find_category("Game")->android == "game",
          "category mapping");
    check(id::find_category("game") == nullptr, "category names are case-sensitive");
    check(contains(id::category_names(), "Utility"), "category list");
    check(id::truncate_code_points("H\xC3\xA9llo W\xC3\xB6rld Extra", 12) ==
              "H\xC3\xA9llo W\xC3\xB6rld ",
          "truncation counts code points and never splits one");
    check(id::xml_escape("a&b<c>\"d'") == "a&amp;b&lt;c&gt;&quot;d&apos;", "xml escape");
    check(id::rc_escape("a\"b\\c") == "a\"\"b\\\\c", "rc escape");
    check(id::json_escape("a\"b\\c\n") == "a\\\"b\\\\c\\u000a", "json escape");
    check(id::cpp_escape("a\"b\\c") == "a\\\"b\\\\c", "cpp escape");
    check(id::desktop_escape("a\\b\n") == "a\\\\b\\n", "desktop escape");
}

void test_defaults_from_config() {
    const id::ParseResult result = parse(app_with(""));
    check(result.ok(), "a minimal app table is valid");
    const id::AppIdentity& identity = result.identity;
    check(identity.display_name == "Hello World" && identity.display_name_defaulted,
          "displayName defaults to the title-cased name");
    check(identity.window_title == "Hello World", "window.title defaults to displayName");
    check(identity.id == "com.example.hello_world" && identity.id_defaulted, "placeholder id");
    check(has_code(result, "TESSERA_APP_ID_DEFAULTED", "app.id"), "the placeholder id warns");
    check(identity.categories == std::vector<std::string>{"Utility"}, "default category");
    check(identity.icon.is_default(), "no icon names the default mark");
    check(identity.publisher.empty() && identity.description.empty(), "optional text is empty");
    check(identity.version.major == 1 && identity.version.minor == 2, "version parsed");
}

void test_explicit_fields() {
    const id::ParseResult result = parse(app_with(
        R"("displayName":"H\u00e9llo W\u00f6rld","id":"com.acme.hello","publisher":"Acme Labs",)"
        R"("description":"A demo.","categories":["Game","Graphics"],"icon":"assets/icon.svg",)"));
    check(result.ok() && result.diagnostics.empty(), "an explicit identity has no diagnostics");
    const id::AppIdentity& identity = result.identity;
    check(identity.display_name == "H\xC3\xA9llo W\xC3\xB6rld", "accents and spaces are kept");
    check(identity.window_title == identity.display_name, "window.title follows displayName");
    check(identity.id == "com.acme.hello" && !identity.id_defaulted, "id");
    check(identity.publisher == "Acme Labs" && identity.description == "A demo.", "text fields");
    check(identity.categories == std::vector<std::string>{"Game", "Graphics"}, "categories");
    check(identity.icon.svg == "assets/icon.svg", "icon path");

    const id::ParseResult titled = parse(
        R"({"app":{"name":"a","version":"1.0.0","namespace":"a","id":"com.a.b","displayName":"Shown"},)"
        R"("window":{"title":"Window text"}})");
    check(titled.ok() && titled.identity.window_title == "Window text" &&
              titled.identity.display_name == "Shown",
          "an explicit window.title wins over displayName");
}

void test_field_errors() {
    check(has_code(parse(app_with(R"("title":"x",)")), "TESSERA_APP_UNKNOWN_FIELD", "app.title"),
          "an unknown app field is an error");
    check(has_code(parse(app_with(R"("id":"nodots",)")), "TESSERA_APP_ID_INVALID", "app.id"),
          "bad id");
    check(has_code(parse(app_with(R"("id":5,)")), "TESSERA_APP_ID_INVALID", "app.id"), "id type");
    check(has_code(parse(app_with(R"("displayName":"",)")), "TESSERA_APP_DISPLAY_NAME_INVALID"),
          "empty displayName");
    check(has_code(parse(app_with(R"("displayName":"a\nb",)")), "TESSERA_APP_DISPLAY_NAME_INVALID"),
          "line break in displayName");
    check(
        has_code(parse(app_with(R"("displayName":" lead",)")), "TESSERA_APP_DISPLAY_NAME_INVALID"),
        "leading space");
    check(has_code(parse(app_with(R"("displayName":")" + std::string(65, 'x') + R"(",)")),
                   "TESSERA_APP_DISPLAY_NAME_INVALID"),
          "65 characters is too long");
    check(parse(app_with(R"("displayName":")" + std::string(64, 'x') + R"(",)")).ok(),
          "64 characters is the limit");
    check(has_code(parse(app_with(R"("description":")" + std::string(201, 'x') + R"(",)")),
                   "TESSERA_APP_DESCRIPTION_INVALID"),
          "description limit");
    check(has_code(parse(app_with(R"("publisher":"a\tb",)")), "TESSERA_APP_PUBLISHER_INVALID"),
          "publisher control character");
    check(has_code(parse(app_with(R"("categories":["Games"],)")), "TESSERA_APP_CATEGORY_UNKNOWN"),
          "unknown category");
    check(has_code(parse(app_with(R"("categories":["Game","Game"],)")),
                   "TESSERA_APP_CATEGORY_DUPLICATE"),
          "duplicate category");
    check(has_code(parse(app_with(R"("categories":["Game","Office","Audio","Video"],)")),
                   "TESSERA_APP_CATEGORY_UNKNOWN"),
          "four categories");
    check(has_code(parse(app_with(R"("categories":[],)")), "TESSERA_APP_CATEGORY_UNKNOWN"),
          "no categories");
    check(has_code(parse(R"({"app":{"name":"a","namespace":"a","version":"1.x"}})"),
                   "TESSERA_APP_VERSION_INVALID", "app.version"),
          "bad version");
    check(
        has_code(parse(R"({"app":{"version":"1.0.0"}})"), "TESSERA_APP_FIELD_MISSING", "app.name"),
        "missing name");
    check(has_code(parse(R"({})"), "TESSERA_APP_MISSING"), "missing app table");
    check(
        has_code(
            parse(
                R"({"app":{"name":"a","namespace":"a","version":"1.0.0"},"window":{"title":""}})"),
            "TESSERA_APP_WINDOW_TITLE_INVALID"),
        "empty window title");
}

void test_icon_fields() {
    const auto icon = [](std::string_view value) {
        return parse(app_with(R"("icon":)" + std::string(value) + ","));
    };
    check(icon(R"("assets/icon.svg")").ok(), "icon as a string");
    check(icon(R"({"svg":"a/i.svg","raster":{"16":"a/16.png","256":"a/256.png"}})").ok(),
          "icon object");
    const id::ParseResult rasters =
        icon(R"({"svg":"i.svg","raster":{"256":"b.png","16":"a.png"}})");
    check(rasters.identity.icon.raster.size() == 2 && rasters.identity.icon.raster[0].size == 16,
          "overrides are sorted by size");
    for (const char* bad :
         {R"("assets/icon.png")", R"("/abs/icon.svg")", R"("C:/icon.svg")", R"("..\/icon.svg")",
          R"("a/../../icon.svg")", R"("a\\icon.svg")", R"("")", R"("./icon.svg")", R"(7)"}) {
        check(has_code(icon(bad), "TESSERA_APP_ICON_PATH"), std::string("bad icon path: ") + bad);
    }
    check(has_code(icon(R"({"svg":"i.svg","raster":{"20":"a.png"}})"), "TESSERA_APP_ICON_SIZE_KEY",
                   "app.icon.raster.20"),
          "a size that is not in the table");
    check(
        has_code(icon(R"({"svg":"i.svg","raster":{"big":"a.png"}})"), "TESSERA_APP_ICON_SIZE_KEY"),
        "a size that is not a number");
    check(has_code(icon(R"({"svg":"i.svg","raster":{"16":"a.svg"}})"), "TESSERA_APP_ICON_PATH"),
          "a raster override must be a png");
    check(has_code(icon(R"({"raster":{"16":"a.png"}})"), "TESSERA_APP_ICON_PATH"),
          "raster overrides need the svg master");
    check(has_code(icon(R"({"svg":"i.svg","other":1})"), "TESSERA_APP_UNKNOWN_FIELD",
                   "app.icon.other"),
          "an unknown icon member");
}

std::string png_header(std::uint32_t width, std::uint32_t height) {
    std::string bytes("\x89PNG\r\n\x1a\n", 8);
    const auto be32 = [&](std::uint32_t value) {
        for (int shift = 24; shift >= 0; shift -= 8) {
            bytes.push_back(static_cast<char>((value >> shift) & 0xFFU));
        }
    };
    be32(13);
    bytes += "IHDR";
    be32(width);
    be32(height);
    bytes += std::string("\x08\x06\x00\x00\x00", 5);
    be32(0);
    return bytes;
}

void test_icon_files(const fs::path& work) {
    const fs::path root = identity_test::fresh_dir(work / "icon-files");
    identity_test::write_file(root / "ok.svg",
                              "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'/>");
    identity_test::write_file(root / "wide.svg", "<svg viewBox=\"0 0 64 48\"/>");
    identity_test::write_file(
        root / "sized.svg",
        "<!-- <svg width=\"1\" height=\"2\"> --><svg width=\"48px\" height=\"48\"/>");
    identity_test::write_file(root / "nosize.svg", "<svg/>");
    identity_test::write_file(root / "notsvg.svg", "hello");
    identity_test::write_file(root / "16.png", png_header(16, 16));
    identity_test::write_file(root / "wrong.png", png_header(32, 32));
    identity_test::write_file(root / "tall.png", png_header(16, 32));
    identity_test::write_file(root / "bad.png",
                              "not a png at all, but long enough to read a header");

    const auto run = [&](std::string_view icon) {
        id::ParseResult result = parse(app_with(R"("icon":)" + std::string(icon) + ","));
        check(result.ok(), "fixture parses: " + std::string(icon));
        id::check_icon_files(result.identity, root, result.diagnostics);
        return result;
    };
    check(run(R"("ok.svg")").ok(), "a square svg passes");
    check(run(R"("sized.svg")").ok(), "width/height in px, and a commented-out <svg>, pass");
    check(has_code(run(R"("wide.svg")"), "TESSERA_APP_ICON_ASPECT", "app.icon"),
          "a 64 x 48 svg is not square");
    check(has_code(run(R"("missing.svg")"), "TESSERA_APP_ICON_MISSING"), "a missing svg");
    check(has_code(run(R"("nosize.svg")"), "TESSERA_APP_ICON_DECODE"), "an svg without a size");
    check(has_code(run(R"("notsvg.svg")"), "TESSERA_APP_ICON_DECODE"), "a file that is not svg");
    check(run(R"({"svg":"ok.svg","raster":{"16":"16.png"}})").ok(), "a matching raster override");
    check(has_code(run(R"({"svg":"ok.svg","raster":{"16":"wrong.png"}})"),
                   "TESSERA_APP_ICON_RASTER_SIZE", "app.icon.raster.16"),
          "a 32 px png listed as 16");
    check(
        has_code(run(R"({"svg":"ok.svg","raster":{"16":"tall.png"}})"), "TESSERA_APP_ICON_ASPECT"),
        "a 16 x 32 png");
    check(has_code(run(R"({"svg":"ok.svg","raster":{"16":"bad.png"}})"), "TESSERA_APP_ICON_DECODE"),
          "a png override that is not a png");
    check(
        has_code(run(R"({"svg":"ok.svg","raster":{"16":"gone.png"}})"), "TESSERA_APP_ICON_MISSING"),
        "a missing raster override");

    check(id::probe_svg("<svg viewBox=\"0,0,24,24\"/>").ok, "comma separated viewBox");
    check(!id::probe_svg("<svg viewBox=\"0 0 24\"/>").ok, "a three number viewBox");
    check(!id::probe_svg("<svg width=\"2cm\" height=\"2cm\"/>").ok, "other units are refused");
    check(id::probe_svg("<svg width='3.5' height='3.5'/>").square(), "single quoted attributes");
}

} // namespace

int main(int argc, char** argv) {
    const fs::path work = argc > 1 ? fs::path(argv[1]) : fs::current_path() / "identity_core_work";
    const bool update = argc > 2 && std::string_view(argv[2]) == "--update-goldens";
    test_app_id();
    test_defaults_and_text_rules();
    test_defaults_from_config();
    test_explicit_fields();
    test_field_errors();
    test_icon_fields();
    test_icon_files(work);
    run_emit_tests(work, update);
    if (identity_test::g_failures != 0) {
        std::fprintf(stderr, "%d identity check(s) failed\n", identity_test::g_failures);
        return 1;
    }
    std::puts("identity_core: all checks passed");
    return 0;
}
