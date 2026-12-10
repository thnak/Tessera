// SPDX-License-Identifier: MIT

// tessera_identity: validate the app identity of tessera.json and generate the per-platform files
// (docs/specs/app-identity-v1.md, docs/guides/app-identity.md).
//
// Exit codes: 0 ok (warnings go to stderr); 1 an error diagnostic or a stale check; 2 usage.

#include "identity_driver.hpp"

#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace id = tessera::identity;

constexpr std::string_view kUsage =
    "usage: tessera_identity check --project DIR\n"
    "       tessera_identity emit  --project DIR --out DIR [--platform NAME]... [--check]\n"
    "\n"
    "  check            validate the app table of tessera.json and the icon files it names\n"
    "  emit             validate, then write the generated files under --out\n"
    "  --project DIR    the project root (holds tessera.json)\n"
    "  --out DIR        output directory (a subdirectory per platform)\n"
    "  --platform NAME  windows, linux, web, android, macos or cpp; repeatable; default all\n"
    "  --check          with emit: write nothing, fail when a file is missing or out of date\n";

int usage(std::string_view message) {
    std::cerr << "tessera_identity: " << message << "\n\n" << kUsage;
    return 2;
}

void print(const std::vector<id::Diagnostic>& diagnostics) {
    for (const id::Diagnostic& diagnostic : diagnostics) {
        std::cerr << id::format_diagnostic(diagnostic) << "\n";
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        return usage("no command");
    }
    const std::string command = argv[1];
    if (command == "--help" || command == "-h") {
        std::cout << kUsage;
        return 0;
    }
    if (command != "check" && command != "emit") {
        return usage("unknown command `" + command + "`");
    }
    id::GenerateOptions options;
    for (int index = 2; index < argc; ++index) {
        const std::string argument = argv[index];
        const auto value = [&]() -> const char* {
            return index + 1 < argc ? argv[++index] : nullptr;
        };
        if (argument == "--project" || argument == "--out" || argument == "--platform") {
            const char* text = value();
            if (text == nullptr) {
                return usage(argument + " needs a value");
            }
            if (argument == "--project") {
                options.project_root = text;
            } else if (argument == "--out") {
                options.out_dir = text;
            } else {
                id::Platform platform = id::Platform::Cpp;
                if (!id::platform_from_string(text, platform)) {
                    return usage("unknown platform `" + std::string(text) + "`");
                }
                options.platforms.push_back(platform);
            }
        } else if (argument == "--check") {
            options.check_only = true;
        } else {
            return usage("unknown argument `" + argument + "`");
        }
    }
    if (options.project_root.empty()) {
        return usage("--project is required");
    }
    if (command == "check") {
        const id::ParseResult result = id::check_project(options.project_root);
        print(result.diagnostics);
        return result.ok() ? 0 : 1;
    }
    if (options.out_dir.empty()) {
        return usage("emit needs --out");
    }
    const id::GenerateResult result = id::generate_identity(options);
    print(result.diagnostics);
    for (const std::string& path : result.stale) {
        std::cerr << "stale: " << path << "\n";
    }
    if (!result.ok()) {
        return 1;
    }
    if (!options.check_only) {
        std::cout << "tessera_identity: wrote " << result.files.size() << " files to "
                  << options.out_dir.generic_string() << "\n";
    }
    return 0;
}
