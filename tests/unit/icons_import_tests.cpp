// SPDX-License-Identifier: MIT
//
// End-to-end contract for `tessera icons add` (ADR-047 item 8): the pinned fixture sets are the
// only input (no network), referenced icons become deterministic vector assets, unreferenced icons
// are tree-shaken, attribution is generated, and two runs produce byte-identical output that
// matches the checked-in golden. The license/subset gate contract is covered by
// icons_gate_tests.cpp.

#include "icon_glyphs.hpp"
#include "icon_import.hpp"
#include "icon_set.hpp"
#include "icons_test_support.hpp"
#include "tessera/testing/err_stream.hpp"

#include <algorithm>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace fs = std::filesystem;
namespace icons = tessera::icons;
using namespace tessera::icons::test_support;

// The golden comparison runs in both directions: every generated file must match the checked-in
// bytes, and neither tree may hold a file the other does not.
[[nodiscard]] bool matches_golden(const icons::ImportResult& result, const fs::path& out_dir,
                                  const fs::path& golden_dir) {
    bool ok = true;
    for (const icons::EmittedFile& file : result.files) {
        const std::optional<std::string> text = read_text(golden_dir / file.path);
        if (!text) {
            ok = expect(false, "golden is missing " + file.path) && ok;
            continue;
        }
        if (*text != file.bytes) {
            ok = expect(false, "golden differs at " + file.path) && ok;
        }
    }
    std::vector<std::string> expected;
    for (const icons::EmittedFile& file : result.files) {
        expected.push_back(file.path);
    }
    std::sort(expected.begin(), expected.end());
    ok =
        expect(list_files(golden_dir) == expected, "golden directory has extra or missing files") &&
        ok;
    ok = expect(list_files(out_dir) == expected, "written output has extra or missing files") && ok;
    return ok;
}

// Shapes become path data in the glyph table, root presentation attributes are inherited, and an
// icon the table cannot carry (a group, a malformed shape) stays absent.
bool glyph_shape_contract() {
    const auto make = [](const std::string& name, const std::string& svg) {
        icons::ImportResult result;
        result.icons.push_back({"t", name, "icons/t/" + name + ".svg", 24, 24, false});
        result.files.push_back({"icons/t/" + name + ".svg", svg});
        return icons::build_icon_glyphs_tsx(result);
    };
    const std::string root =
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" "
        "viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"currentColor\" stroke-width=\"2\" "
        "stroke-linecap=\"round\" stroke-linejoin=\"round\">";
    bool ok = true;
    const std::string circle = make("c", root + "<circle cx=\"12\" cy=\"12\" r=\"5\"/></svg>");
    ok = expect(contains(circle, "d=\"M7 12 a5 5 0 1 0 10 0 a5 5 0 1 0 -10 0 z\""),
                "a circle becomes two arcs") &&
         ok;
    ok = expect(contains(circle, "strokeLinecap=\"round\"") &&
                    contains(circle, "strokeLinejoin=\"round\"") &&
                    contains(circle, "stroke=\"currentColor\""),
                "root presentation attributes are inherited by the shape") &&
         ok;
    const std::string rect = make("r", root + "<rect x=\"2\" y=\"3\" width=\"10\" height=\"8\" "
                                              "rx=\"2\" fill-rule=\"evenodd\"/></svg>");
    ok = expect(contains(rect,
                         "d=\"M4 3 h6 a2 2 0 0 1 2 2 v4 a2 2 0 0 1 -2 2 h-6 a2 2 0 0 1 -2 -2 v-4 "
                         "a2 2 0 0 1 2 -2 z\""),
                "a rounded rect becomes four lines and four arcs") &&
         ok;
    ok = expect(contains(rect, "fillRule=\"evenodd\""), "fill-rule reaches the Path") && ok;
    const std::string plain = make("p", root + "<rect width=\"4\" height=\"6\"/></svg>");
    ok = expect(contains(plain, "d=\"M0 0 h4 v6 h-4 z\""), "a square rect is a closed box") && ok;
    const std::string lines = make(
        "l", root + "<line x1=\"1\" y1=\"2\" x2=\"3\" y2=\"4\"/>"
                    "<polyline points=\"0,0 4,4 8,0\"/><polygon points=\"0 0 4 0 4 4\"/></svg>");
    ok = expect(contains(lines, "d=\"M1 2 L3 4\"") && contains(lines, "d=\"M0 0 L4 4 L8 0\"") &&
                    contains(lines, "d=\"M0 0 L4 0 L4 4 z\""),
                "line, polyline and polygon become path data") &&
         ok;
    const std::string grouped =
        make("g", root + "<g fill=\"none\" stroke=\"currentColor\" stroke-width=\"2\" "
                         "stroke-linecap=\"round\"><circle cx=\"10\" cy=\"10\" r=\"7\"/>"
                         "<path d=\"M21 21l-6 -6\"/></g></svg>");
    ok = expect(contains(grouped, "d=\"M3 10 a7 7 0 1 0 14 0 a7 7 0 1 0 -14 0 z\"") &&
                    contains(grouped, "stroke=\"currentColor\"") &&
                    contains(grouped, "strokeLinecap=\"round\"") &&
                    contains(grouped, "name === \"t:g\""),
                "a group's presentation attributes are inherited by its shapes") &&
         ok;
    const std::string nested_group =
        make("n", root + "<g stroke-width=\"3\"><g fill=\"none\" stroke-linecap=\"square\">"
                         "<path d=\"M0 0h4v4h-4z\"/></g></g></svg>");
    ok = expect(contains(nested_group, "fill=\"none\"") &&
                    contains(nested_group, "strokeWidth={3}") &&
                    contains(nested_group, "strokeLinecap=\"square\""),
                "nested groups inherit their enclosing group") &&
         ok;
    for (const char* bad :
         {"<circle cx=\"1\" r=\"0\"/>", "<circle cx=\"1%\" cy=\"1\" r=\"1\"/>",
          "<polyline points=\"1 2 3\"/>", "<path d=\"M0 0\" stroke-linecap=\"flat\"/>",
          "<g transform=\"translate(2 2)\"><path d=\"M0 0h20v20h-20z\"/></g>",
          "<path transform=\"scale(2)\" d=\"M0 0h4v4h-4z\"/>", "<g><path d=\"M0 0h4v4h-4z\"/>"}) {
        const std::string text = make("b", root + bad + "</svg>");
        ok = expect(!contains(text, "name === \"t:b\"") && contains(text, "//   t:b"),
                    std::string("an unrepresentable icon stays absent: ") + bad) &&
             ok;
    }
    return ok;
}

} // namespace

int main() {
    bool ok = glyph_shape_contract();
    const fs::path golden_root = TESSERA_ICONS_GOLDEN_DIR;
    const fs::path out_a = fs::temp_directory_path() / "tessera_icons_out_a";
    const fs::path out_b = fs::temp_directory_path() / "tessera_icons_out_b";
    const fs::path out_mono = fs::temp_directory_path() / "tessera_icons_mono";
    std::error_code error;
    fs::remove_all(out_a, error);
    fs::remove_all(out_b, error);
    fs::remove_all(out_mono, error);

    // Six references across the three pinned real sets (one is mdi's alias of home); each set also
    // contains unreferenced icons.
    std::vector<std::string> references{"tabler:home", "tabler:search",
                                        "mdi:account", "mdi:home",
                                        "mdi:house",   "streamline-cyber-color:account"};
    const auto basic = icons::import_icons(fixture_request(references));
    ok = expect(basic.has_value(), "the basic import failed") && ok;
    if (!basic) {
        tessera::testing::err() << "icons_import: " << basic.error() << "\n";
        return 1;
    }

    // Tree-shaking: only the referenced icons, plus the alias, are emitted.
    ok = expect(basic->icons.size() == 6, "expected exactly 6 tree-shaken icons") && ok;
    ok = expect(find_file(*basic, "icons/tabler/settings.svg") == nullptr,
                "an unreferenced icon was emitted") &&
         ok;
    ok = expect(find_file(*basic, "icons/mdi/account-plus.svg") == nullptr,
                "an unreferenced icon was emitted") &&
         ok;
    const auto tabler = icons::load_icon_set(TESSERA_ICONS_FIXTURE_DIR, "tabler");
    ok = expect(tabler.has_value() && tabler->find("home") != nullptr &&
                    tabler->find("search") != nullptr && tabler->find("settings") != nullptr &&
                    tabler->find("house") == nullptr,
                "the pinned tabler set is the real package (home, search, settings; no house)") &&
         ok;
    const auto mdi = icons::load_icon_set(TESSERA_ICONS_FIXTURE_DIR, "mdi");
    ok = expect(mdi.has_value() && mdi->find("account") != nullptr &&
                    mdi->find("house") != nullptr && mdi->find("adb") == nullptr,
                "the pinned mdi set skips aliases of hidden icons") &&
         ok;
    ok =
        expect(find_file(*basic, "icons/tabler/home.svg") != nullptr, "home was not emitted") && ok;
    ok = expect(find_file(*basic, "icons/mdi/house.svg") != nullptr, "the alias was not emitted") &&
         ok;
    if (const icons::EmittedFile* home = find_file(*basic, "icons/mdi/home.svg"); home != nullptr) {
        if (const icons::EmittedFile* house = find_file(*basic, "icons/mdi/house.svg");
            house != nullptr) {
            ok =
                expect(home->bytes == house->bytes, "the alias body differs from its parent") && ok;
        }
    }

    // The vector asset is the engine's static-icon form: an SVG document with a viewBox and the
    // original body, which load_svg() decodes into PathShape geometry.
    const icons::EmittedFile* home = find_file(*basic, "icons/tabler/home.svg");
    ok = expect(home != nullptr &&
                    contains(home->bytes, "<svg xmlns=\"http://www.w3.org/2000/svg\""),
                "the vector asset is not a standalone SVG") &&
         ok;
    ok = expect(home != nullptr && contains(home->bytes, "viewBox=\"0 0 24 24\""),
                "the vector asset lost its viewBox") &&
         ok;
    ok = expect(home != nullptr && contains(home->bytes, "stroke=\"currentColor\""),
                "currentColor must survive so the paint pass can tint it") &&
         ok;
    ok = expect(home != nullptr && home->bytes.back() == '\n',
                "generated files end with a newline") &&
         ok;

    // The manifest is what tessera_embed_assets consumes; the header maps name -> asset.
    const icons::EmittedFile* manifest = find_file(*basic, "icons.manifest");
    ok = expect(manifest != nullptr &&
                    contains(manifest->bytes, "icons/tabler/home.svg = icons/tabler/home.svg"),
                "the embed manifest is missing an asset") &&
         ok;
    const icons::EmittedFile* header = find_file(*basic, "icons.g.hpp");
    ok = expect(header != nullptr &&
                    contains(header->bytes,
                             "{\"tabler:home\", \"icons/tabler/home.svg\", 24, 24, false}"),
                "the generated header is missing an icon entry") &&
         ok;

    // Attribution: every set, its license, the copyright holder and the CC-BY requirement.
    const icons::EmittedFile* attribution = find_file(*basic, "ICON_LICENSES.txt");
    ok = expect(attribution != nullptr, "attribution was not generated") && ok;
    if (attribution != nullptr) {
        ok = expect(contains(attribution->bytes, "tabler (Tabler Icons)") &&
                        contains(attribution->bytes, "mdi (Material Design Icons)") &&
                        contains(attribution->bytes, "streamline-cyber-color (Cyber color icons)"),
                    "attribution is missing a set") &&
             ok;
        ok = expect(contains(attribution->bytes, "License: MIT") &&
                        contains(attribution->bytes, "License: Apache-2.0") &&
                        contains(attribution->bytes, "License: CC-BY-4.0"),
                    "attribution is missing a license") &&
             ok;
        ok = expect(contains(attribution->bytes, "Copyright: Paweł Kuna") &&
                        contains(attribution->bytes, "Copyright: Pictogrammers"),
                    "attribution is missing the copyright holder") &&
             ok;
        ok = expect(contains(attribution->bytes,
                             "Attribution required: icons by Streamline under CC-BY-4.0"),
                    "attribution is missing the CC-BY requirement") &&
             ok;
        ok = expect(contains(attribution->bytes, "Icons: home, search") &&
                        contains(attribution->bytes, "Icons: account, home, house"),
                    "attribution is missing the imported icon names") &&
             ok;
    }

    // Determinism: a second run produces identical bytes, both match the checked-in golden, and the
    // written tree checks against itself.
    const auto written_a = icons::write_files(out_a.string(), basic->files);
    ok = expect(written_a.has_value(), "writing the first run failed") && ok;
    const auto again = icons::import_icons(fixture_request(references));
    ok = expect(again.has_value(), "the second import failed") && ok;
    if (again) {
        ok = expect(again->files.size() == basic->files.size(),
                    "the two runs emitted a different number of files") &&
             ok;
        for (std::size_t i = 0; i < basic->files.size() && i < again->files.size(); ++i) {
            ok = expect(basic->files[i].path == again->files[i].path,
                        "the two runs disagree on the file order") &&
                 ok;
            ok = expect(basic->files[i].bytes == again->files[i].bytes,
                        "the two runs disagree on " + basic->files[i].path) &&
                 ok;
        }
        const auto written_b = icons::write_files(out_b.string(), again->files);
        ok = expect(written_b.has_value(), "writing the second run failed") && ok;
        ok = expect(list_files(out_a) == list_files(out_b), "the two runs wrote different files") &&
             ok;
    }
    ok = expect(icons::check_files(out_a.string(), basic->files).has_value(),
                "the written output does not check against itself") &&
         ok;
    ok = matches_golden(*basic, out_a, golden_root / "basic") && ok;

    // Monochrome replaces the palette with currentColor; without the flag the palette is preserved.
    const std::string palette_icon = "streamline-cyber-color:account";
    icons::ImportRequest monochrome = fixture_request({palette_icon});
    monochrome.monochrome = true;
    const auto monochrome_result = icons::import_icons(monochrome);
    ok = expect(monochrome_result.has_value(), "the monochrome import failed") && ok;
    if (monochrome_result) {
        const icons::EmittedFile* chart =
            find_file(*monochrome_result, "icons/streamline-cyber-color/account.svg");
        ok = expect(chart != nullptr && !contains(chart->bytes, "#bbd8ff") &&
                        !contains(chart->bytes, "#092f63"),
                    "monochrome did not replace the palette") &&
             ok;
        ok = expect(chart != nullptr && contains(chart->bytes, "fill=\"currentColor\""),
                    "monochrome did not paint with currentColor") &&
             ok;
        const auto wrote = icons::write_files(out_mono.string(), monochrome_result->files);
        ok = expect(wrote.has_value(), "writing the monochrome run failed") && ok;
        ok = matches_golden(*monochrome_result, out_mono, golden_root / "monochrome") && ok;
    }
    const auto palette = icons::import_icons(fixture_request({palette_icon}));
    ok = expect(palette.has_value(), "the palette import failed") && ok;
    if (palette) {
        const icons::EmittedFile* chart =
            find_file(*palette, "icons/streamline-cyber-color/account.svg");
        ok = expect(chart != nullptr && contains(chart->bytes, "#bbd8ff") &&
                        contains(chart->bytes, "#092f63"),
                    "the palette must be preserved without --monochrome") &&
             ok;
    }

    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "icons_import: ok\n";
    return 0;
}
