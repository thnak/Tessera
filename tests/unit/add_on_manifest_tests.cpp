// SPDX-License-Identifier: MIT
//
// The add-on fields of `tessera-package.json` (ADR-082 slice 1, docs/specs/add-on-manifest-v1.md):
// a valid manifest into the typed struct, and one case per `TESSERA_PACKAGE_*` code so a code
// cannot drift to another failure.

#include "add_on_manifest.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string>
#include <string_view>

namespace {

namespace cli = tessera::compiler::codegen::cli::internal;

int failures = 0;

void check(bool condition, std::string_view name) {
    if (!condition) {
        tessera::testing::err() << "FAIL " << name << "\n";
        ++failures;
    }
}

constexpr std::string_view kPath = "pkg/tessera-package.json";

constexpr std::string_view kFull = R"({
  "name": "acme.charts-extra",
  "version": "0.3.0",
  "homepage": "ignored at the top level",
  "requires": { "tessera": "^0.1.0", "extensionApi": "1.0.0" },
  "contributes": {
    "components": ["src/", "./extra/Chart.tsx"],
    "stylesheets": ["style/charts.css"],
    "elements": "ui/elements.json",
    "services": "ui/services.json",
    "shaders": "shaders/manifest.json",
    "assets": ["icons/"]
  },
  "native": { "sources": ["native/*.cpp"], "include": ["native/include"] },
  "capabilities": ["storage", "network"]
})";

// Parses `text` and returns the error code, or "" when it parsed.
std::string code_of(std::string_view text) {
    const auto parsed = cli::parse_add_on_manifest(text, kPath);
    return parsed ? std::string() : parsed.error().code;
}

std::string with_field(std::string_view field) {
    return std::string(R"({"name":"p","version":"1.0.0",)") + std::string(field) + "}";
}

std::string path_code(std::string_view path) {
    return code_of(with_field(R"("contributes":{"assets":[")" + std::string(path) + R"("]})"));
}

void a_full_manifest_round_trips() {
    const auto parsed = cli::parse_add_on_manifest(kFull, kPath);
    check(parsed.has_value(), "a full manifest parses");
    if (!parsed) {
        return;
    }
    check(parsed->is_add_on, "it is an add-on");
    check(parsed->name == "acme.charts-extra" && parsed->version == cli::SemVer{0, 3, 0},
          "name and version");
    check(parsed->requires_tessera && parsed->requires_tessera->caret &&
              parsed->requires_tessera->version == cli::SemVer{0, 1, 0},
          "requires.tessera is a caret range");
    check(parsed->requires_extension_api && !parsed->requires_extension_api->caret,
          "requires.extensionApi is exact");
    const cli::AddOnContributions& c = parsed->contributes;
    check(c.components.size() == 2 && c.components[0] == "src/" &&
              c.components[1] == "extra/Chart.tsx",
          "components keep a trailing slash and drop `./`");
    check(c.stylesheets == std::vector<std::string>{"style/charts.css"}, "stylesheets");
    check(c.elements == "ui/elements.json" && c.services == "ui/services.json" &&
              c.shaders == "shaders/manifest.json",
          "single-file kinds");
    check(c.assets == std::vector<std::string>{"icons/"}, "assets");
    check(parsed->native.sources == std::vector<std::string>{"native/*.cpp"} &&
              parsed->native.include == std::vector<std::string>{"native/include"},
          "reserved native field is read");
    check(parsed->capabilities == std::vector<std::string>{"storage", "network"},
          "reserved capabilities field is read");
}

void a_plain_package_is_not_an_add_on() {
    const auto parsed =
        cli::parse_add_on_manifest(R"({"name":"p","version":"1.2.3","extra":[1]})", kPath);
    check(parsed.has_value() && !parsed->is_add_on, "name and version only: a plain package");
    const auto empty = cli::parse_add_on_manifest(with_field(R"("contributes":{})"), kPath);
    check(empty.has_value() && empty->is_add_on, "an empty contributes is still an add-on");
}

void manifest_level_problems() {
    check(code_of("{") == "TESSERA_PACKAGE_MANIFEST", "not JSON");
    check(code_of("[]") == "TESSERA_PACKAGE_MANIFEST", "not an object");
    check(code_of(R"({"version":"1.0.0"})") == "TESSERA_PACKAGE_MANIFEST", "missing name");
    check(code_of(R"({"name":"p","version":"1.0"})") == "TESSERA_PACKAGE_MANIFEST", "bad version");
    check(code_of(R"({"name":"p","version":"1.0.0","contributes":{},"contributes":{}})") ==
              "TESSERA_PACKAGE_MANIFEST",
          "a duplicate JSON key is rejected by the decoder");
    const auto error = cli::parse_add_on_manifest("{", kPath);
    check(!error && error.error().message.starts_with("`pkg/tessera-package.json`: "),
          "a message starts with the manifest path");
}

void requires_problems() {
    check(code_of(with_field(R"("requires":"1.0.0")")) == "TESSERA_PACKAGE_REQUIRES",
          "requires must be an object");
    check(code_of(with_field(R"("requires":{"tesera":"1.0.0"})")) == "TESSERA_PACKAGE_REQUIRES",
          "an unknown requires key is a typo, not ignored");
    check(code_of(with_field(R"("requires":{"tessera":"~1.0.0"})")) == "TESSERA_PACKAGE_REQUIRES",
          "only X.Y.Z and ^X.Y.Z");
    check(code_of(with_field(R"("requires":{"tessera":1})")) == "TESSERA_PACKAGE_REQUIRES",
          "a range is a string");
    check(code_of(with_field(R"("requires":{"extensionApi":"^1.0.0"})")).empty(), "valid range");
}

void contribution_problems() {
    check(code_of(with_field(R"("contributes":{"componets":["src/"]})")) ==
              "TESSERA_PACKAGE_CONTRIBUTION_KIND",
          "an unknown contribution kind");
    check(code_of(with_field(R"("contributes":{"menus":[]})")) ==
              "TESSERA_PACKAGE_CONTRIBUTION_KIND",
          "reserved future kinds are not accepted yet");
    check(code_of(with_field(R"("contributes":[])")) == "TESSERA_PACKAGE_CONTRIBUTION_TYPE",
          "contributes is an object");
    check(code_of(with_field(R"("contributes":{"components":"src/"})")) ==
              "TESSERA_PACKAGE_CONTRIBUTION_TYPE",
          "a list kind needs an array");
    check(code_of(with_field(R"("contributes":{"components":[1]})")) ==
              "TESSERA_PACKAGE_CONTRIBUTION_TYPE",
          "an entry is a string");
    check(code_of(with_field(R"("contributes":{"services":["a.json"]})")) ==
              "TESSERA_PACKAGE_CONTRIBUTION_TYPE",
          "a single-file kind needs a string");
    check(code_of(with_field(R"("contributes":{"stylesheets":["a.css","a.css"]})")) ==
              "TESSERA_PACKAGE_DUPLICATE",
          "a duplicate entry");
    check(code_of(with_field(R"("contributes":{"stylesheets":["a.css","./a.css"]})")) ==
              "TESSERA_PACKAGE_DUPLICATE",
          "spellings of one path are the same entry");
}

void path_problems() {
    check(path_code("icons/").empty(), "a directory path");
    check(path_code("../outside") == "TESSERA_PACKAGE_PATH", "parent segment");
    check(path_code("a/../b") == "TESSERA_PACKAGE_PATH", "any parent segment");
    check(path_code("/etc/passwd") == "TESSERA_PACKAGE_PATH", "absolute path");
    check(path_code("C:/x") == "TESSERA_PACKAGE_PATH", "drive path");
    check(path_code("a\\\\b") == "TESSERA_PACKAGE_PATH", "backslash");
    check(path_code("a//b") == "TESSERA_PACKAGE_PATH", "empty segment");
    check(path_code("") == "TESSERA_PACKAGE_PATH", "empty path");
    check(path_code(".") == "TESSERA_PACKAGE_PATH", "the root itself is not a file");
    check(path_code("a/*.png") == "TESSERA_PACKAGE_PATH", "no glob outside native.sources");
    check(!cli::normalize_package_path("native/*/x.cpp", true), "a glob only in the last segment");
    check(cli::normalize_package_path("native/*.cpp", true).value_or("") == "native/*.cpp",
          "a last-segment glob");
}

void reserved_field_problems() {
    check(code_of(with_field(R"("native":[])")) == "TESSERA_PACKAGE_NATIVE", "native object");
    check(code_of(with_field(R"("native":{"flags":[]})")) == "TESSERA_PACKAGE_NATIVE",
          "unknown native key");
    check(code_of(with_field(R"("native":{"sources":["../x.cpp"]})")) == "TESSERA_PACKAGE_PATH",
          "native paths stay in the package");
    check(code_of(with_field(R"("capabilities":"storage")")) == "TESSERA_PACKAGE_CAPABILITY",
          "capabilities array");
    check(code_of(with_field(R"("capabilities":["Storage"])")) == "TESSERA_PACKAGE_CAPABILITY",
          "capability name shape");
    check(code_of(with_field(R"("capabilities":["storage","storage"])")) ==
              "TESSERA_PACKAGE_DUPLICATE",
          "duplicate capability");
}

} // namespace

int main() {
    a_full_manifest_round_trips();
    a_plain_package_is_not_an_add_on();
    manifest_level_problems();
    requires_problems();
    contribution_problems();
    path_problems();
    reserved_field_problems();
    if (failures != 0) {
        tessera::testing::err() << "add_on_manifest: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "add_on_manifest: ok\n";
    return 0;
}
