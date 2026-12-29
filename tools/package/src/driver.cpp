// SPDX-License-Identifier: MIT

#include "app_identity_emit.hpp"
#include "driver.hpp"
#include "formats.hpp"
#include "identity_driver.hpp"
#include "tessera/appfw/update/publish.hpp"
#include "tessera/harness/json_parse.hpp"
#include "tessera/ui/automation/sha256.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <iostream>
#include <map>
#include <system_error>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace tessera::packaging {
namespace {

namespace fs = std::filesystem;

constexpr std::string_view kUsage =
    "usage: tessera package --project <dir> (--build <dir> | --exe <file>) [options]\n"
    "       tessera package verify <release folder> (--key ed25519:<hex> | --project <dir>)\n"
    "  --format LIST      tar,portable,appimage,flatpak (linux); portable,msix,msi (windows);\n"
    "                     default: every format of the platform\n"
    "  --platform NAME    linux or windows (default: this host)\n"
    "  --arch NAME        x86_64 or aarch64 (default: this host)\n"
    "  --out DIR          artifacts and SHA256SUMS (default: <project>/dist)\n"
    "  --launcher FILE    tessera_launcher built for the platform (default: beside this tool)\n"
    "  --licenses DIR     LICENSE, notices, license bundle and SBOM (default: the framework's)\n"
    "  --appimage-runtime FILE   AppImage type 2 runtime (or TESSERA_APPIMAGE_RUNTIME)\n"
    "  --flatpak-runtime-version V\n"
    "  --sign-command CMD signing hook, run per file; {file} is replaced by the path\n"
    "  --no-strip         keep the symbols of the Linux executables\n";

struct Arguments {
    std::map<std::string_view, std::string_view> values;
    bool strip = true;
    bool help = false;
};

Result<Arguments> parse(std::span<const std::string_view> args) {
    constexpr std::array<std::string_view, 11> kOptions{
        "--project", "--build",    "--exe",      "--format",           "--platform",    "--arch",
        "--out",     "--launcher", "--licenses", "--appimage-runtime", "--sign-command"};
    Arguments out;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string_view arg = args[i];
        if (arg == "--help" || arg == "-h") {
            out.help = true;
        } else if (arg == "--no-strip") {
            out.strip = false;
        } else if (std::find(kOptions.begin(), kOptions.end(), arg) != kOptions.end() ||
                   arg == "--flatpak-runtime-version") {
            if (i + 1 >= args.size()) {
                return std::unexpected(std::string(arg) + " needs a value");
            }
            out.values[arg] = args[++i];
        } else {
            return std::unexpected("unknown argument " + std::string(arg));
        }
    }
    return out;
}

std::string value_or(const Arguments& args, std::string_view key, std::string fallback) {
    const auto found = args.values.find(key);
    return found == args.values.end() ? std::move(fallback) : std::string(found->second);
}

std::string host_platform() {
#if defined(_WIN32)
    return "windows";
#else
    return "linux";
#endif
}

std::string host_arch() {
#if defined(__aarch64__) || defined(_M_ARM64)
    return "aarch64";
#else
    return "x86_64";
#endif
}

// Where this tool is installed; empty when the platform cannot say (the build-time defaults apply).
fs::path own_directory() {
#if defined(__linux__)
    std::error_code error;
    const fs::path self = fs::read_symlink("/proc/self/exe", error);
    if (!error) {
        return self.parent_path();
    }
#elif defined(_WIN32)
    std::wstring path(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (length != 0 && length < path.size()) {
        return fs::path(path.substr(0, length)).parent_path();
    }
#endif
    return {};
}

fs::path first_file(const std::vector<fs::path>& candidates) {
    std::error_code error;
    for (const fs::path& candidate : candidates) {
        if (!candidate.empty() && fs::is_regular_file(candidate, error)) {
            return candidate;
        }
    }
    return {};
}

fs::path find_launcher(Os os) {
    const std::string name = os == Os::Windows ? "tessera_launcher.exe" : "tessera_launcher";
    const fs::path here = own_directory();
    std::vector<fs::path> candidates;
    if (!here.empty()) {
        candidates.push_back(here / name);
    }
#if defined(TESSERA_LAUNCHER_PATH)
    if (to_string(os) == host_platform()) {
        candidates.emplace_back(TESSERA_LAUNCHER_PATH);
    }
#endif
    return first_file(candidates);
}

fs::path find_licenses() {
    std::vector<fs::path> candidates;
    const fs::path here = own_directory();
    if (!here.empty()) {
        candidates.push_back(here.parent_path() / "share" / "tessera" / "licenses");
    }
#if defined(TESSERA_SOURCE_ROOT)
    candidates.emplace_back(TESSERA_SOURCE_ROOT);
#endif
    std::error_code error;
    for (const fs::path& candidate : candidates) {
        if (fs::is_regular_file(candidate / "sbom.spdx.json", error)) {
            return candidate;
        }
    }
    return {};
}

fs::path find_executable(const fs::path& build, const std::string& file) {
    return first_file({build / file, build / "Release" / file, build / "bin" / file});
}

// Copies an executable into the work directory and strips or signs the copy.
Result<fs::path> prepare_binary(const fs::path& source, const fs::path& copy, bool strip,
                                const BuildOptions& options) {
    const Result<std::string> bytes = read_file(source);
    if (!bytes) {
        return std::unexpected(bytes.error());
    }
    std::error_code error;
    fs::remove(copy, error);
    if (auto done = write_file(copy, *bytes, kModeExecutable); !done) {
        return std::unexpected(done.error());
    }
    const fs::path tool = strip ? find_program("strip") : fs::path();
    if (!tool.empty() && !run_command(quote_argument(tool) + " " + quote_argument(copy))) {
        return std::unexpected("strip failed on " + source.generic_string());
    }
    if (auto done = sign_file(options, copy); !done) {
        return std::unexpected(done.error());
    }
    return copy;
}

Result<std::vector<std::string>> formats_of(const Arguments& args, Os os) {
    const std::vector<std::string> known =
        os == Os::Linux ? std::vector<std::string>{"tar", "portable", "appimage", "flatpak"}
                        : std::vector<std::string>{"portable", "msix", "msi"};
    const std::string list = value_or(args, "--format", "");
    if (list.empty()) {
        return known;
    }
    std::vector<std::string> formats;
    std::size_t begin = 0;
    while (begin <= list.size()) {
        std::size_t end = list.find(',', begin);
        if (end == std::string::npos) {
            end = list.size();
        }
        std::string name = list.substr(begin, end - begin);
        if (std::find(known.begin(), known.end(), name) == known.end()) {
            return std::unexpected("unknown format '" + name + "' for " +
                                   std::string(to_string(os)));
        }
        formats.push_back(std::move(name));
        begin = end + 1;
    }
    return formats;
}

Result<std::int64_t> source_date_epoch() {
    const std::string text = environment("SOURCE_DATE_EPOCH");
    std::int64_t value = 315532800; // 1980-01-01, the ZIP minimum
    if (text.empty()) {
        return value;
    }
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc() || end != text.data() + text.size() || value < 0) {
        return std::unexpected("SOURCE_DATE_EPOCH is not a time in seconds");
    }
    return value;
}

Result<void> build_format(const std::string& format, const Payload& payload,
                          const BuildOptions& options, BuildResult& result) {
    if (format == "tar") {
        return build_tarball(payload, options, result);
    }
    if (format == "portable") {
        return build_portable(payload, options, result);
    }
    if (format == "appimage") {
        return build_appimage(payload, options, result);
    }
    if (format == "flatpak") {
        return build_flatpak(payload, options, result);
    }
    return format == "msix" ? build_msix(payload, options, result)
                            : build_msi(payload, options, result);
}

Result<void> write_sums(const fs::path& out, const std::vector<fs::path>& artifacts) {
    std::vector<std::string> lines;
    for (const fs::path& artifact : artifacts) {
        const Result<std::string> bytes = read_file(artifact);
        if (!bytes) {
            return std::unexpected(bytes.error());
        }
        const auto digest = ui::automation::sha256(std::string_view(*bytes));
        lines.push_back(artifact.filename().string() + "\n" + ui::automation::to_hex(digest));
    }
    std::sort(lines.begin(), lines.end());
    std::string text;
    for (const std::string& line : lines) {
        const std::size_t cut = line.find('\n');
        text += line.substr(cut + 1) + "  " + line.substr(0, cut) + "\n";
    }
    return write_file(out / "SHA256SUMS", text);
}

Result<void> package(const Arguments& args) {
    const std::string platform = value_or(args, "--platform", host_platform());
    if (platform != "linux" && platform != "windows") {
        return std::unexpected("--platform must be linux or windows");
    }
    const Os os = platform == "linux" ? Os::Linux : Os::Windows;
    const std::string arch = value_or(args, "--arch", host_arch());
    if (arch != "x86_64" && arch != "aarch64") {
        return std::unexpected("--arch must be x86_64 or aarch64");
    }
    const Result<std::vector<std::string>> formats = formats_of(args, os);
    if (!formats) {
        return std::unexpected(formats.error());
    }
    const Result<std::int64_t> epoch = source_date_epoch();
    if (!epoch) {
        return std::unexpected(epoch.error());
    }
    const fs::path project = value_or(args, "--project", "");
    if (project.empty()) {
        return std::unexpected("--project is required");
    }

    BuildOptions options;
    options.mtime = *epoch;
    options.out = value_or(args, "--out", (project / "dist").string());
    options.work = options.out / ".work";
    options.sign_command = value_or(args, "--sign-command", "");
    options.appimage_runtime =
        value_or(args, "--appimage-runtime", environment("TESSERA_APPIMAGE_RUNTIME"));
    options.flatpak_runtime_version =
        value_or(args, "--flatpak-runtime-version", options.flatpak_runtime_version);
    std::error_code error;
    fs::create_directories(options.out, error);
    fs::remove_all(options.work, error);

    // The identity (validated), and the desktop files or .ico of the target platform.
    identity::GenerateOptions identity_options;
    identity_options.project_root = project;
    identity_options.out_dir = options.work / "identity";
    identity_options.platforms = {os == Os::Linux ? identity::Platform::Linux
                                                  : identity::Platform::Windows};
    const identity::GenerateResult generated = identity::generate_identity(identity_options);
    for (const identity::Diagnostic& diagnostic : generated.diagnostics) {
        std::cerr << identity::format_diagnostic(diagnostic) << '\n';
    }
    if (!generated.ok()) {
        return std::unexpected("the app identity is not valid");
    }
    const identity::ParseResult parsed = identity::check_project(project);

    const Result<std::string> config_text = read_file(project / "tessera.json");
    if (!config_text) {
        return std::unexpected(config_text.error());
    }
    const auto document = harness::parse_json(*config_text);
    if (!document) {
        return std::unexpected("tessera.json is not valid JSON");
    }
    const Result<PackageConfig> config = read_package_config(*document);
    if (!config) {
        return std::unexpected(config.error());
    }

    options.icon_svg = std::string(identity::default_icon_svg());
    if (!parsed.identity.icon.is_default()) {
        Result<std::string> svg = read_file(project / fs::path(parsed.identity.icon.svg));
        if (!svg) {
            return std::unexpected(svg.error());
        }
        options.icon_svg = std::move(*svg);
    }

    PayloadInput input;
    input.project = project;
    input.identity_dir = identity_options.out_dir;
    input.identity = parsed.identity;
    input.config = *config;
    input.os = os;
    input.arch = arch;
    input.licenses = value_or(args, "--licenses", find_licenses().string());

    const std::string exe_name = parsed.identity.name + (os == Os::Windows ? ".exe" : "");
    fs::path executable = value_or(args, "--exe", "");
    if (executable.empty()) {
        const std::string build = value_or(args, "--build", "");
        if (build.empty()) {
            return std::unexpected("--build or --exe is required");
        }
        executable = find_executable(build, exe_name);
        if (executable.empty()) {
            return std::unexpected("no " + exe_name + " under " + build + "; build the app first");
        }
    }
    const fs::path launcher = value_or(args, "--launcher", find_launcher(os).string());
    if (launcher.empty()) {
        return std::unexpected("no tessera_launcher for " + platform + "; pass --launcher");
    }
    const bool strip =
        args.strip && os == Os::Linux && host_platform() == "linux" && arch == host_arch();
    const Result<fs::path> app =
        prepare_binary(executable, options.work / "binaries" / "app" / exe_name, strip, options);
    const Result<fs::path> stub =
        prepare_binary(launcher, options.work / "binaries" / "launcher" / exe_name, strip, options);
    if (!app || !stub) {
        return std::unexpected(app ? stub.error() : app.error());
    }
    input.executable = *app;
    input.launcher = *stub;

    const Result<Payload> payload = build_payload(input);
    if (!payload) {
        return std::unexpected(payload.error());
    }
    for (const std::string& warning : payload->warnings) {
        std::cerr << "warning: " << warning << '\n';
    }
    BuildResult result;
    // With no --format, a format whose tool is missing is reported and skipped.
    const bool every = args.values.find("--format") == args.values.end();
    for (const std::string& format : *formats) {
        if (auto done = build_format(format, *payload, options, result); !done) {
            if (!every) {
                return std::unexpected(format + ": " + done.error());
            }
            result.notes.push_back(format + ": skipped, " + done.error());
        }
    }
    if (auto done = write_sums(options.out, result.artifacts); !done) {
        return done;
    }
    fs::remove_all(options.work, error);
    for (const fs::path& artifact : result.artifacts) {
        std::cout << "tessera package: " << artifact.generic_string() << '\n';
    }
    for (const std::string& note : result.notes) {
        std::cout << "tessera package: note: " << note << '\n';
    }
    return {};
}

} // namespace

Result<void> sign_file(const BuildOptions& options, const fs::path& file) {
    if (options.sign_command.empty()) {
        return {};
    }
    std::string command = options.sign_command;
    const std::size_t at = command.find("{file}");
    if (at == std::string::npos) {
        return std::unexpected("--sign-command needs a {file} placeholder");
    }
    command.replace(at, 6, quote_argument(file));
    if (!run_command(command)) {
        return std::unexpected("the signing command failed for " + file.filename().string());
    }
    return {};
}

namespace {

// `tessera package verify <folder>`: the signed release folder, before it is copied to the source.
int verify_release(std::span<const std::string_view> args) {
    namespace update = appfw::update;
    constexpr std::string_view kVerifyUsage =
        "usage: tessera package verify <release folder> (--key ed25519:<hex> | --project <dir>)\n";
    if (args.size() != 3 || (args[1] != "--key" && args[1] != "--project")) {
        std::cerr << kVerifyUsage;
        return 2;
    }
    std::string key_text(args[2]);
    if (args[1] == "--project") {
        const Result<std::string> text = read_file(fs::path(args[2]) / "tessera.json");
        const auto document = text ? harness::parse_json(*text) : harness::parse_json("");
        const auto config = document ? read_package_config(*document)
                                     : Result<PackageConfig>(std::unexpected("cannot read it"));
        if (!config || config->updates.public_key.empty()) {
            std::cerr << "tessera package: tessera.json has no usable updates.publicKey\n";
            return 2;
        }
        key_text = config->updates.public_key;
    }
    if (key_text.starts_with("ed25519:")) {
        key_text.erase(0, 8);
    }
    const auto key = update::parse_public_key(key_text);
    if (!key) {
        std::cerr << "tessera package: " << key.error().message << '\n';
        return 2;
    }
    const auto files = hal::create_native_file_system();
    const std::vector<std::string> problems =
        update::verify_release_folder(std::string(args[0]), {&*key, 1}, *files);
    for (const std::string& problem : problems) {
        std::cerr << problem << '\n';
    }
    if (problems.empty()) {
        std::cout << "ok\n";
    }
    return problems.empty() ? 0 : 1;
}

} // namespace

int run_package(std::span<const std::string_view> args) {
    if (!args.empty() && args.front() == "verify") {
        return verify_release(args.subspan(1));
    }
    const Result<Arguments> parsed = parse(args);
    if (!parsed) {
        std::cerr << "tessera package: " << parsed.error() << "\n\n" << kUsage;
        return 2;
    }
    if (parsed->help) {
        std::cout << kUsage;
        return 0;
    }
    if (const Result<void> done = package(*parsed); !done) {
        std::cerr << "tessera package: " << done.error() << '\n';
        return 1;
    }
    return 0;
}

} // namespace tessera::packaging
