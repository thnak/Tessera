// SPDX-License-Identifier: MIT

// Two contracts between the files of packages/tessera-ui that no single component test can see,
// because each test reads one component:
//
//  - every sheet lands in one `tessera-ui` layer, so a class that two sheets both style is one
//    component restyling another (OverflowList and Outline shared `tol`, TwoPane and TimePicker
//    `ttp`, BannerCalendar and Breadcrumb `tbc`);
//  - an icon a component draws itself must be in the shipped set: `Icon` draws nothing for an
//    unknown name, so the control would show an empty box in every app.

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#ifndef TESSERA_UI_PACKAGE_DIR
#error "TESSERA_UI_PACKAGE_DIR must be defined by the build"
#endif

namespace {

namespace fs = std::filesystem;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "FAIL " << message << "\n";
        ++failures;
    }
}

std::string read(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::vector<fs::path> files_with(std::string_view extension) {
    std::vector<fs::path> files;
    for (const auto& entry : fs::directory_iterator(TESSERA_UI_PACKAGE_DIR)) {
        if (entry.path().extension() == extension) {
            files.push_back(entry.path());
        }
    }
    std::ranges::sort(files);
    return files;
}

std::string without_comments(std::string text) {
    for (std::size_t at = text.find("/*"); at != std::string::npos; at = text.find("/*", at)) {
        const std::size_t end = text.find("*/", at + 2);
        text.erase(at, end == std::string::npos ? std::string::npos : end + 2 - at);
    }
    return text;
}

bool is_name_char(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '-' || c == '_';
}

// The classes a sheet styles on their own: the selectors that are one class and nothing else.
// A compound selector (`.tth-lg .tskl`) legitimately reaches into another component.
std::set<std::string> own_classes(const std::string& css) {
    std::set<std::string> classes;
    std::string selector;
    const auto flush = [&] {
        const auto begin =
            std::ranges::find_if(selector, [](unsigned char c) { return std::isspace(c) == 0; });
        std::string word(begin, selector.end());
        while (!word.empty() && std::isspace(static_cast<unsigned char>(word.back())) != 0) {
            word.pop_back();
        }
        if (word.size() > 1 && word.front() == '.' &&
            std::all_of(word.begin() + 1, word.end(), is_name_char)) {
            classes.insert(word.substr(1));
        }
        selector.clear();
    };
    for (const char c : css) {
        if (c == '{' || c == ',') {
            flush();
        } else if (c == '}' || c == ';') {
            selector.clear();
        } else {
            selector += c;
        }
    }
    return classes;
}

void test_no_class_is_styled_by_two_sheets() {
    std::map<std::string, std::string> owner;
    for (const fs::path& path : files_with(".css")) {
        const std::string sheet = path.filename().string();
        for (const std::string& name : own_classes(without_comments(read(path)))) {
            const auto [found, inserted] = owner.emplace(name, sheet);
            check(inserted, "." + name + " is styled by both " + found->second + " and " + sheet);
        }
    }
    check(owner.contains("tol") && owner.at("tol") == "outline.css",
          "the scan sees Outline's root");
    check(owner.contains("tofl") && owner.at("tofl") == "overflow-list.css",
          "the scan sees OverflowList's root");
}

void test_component_icons_ship_with_the_library() {
    const std::string glyphs = read(fs::path(TESSERA_UI_PACKAGE_DIR) / "icons" / "IconGlyph.tsx");
    std::size_t used = 0;
    for (const fs::path& path : files_with(".tsx")) {
        const std::string text = read(path);
        for (const std::string_view key : {"<Icon name=\"", " icon=\""}) {
            for (std::size_t at = text.find(key); at != std::string::npos;
                 at = text.find(key, at + 1)) {
                const std::size_t begin = at + key.size();
                const std::string name = text.substr(begin, text.find('"', begin) - begin);
                ++used;
                check(glyphs.contains("name === \"" + name + "\""),
                      path.filename().string() + " draws `" + name +
                          "`, which packages/tessera-ui/icons.references does not ship");
            }
        }
    }
    check(used >= 7, "the scan sees the icons components draw themselves");
}

} // namespace

int main() {
    test_no_class_is_styled_by_two_sheets();
    test_component_icons_ship_with_the_library();
    if (failures != 0) {
        std::cerr << "library_sheet_contract: " << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "library_sheet_contract: ok\n";
    return 0;
}
