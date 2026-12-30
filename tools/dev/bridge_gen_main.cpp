// SPDX-License-Identifier: MIT

// tessera_dev_bridge: writes the service bridge of an app's dev binary.
//
//   tessera_dev_bridge PROJECT --out FILE [--packages DIR]

#include "bridge_gen.hpp"
#include "project_load.hpp"
#include "scene_evaluate.hpp"
#include "tessera/compiler/services/manifest.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <string_view>

int main(int argc, char** argv) {
    namespace fs = std::filesystem;
    namespace cli = tessera::compiler::codegen::cli;
    namespace services = tessera::compiler::services;
    fs::path project;
    fs::path packages;
    fs::path out;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--out" && i + 1 < argc) {
            out = argv[++i];
        } else if (arg == "--packages" && i + 1 < argc) {
            packages = argv[++i];
        } else {
            project = argv[i];
        }
    }
    if (project.empty() || out.empty()) {
        std::cerr << "usage: tessera_dev_bridge PROJECT --out FILE [--packages DIR]\n";
        return 2;
    }
    const auto fail = [](const std::string& why) {
        std::cerr << "tessera_dev_bridge: " << why << "\n";
        return 1;
    };
    const auto loaded = cli::load_project_folder(project, {}, packages);
    if (!loaded) {
        return fail(loaded.error().code + ": " + loaded.error().message);
    }
    const auto scene = cli::evaluate_project(loaded->input(), loaded->salt, {});
    if (!scene) {
        return fail(scene.error().file + ": " + scene.error().detail);
    }
    const auto manifest = services::load_services_manifest(project);
    if (!manifest) {
        return fail("ui/services.json " + manifest.error().pointer + ": " +
                    manifest.error().message);
    }
    const tessera::dev::BridgeSource source = tessera::dev::generate_bridge(
        scene->module, manifest->value_or(services::ServicesManifest{}));
    for (const std::string& skipped : source.skipped) {
        std::cerr << "tessera_dev_bridge: not bridged: " << skipped << "\n";
    }
    std::ifstream in(out, std::ios::binary);
    if (in && std::string(std::istreambuf_iterator<char>(in), {}) == source.text) {
        return 0; // unchanged: no recompile
    }
    std::ofstream file(out, std::ios::binary | std::ios::trunc);
    file << source.text;
    return file ? 0 : fail("cannot write " + out.generic_string());
}
