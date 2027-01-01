// SPDX-License-Identifier: MIT

// `app::add_font_packs`: an app names the manifests of its packs and every face of each becomes a
// font path, in order (docs/specs/theme-versions-v1.md section 5).

#include "tessera/app/font_packs.hpp"
#include "tessera/ui/text/font_face.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

namespace {

int failures = 0;

void check(bool condition, const std::string& what) {
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", what.c_str());
        ++failures;
    }
}

struct Options {
    std::string font_path;
    std::vector<std::string> extra_font_paths;
};

// A second pack, made of one face of the shipped one, beside a manifest of its own.
std::string write_display_pack(const std::filesystem::path& root) {
    std::filesystem::create_directories(root / "fonts");
    std::filesystem::copy_file(
        std::filesystem::path(TESSERA_FONT_PACK_DIR) / "fonts/IBMPlexMono-Bold.ttf",
        root / "fonts/Display.ttf", std::filesystem::copy_options::overwrite_existing);
    std::ofstream(root / "font-pack.json")
        << R"({"schemaVersion":1,"id":"display","version":"1.0.0","fonts":[)"
        << R"({"file":"fonts/Display.ttf","family":"IBM Plex Mono","weight":700,)"
        << R"("style":"normal","bytes":1,"sha256":")" << std::string(64, 'a') << R"("}]})";
    return (root / "font-pack.json").generic_string();
}

void test_two_packs_load_every_face(const std::filesystem::path& root) {
    const std::vector<std::string> manifests = {
        std::string(TESSERA_FONT_PACK_DIR) + "/font-pack.json", write_display_pack(root)};
    Options options;
    const auto added = tessera::app::add_font_packs(options, manifests);
    check(added.has_value(), "two packs are added");
    check(options.font_path.ends_with("fonts/IBMPlexSans-Regular.ttf"),
          "the first face of the first pack is the default");
    check(options.extra_font_paths.size() == 5, "every other face of both packs follows");
    check(!options.extra_font_paths.empty() &&
              options.extra_font_paths.back().ends_with("fonts/Display.ttf"),
          "the second pack's faces come last");
    std::vector<std::string> paths = options.extra_font_paths;
    paths.push_back(options.font_path);
    for (const std::string& path : paths) {
        check(tessera::ui::text::FontFace::load_from_file(path).has_value(), "loads " + path);
    }
}

void test_an_app_font_stays_the_default() {
    const std::vector<std::string> manifests = {std::string(TESSERA_FONT_PACK_DIR) +
                                                "/font-pack.json"};
    Options options{"app.ttf", {}};
    check(tessera::app::add_font_packs(options, manifests).has_value(), "the pack is added");
    check(options.font_path == "app.ttf" && options.extra_font_paths.size() == 5,
          "the app's own font stays first");
}

void test_errors_leave_the_options_alone(const std::filesystem::path& root) {
    const std::string bad = (root / "bad.json").generic_string();
    std::ofstream(bad) << "{}";
    const std::string huge = (root / "huge.json").generic_string();
    std::ofstream(huge) << std::string(tessera::app::kMaxFontPackManifestBytes + 1, ' ');
    for (const std::string& manifest : {bad, huge, (root / "missing.json").generic_string()}) {
        const std::vector<std::string> manifests = {
            std::string(TESSERA_FONT_PACK_DIR) + "/font-pack.json", manifest};
        Options options;
        const auto added = tessera::app::add_font_packs(options, manifests);
        check(!added && added.error().code == tessera::ui::style::FontPackErrorCode::Manifest &&
                  added.error().message.find(manifest) != std::string::npos,
              "a manifest error names " + manifest);
        check(options.font_path.empty() && options.extra_font_paths.empty(),
              "nothing is added after an error");
    }
}

} // namespace

int main() {
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "tessera_font_pack_load_tests";
    std::filesystem::create_directories(root);
    test_two_packs_load_every_face(root);
    test_an_app_font_stays_the_default();
    test_errors_leave_the_options_alone(root);
    std::error_code ignored;
    std::filesystem::remove_all(root, ignored);
    return failures == 0 ? 0 : 1;
}
