// SPDX-License-Identifier: MIT

// The project image bundle, end to end (#1299 slice 1): a project whose `tessera.json` lists
// `assets.images` compiles an `<Image src>` into a `PaintKind::Image` payload naming the asset, and
// the CLI writes `<module>_images.hpp` embedding exactly those bytes. A project with no such images
// writes no header, so every existing project's output is byte-identical. A file outside the limits
// fails the build with TESSERA_JSX_IMAGE_FORMAT/_SIZE. The emitted header also closes all three
// namespaces it opens (#1725) and compiles standalone followed by a sentinel engine header.

#include "tessera/testing/err_stream.hpp"

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#if !defined(_WIN32)
#include <sys/wait.h>
#endif

namespace {

namespace fs = std::filesystem;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

std::string read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    tessera::testing::TextBuilder text;
    text << in.rdbuf();
    return text.str();
}

void write_bytes(const fs::path& path, const std::vector<std::uint8_t>& bytes) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
}

void write_text(const fs::path& path, std::string_view text) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
}

std::vector<std::uint8_t> read_bytes(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(in),
                                     std::istreambuf_iterator<char>());
}

std::string quoted(const fs::path& path) {
    return "\"" + path.string() + "\"";
}

void check_namespace_tail(const std::string& header) {
    const std::string_view images_close = "} // namespace images";
    const std::string_view gen_close = "} // namespace gen\n";
    const std::string_view module_close = "} // namespace app\n";
    const std::size_t images_at = header.find(images_close);
    const std::size_t gen_at = header.find(gen_close);
    const std::size_t module_at = header.find(module_close);
    check(images_at != std::string::npos && gen_at != std::string::npos &&
              module_at != std::string::npos && images_at < gen_at && gen_at < module_at,
          "the header closes images, gen and the module namespace in order (#1725)");
    check(header.ends_with(std::string(module_close)),
          "the module namespace close is the last line of the header (#1725)");
}

// #1725: the emitted header must compile standalone, and a sentinel engine header included after
// it must still land in its own namespace (an unclosed `images` would nest it under the module).
void check_header_compiles(const fs::path& work, const fs::path& source_dir,
                           const std::string& compiler) {
    const fs::path header = work / "with_images" / "generated" / "app_images.hpp";
    const fs::path snippet = work / "images_header_probe.cpp";
    write_text(snippet, "#include \"app_images.hpp\"\n"
                        "#include \"tessera/ui/behavior/behavior.hpp\"\n"
                        "#include <type_traits>\n"
                        "static_assert(std::is_class_v<tessera::ui::behavior::Behavior>);\n"
                        "static_assert(app::gen::images::kAssetEntries[0].size > 0);\n"
                        "inline const bool kBundleNamesItsAsset = "
                        "app::gen::images::bundle().contains(\"assets/scenes/checker.png\");\n");
#ifdef _MSC_VER
    // The test is built by the compiler it probes, so cl.exe spells the same check differently:
    // /Zs is -fsyntax-only, /std:c++latest is the C++23 mode.
    constexpr const char* kSyntaxFlags = " /nologo /EHsc /std:c++latest /Zs /I ";
#else
    constexpr const char* kSyntaxFlags = " -std=c++23 -fsyntax-only -I ";
#endif
    std::string command = "\"" + compiler + "\"" + kSyntaxFlags + quoted(source_dir / "include") +
                          " -I " + quoted(header.parent_path()) + " " + quoted(snippet) + " 2> " +
                          quoted(work / "probe.log");
#ifdef _WIN32
    // `cmd /c` strips the first and last quote of a command that starts with a quoted program path
    // (any path with a space, such as "C:/Program Files/..."), so wrap the whole line once more.
    command = "\"" + command + "\"";
#endif
    const int status = std::system(command.c_str());
#ifdef _WIN32
    const int exit_code = status;
#else
    const int exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
    check(exit_code == 0,
          "the emitted images header compiles standalone before a sentinel header (#1725): " +
              read_file(work / "probe.log"));
}

int run_cli(const fs::path& cli, const std::string& arguments, const fs::path& log) {
#ifdef _WIN32
    const std::string prefix = "call ";
#else
    const std::string prefix;
#endif
    const std::string command =
        prefix + quoted(cli) + " " + arguments + " > " + quoted(log) + " 2>&1";
    const int status = std::system(command.c_str());
#ifdef _WIN32
    return status;
#else
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}

constexpr std::string_view kAppTsx = R"(
export function App() {
  return (
    <View className="root">
      <Image src="assets/scenes/checker.png" alt="Checker" />
    </View>
  );
}
)";

// A project with `assets.images` and one `<Image>`; returns the output dir root.
fs::path make_project(const fs::path& work, const fs::path& fixture_dir,
                      const std::string& assets_json) {
    write_text(work / "tessera.json", std::string(R"({
  "schemaVersion": 3,
  "app": { "name": "imgapp", "namespace": "imgapp", "entry": "ui/App.tsx" },
  "assets": )") + assets_json + "\n}\n");
    write_text(work / "ui" / "App.tsx", std::string(kAppTsx));
    write_bytes(work / "assets" / "scenes" / "checker.png",
                read_bytes(fixture_dir / "checker.png"));
    return work;
}

std::string generate(const fs::path& cli, const fs::path& work, const fs::path& log) {
    const fs::path out = work / "generated";
    const std::string args =
        "--out " + quoted(out) + " --root " + quoted(work) + " " + quoted(work / "ui" / "App.tsx");
    run_cli(cli, args, log);
    // The generated name is `<module>_images.hpp`, module taken from the first input's stem.
    for (const fs::directory_entry& entry : fs::directory_iterator(out)) {
        if (entry.path().filename().string().ends_with("_images.hpp")) {
            return read_file(entry.path());
        }
    }
    return {};
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3 || argc > 5) {
        tessera::testing::err()
            << "usage: project_images_tests FIXTURE_DIR CLI [SOURCE_DIR [CXX_COMPILER]]\n";
        return 2;
    }
    const fs::path fixture_dir(argv[1]);
    const fs::path cli = fs::path(argv[2]).make_preferred();
    const fs::path work = fs::temp_directory_path() / "tessera-project-images-test";
    std::error_code error;
    fs::remove_all(work, error);

    // A project with `assets.images`: the header embeds the file under its project path.
    {
        const fs::path project = work / "with_images";
        make_project(project, fixture_dir, R"({ "images": ["assets/scenes"] })");
        const std::string header = generate(cli, project, work / "a.log");
        check(!header.empty(), "a project with assets.images writes imgapp_images.hpp");
        check(header.find("{\"assets/scenes/checker.png\", 0, ") != std::string::npos,
              "the checker image is embedded under its project path");
        check(header.find("\"image/png\"") != std::string::npos, "the MIME is image/png");
        const std::string base = read_file(project / "generated" / "App.g.hpp");
        check(base.find("paint_node_") != std::string::npos &&
                  base.find("PaintKind::Image") != std::string::npos,
              "the Image node emits an image payload");
        check(base.find("image_mut().asset = \"assets/scenes/checker.png\"") != std::string::npos,
              "the payload names the project image");
        check(base.find("set_aria(tessera::ui::AriaKey::Label, \"Checker\")") != std::string::npos,
              "alt becomes the accessible name");
        check_namespace_tail(header);
        if (argc >= 5) {
            check_header_compiles(work, fs::path(argv[3]), argv[4]);
        }
    }

    // A project with no `assets.images`: no header, so the output matches every existing golden.
    {
        const fs::path project = work / "no_images";
        write_text(project / "tessera.json", R"({
  "schemaVersion": 3,
  "app": { "name": "imgapp", "namespace": "imgapp", "entry": "ui/App.tsx" }
}
)");
        write_text(project / "ui" / "App.tsx", R"(
export function App() {
  return <View className="root" />;
}
)");
        const fs::path out = project / "generated";
        run_cli(cli,
                "--out " + quoted(out) + " --root " + quoted(project) + " " +
                    quoted(project / "ui" / "App.tsx"),
                work / "b.log");
        check(!fs::exists(out / "imgapp_images.hpp"),
              "a project with no assets.images writes no image header");
    }

    // #1727: an export file name with parentheses — and the other audited punctuation — embeds
    // under its project path and is named by the `<Image>` payload. The name is a string key in
    // the generated table (a C++ string literal), never an identifier, so the emitter needs no
    // encoding. The bytes are a real PNG under a `.webp` name; the probe sniffs the content.
    {
        const fs::path project = work / "export_names";
        write_text(project / "tessera.json", R"({
  "schemaVersion": 3,
  "app": { "name": "imgapp", "namespace": "imgapp", "entry": "ui/App.tsx" },
  "assets": { "images": ["assets/scenes"] }
}
)");
        write_text(project / "ui" / "App.tsx", R"(
export function App() {
  return (
    <View className="root">
      <Image src="assets/scenes/Britain-25-(1).webp" alt="Britain" />
    </View>
  );
}
)");
        write_bytes(project / "assets" / "scenes" / "Britain-25-(1).webp",
                    read_bytes(fixture_dir / "checker.png"));
        write_bytes(project / "assets" / "scenes" / "photo@2x.png",
                    read_bytes(fixture_dir / "checker.png"));
        write_bytes(project / "assets" / "scenes" / "scan[final]+~.png",
                    read_bytes(fixture_dir / "checker.png"));
        const fs::path out = project / "generated";
        const int status = run_cli(cli,
                                   "--out " + quoted(out) + " --root " + quoted(project) + " " +
                                       quoted(project / "ui" / "App.tsx"),
                                   work / "d.log");
        check(status == 0,
              "export punctuation in asset names generates: " + read_file(work / "d.log"));
        const std::string header = [&] {
            for (const fs::directory_entry& entry : fs::directory_iterator(out)) {
                if (entry.path().filename().string().ends_with("_images.hpp")) {
                    return read_file(entry.path());
                }
            }
            return std::string{};
        }();
        check(header.find("{\"assets/scenes/Britain-25-(1).webp\", ") != std::string::npos,
              "the parenthesized name is embedded verbatim");
        check(header.find("{\"assets/scenes/photo@2x.png\", ") != std::string::npos,
              "the @ name is embedded verbatim");
        check(header.find("{\"assets/scenes/scan[final]+~.png\", ") != std::string::npos,
              "the bracket/plus/tilde name is embedded verbatim");
        const std::string base = read_file(out / "App.g.hpp");
        check(base.find("image_mut().asset = \"assets/scenes/Britain-25-(1).webp\"") !=
                  std::string::npos,
              "the payload names the parenthesized asset");
    }

    // #1727: a refused character fails the collection and is named — the space that drove the
    // report — while the TESSERA_JSX_IMAGE_SRC code stays stable.
    {
        const fs::path project = work / "refused_space";
        make_project(project, fixture_dir, R"({ "images": ["assets/scenes"] })");
        write_bytes(project / "assets" / "scenes" / "my photo.png",
                    read_bytes(fixture_dir / "checker.png"));
        const int status = run_cli(cli,
                                   "--out " + quoted(project / "generated") + " --root " +
                                       quoted(project) + " " + quoted(project / "ui" / "App.tsx"),
                                   work / "e.log");
        check(status == 1, "a space in an asset name fails the run");
        const std::string log = read_file(work / "e.log");
        check(log.find("TESSERA_JSX_IMAGE_SRC") != std::string::npos,
              "the refusal keeps TESSERA_JSX_IMAGE_SRC");
        check(log.find("the character ` ` is not allowed") != std::string::npos,
              "the refusal names the space: " + log);
    }

    // A file that is not PNG/JPEG/WebP fails the build with the format code.
    {
        const fs::path project = work / "bad_format";
        make_project(project, fixture_dir, R"({ "images": ["assets/scenes"] })");
        write_bytes(project / "assets" / "scenes" / "junk.png", {0x00, 0x01, 0x02, 0x03});
        const int status = run_cli(cli,
                                   "--out " + quoted(project / "generated") + " --root " +
                                       quoted(project) + " " + quoted(project / "ui" / "App.tsx"),
                                   work / "c.log");
        check(status == 1, "a non-image under assets.images fails the run");
        check(read_file(work / "c.log").find("TESSERA_JSX_IMAGE_FORMAT") != std::string::npos,
              "the failure names TESSERA_JSX_IMAGE_FORMAT");
    }

    fs::remove_all(work, error);
    if (failures != 0) {
        tessera::testing::err() << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "project image bundle tests passed\n";
    return 0;
}
