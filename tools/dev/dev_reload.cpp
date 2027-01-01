// SPDX-License-Identifier: MIT

#include "dev_reload.hpp"
#include "diagnose.hpp"
#include "tessera/harness/json_parse.hpp"

#include <exception>
#include <fstream>
#include <iterator>

namespace tessera::dev {
namespace {

namespace fs = std::filesystem;
namespace harness = tessera::harness;

std::optional<std::string> read_text(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    return std::string{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void build(const ReloadRequest& request, const tessera::runtime::CancellationToken& token,
           ReloadBuild& out) {
    out.watched = request.sheets;
    out.watched.insert(out.watched.end(), request.fonts.begin(), request.fonts.end());
    if (!request.theme_asset.empty()) {
        out.watched.push_back(request.theme_asset);
    }
    // Before anything is read, so an edit made while this builds is seen by the next check.
    out.signature = project_signature(request.project, out.watched);
    if (token.cancelled() || request.unless_signature == out.signature) {
        out.skipped = true;
        return;
    }
    auto loaded = cli::load_project_folder(request.project, {}, request.packages_dir);
    if (!loaded) {
        out.failed = DevDiagnostic{"error", loaded.error().code, loaded.error().message};
        return;
    }
    for (const fs::path& path : request.sheets) {
        auto text = read_text(path);
        if (!text) {
            out.failed =
                DevDiagnostic{"error", "TESSERA_DEV_FILE",
                              "cannot read the stylesheet `" + path.generic_string() + "`"};
            return;
        }
        // Named as in the project when it is inside it, so diagnostics point at that file.
        const fs::path relative = path.lexically_relative(request.project);
        const bool inside = !relative.empty() && *relative.begin() != "..";
        out.attached.emplace_back((inside ? relative : path).generic_string(), std::move(*text));
    }
    out.loaded = std::move(*loaded);
    out.theme_file = request.theme_asset;
    out.theme_text = request.theme_asset.empty()
                         ? out.loaded->theme_text
                         : read_text(request.theme_asset).value_or(std::string());
    if (token.cancelled()) {
        out.skipped = true;
        return;
    }
    std::vector<cli::ProjectFile> views;
    const cli::ProjectInput project = reload_input(*out.loaded, out.attached, views);
    out.evaluation = std::make_unique<cli::CanvasEvaluation>(
        cli::evaluate_for_canvas(project, out.loaded->salt, {}));
    if (token.cancelled()) {
        out.skipped = true;
    } else if (!out.evaluation->scene) {
        out.compile = compile_diagnostics(project);
    }
}

} // namespace

ReloadBuild build_reload(const ReloadRequest& request,
                         const tessera::runtime::CancellationToken& token) {
    ReloadBuild out;
    // A build runs on a worker, which nothing may throw out of.
    try {
        build(request, token, out);
    } catch (const std::exception& error) {
        out.failed = DevDiagnostic{"error", "TESSERA_DEV_COMPILE", error.what()};
    }
    return out;
}

cli::ProjectInput reload_input(const cli::LoadedProject& loaded,
                               const std::vector<std::pair<std::string, std::string>>& attached,
                               std::vector<cli::ProjectFile>& views) {
    views.clear();
    for (const auto& [path, text] : attached) {
        views.push_back({path, text});
    }
    cli::ProjectInput project = loaded.input();
    project.host_stylesheets = views;
    return project;
}

// Dependency, build and dot folders are not sources.
std::uint64_t project_signature(const fs::path& project, const std::vector<fs::path>& watched) {
    std::uint64_t hash = 1469598103934665603ULL;
    const auto mix = [&hash](std::string_view text) {
        for (const char c : text) {
            hash = (hash ^ static_cast<unsigned char>(c)) * 1099511628211ULL;
        }
    };
    const auto file = [&](const fs::path& path) {
        std::error_code error;
        const auto size = fs::file_size(path, error);
        const auto time = fs::last_write_time(path, error);
        mix(path.generic_string());
        mix(std::to_string(error ? 0 : size));
        // libc++ counts file time in __int128, which std::to_string cannot take.
        mix(std::to_string(error ? 0LL : static_cast<long long>(time.time_since_epoch().count())));
    };
    std::error_code error;
    std::size_t seen = 0;
    for (fs::recursive_directory_iterator it(project, error), end;
         !error && it != end && seen < 20000; it.increment(error), ++seen) {
        const std::string name = it->path().filename().generic_string();
        std::error_code type_error;
        if (it->is_directory(type_error)) {
            if (name.starts_with(".") || name == "node_modules" || name.starts_with("build") ||
                name == "generated") {
                it.disable_recursion_pending();
            }
            continue;
        }
        file(it->path());
    }
    for (const fs::path& path : watched) {
        file(path);
    }
    return hash;
}

std::vector<DevDiagnostic> compile_diagnostics(const cli::ProjectInput& project) {
    std::vector<DevDiagnostic> out;
    // The compiler's own document names the file, the line and every other error.
    const auto document = harness::parse_json(cli::diagnose_project(project));
    const harness::JsonValue* list =
        document && document->is_object() ? document->find("diagnostics") : nullptr;
    if (list == nullptr || !list->is_array()) {
        return out;
    }
    for (const harness::JsonValue& item : *list->as_array()) {
        const harness::JsonValue* span = item.is_object() ? item.find("span") : nullptr;
        const auto field = [&](const char* name) {
            const harness::JsonValue* node = item.is_object() ? item.find(name) : nullptr;
            if (node == nullptr && span != nullptr && span->is_object()) {
                node = span->find(name);
            }
            if (node == nullptr) {
                return std::string();
            }
            if (const auto text = node->as_string()) {
                return std::string(*text);
            }
            const auto number = node->as_integer();
            return number ? std::to_string(*number) : std::string();
        };
        out.push_back({field("severity"), field("code"),
                       field("file") + ":" + field("line") + ": " + field("message")});
    }
    return out;
}

} // namespace tessera::dev
