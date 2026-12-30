// SPDX-License-Identifier: MIT

// The mock files of a project: finding them, starting them and binding each to a service.

#include "mock/mocks.hpp"
#include "tessera/compiler/services/builtin_services.hpp"
#include "tessera/compiler/services/manifest.hpp"
#include "tessera/ui/automation/sha256.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <iterator>

namespace tessera::dev::mock {
namespace {

namespace fs = std::filesystem;

constexpr std::size_t kMaxFiles = 64;
constexpr std::size_t kMaxFileBytes = 1024 * 1024;
constexpr std::size_t kMaxTotalBytes = 8 * 1024 * 1024;
constexpr std::size_t kMaxProblems = 16;

// Services the framework declares itself. The router and the locale are the dev session's own.
const services::ManifestService* builtin(const auto& matches) {
    const std::array<const services::ManifestService*, 3> all{
        &services::builtin_live_service(), &services::builtin_sensor_service(),
        &services::builtin_memory_pressure_service()};
    const auto found = std::ranges::find_if(all, matches);
    return found != all.end() ? *found : nullptr;
}

std::vector<fs::path> find_mocks(const fs::path& project) {
    std::vector<fs::path> found;
    std::error_code error;
    std::size_t seen = 0;
    for (fs::recursive_directory_iterator it(project, error), end;
         !error && it != end && seen < 20000; it.increment(error), ++seen) {
        const std::string name = it->path().filename().generic_string();
        std::error_code type_error;
        if (it->is_directory(type_error)) {
            if (name.starts_with(".") || name == "node_modules" || name.starts_with("build") ||
                name == "generated" || name == "packages") {
                it.disable_recursion_pending();
            }
            continue;
        }
        if (name.ends_with(".mock.ts")) {
            found.push_back(it->path());
        }
    }
    std::ranges::sort(found);
    return found;
}

bool inside(const fs::path& root, const fs::path& file) {
    std::error_code error;
    const fs::path base = fs::weakly_canonical(root, error);
    const fs::path real = fs::weakly_canonical(file, error);
    const fs::path relative = real.lexically_relative(base);
    return !error && !relative.empty() && *relative.begin() != "..";
}

} // namespace

void Mocks::configure(Settings settings) {
    settings_ = std::move(settings);
}

void Mocks::load() {
    file_problems_.clear();
    manifest_.reset();
    changed_ = false;
    if (!settings_.enabled) {
        slots_.clear();
        return;
    }
    read_files();
    changed_ = false; // the tree the session builds next reads them
    if (slots_.empty()) {
        bind(); // still reports a `--mock` nothing implements
        return;
    }
    if (auto manifest = services::load_services_manifest(settings_.project)) {
        manifest_ = std::move(*manifest);
    } else {
        file_problems_.push_back(
            {"error", manifest.error().code, "ui/services.json: " + manifest.error().message});
    }
    bind();
}

void Mocks::read_files() {
    std::vector<Slot> old = std::move(slots_);
    slots_.clear();
    std::size_t total = 0;
    const auto refuse = [this](std::string code, const std::string& message) {
        file_problems_.push_back({"error", std::move(code), message});
    };
    for (const fs::path& path : find_mocks(settings_.project)) {
        const std::string relative = path.lexically_relative(settings_.project).generic_string();
        if (slots_.size() >= kMaxFiles) {
            refuse("TESSERA_MOCK_FILE_LIMIT", relative + ": more than 64 mock files");
            break;
        }
        if (!inside(settings_.project, path)) {
            refuse("TESSERA_MOCK_PATH", relative + ": the file is outside the project");
            continue;
        }
        std::error_code error;
        const auto size = fs::file_size(path, error);
        if (!error && size > kMaxFileBytes) {
            refuse("TESSERA_MOCK_FILE_TOO_LARGE", relative + ": larger than 1 MiB");
            continue;
        }
        if (!error && total + size > kMaxTotalBytes) {
            refuse("TESSERA_MOCK_TOTAL_TOO_LARGE", relative + ": the mocks exceed 8 MiB");
            continue;
        }
        std::ifstream in(path, std::ios::binary);
        if (error || !in) {
            refuse("TESSERA_MOCK_PATH", relative + ": cannot be read");
            continue;
        }
        std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        total += text.size();
        const std::string digest = tessera::ui::automation::to_hex(
            tessera::ui::automation::sha256(std::string_view(text)));
        auto& [last, count] = versions_[relative];
        if (last != digest) {
            last = digest;
            ++count;
        }
        const auto kept = std::ranges::find_if(old, [&](const Slot& slot) {
            return slot.path == relative && slot.sha256 == digest && slot.module != nullptr &&
                   !slot.disabled;
        });
        Slot slot;
        if (kept != old.end()) {
            slot = std::move(*kept);
            slot.problems.clear();
        } else {
            slot.path = relative;
            slot.sha256 = digest;
            start(slot, std::move(text));
        }
        slot.version = count;
        slots_.push_back(std::move(slot));
    }
}

void Mocks::start(Slot& slot, std::string text) {
    Random random;
    auto module = Module::load(std::move(text), random);
    if (!module) {
        slot.problems = std::move(module.error());
        if (slot.problems.size() > kMaxProblems) {
            slot.problems.resize(kMaxProblems);
        }
        return;
    }
    (*module)->interpreter().set_random(nullptr);
    slot.module = std::move(*module);
    slot.interface = slot.module->interface();
}

void Mocks::bind() {
    for (Slot& slot : slots_) {
        slot.service = nullptr;
        slot.status = "error";
        if (slot.module == nullptr) {
            slot.reason = slot.problems.empty() ? "the file cannot run" : slot.problems[0].code;
            continue;
        }
        if (slot.interface == "tessera.router" || slot.interface == "tessera.locale") {
            slot.status = "unbound";
            slot.reason = "the dev session answers this service itself";
            continue;
        }
        const services::ManifestService* service =
            manifest_ ? manifest_->find_id(slot.interface) : nullptr;
        if (service == nullptr) {
            service = builtin([&](const auto* entry) { return entry->id == slot.interface; });
        }
        if (service == nullptr) {
            slot.status = "unbound";
            slot.reason =
                manifest_ ? "ui/services.json has no interface " + slot.interface : "the project has no service manifest (ui/services.json)";
            note(slot, {"TESSERA_MOCK_INTERFACE_UNKNOWN", slot.reason, 0, 0});
            continue;
        }
        const bool duplicate =
            std::ranges::count_if(slots_, [&](const Slot& other) {
                return other.module != nullptr && other.interface == slot.interface;
            }) > 1;
        if (duplicate) {
            slot.reason = "another mock also implements " + slot.interface;
            note(slot, {"TESSERA_MOCK_DUPLICATE_INTERFACE", slot.reason, 0, 0});
            continue;
        }
        std::string unknown;
        const auto check = [&](const Object& members, const auto& known, std::string_view kind) {
            for (const auto& [name, value] : members.members) {
                if (std::ranges::find(known, name, [](const auto& entry) { return entry.name; }) !=
                    known.end()) {
                    continue;
                }
                unknown += (unknown.empty() ? "" : ", ") + name;
                note(slot, {"TESSERA_MOCK_METHOD_UNKNOWN",
                            "the manifest of " + slot.interface + " has no " + std::string(kind) +
                                " `" + name + "`",
                            0, 0});
            }
        };
        check(slot.module->methods(), service->methods, "method");
        check(slot.module->observables(), service->observables, "observable");
        if (!unknown.empty()) {
            slot.reason = "unknown members: " + unknown;
            continue;
        }
        slot.service = service;
        slot.status = "bound";
        slot.reason.clear();
        if (settings_.app && !settings_.overrides.contains(slot.interface)) {
            slot.reason = "not overriding; start with --mock " + slot.interface;
        }
    }
    for (const std::string& id : settings_.overrides) {
        if (std::ranges::none_of(slots_, [&](const Slot& slot) {
                return slot.status == "bound" && slot.interface == id;
            })) {
            file_problems_.push_back({"error", "TESSERA_MOCK_INTERFACE_UNKNOWN",
                                      "--mock " + id + ": no bound mock implements it"});
        }
    }
}

const services::ManifestService* Mocks::manifest_of(const ir::Service& service) const {
    if (manifest_) {
        const auto found = std::ranges::find(manifest_->services, service.type,
                                             &services::ManifestService::cpp_type);
        if (found != manifest_->services.end()) {
            return &*found;
        }
    }
    return builtin([&](const auto* entry) { return entry->cpp_type == service.type; });
}

bool Mocks::active(const Slot& slot) const {
    return slot.status == "bound" && !slot.disabled &&
           (!settings_.app || settings_.overrides.contains(slot.interface));
}

Mocks::Slot* Mocks::slot_for(const services::ManifestService* service) {
    for (Slot& slot : slots_) {
        if (service != nullptr && slot.service != nullptr && slot.service->id == service->id &&
            active(slot)) {
            return &slot;
        }
    }
    return nullptr;
}

void Mocks::note(Slot& slot, Problem problem) {
    if (holds_secret(problem.message)) {
        problem.message = "<secret>";
    }
    const bool seen = std::ranges::any_of(slot.problems, [&](const Problem& old) {
        return old.code == problem.code && old.message == problem.message;
    });
    if (!seen && slot.problems.size() < kMaxProblems) {
        slot.problems.push_back(std::move(problem));
    }
}

void Mocks::reset() {
    sessions_.clear();
    pending_.clear();
    entries_.clear();
    trace_bytes_ = 0;
    trace_stopped_ = false;
    now_ms_ = 0;
    slots_.clear(); // module variables are session state too
    load();
    changed_ = true;
}

std::vector<Diagnostic> Mocks::diagnostics() const {
    std::vector<Diagnostic> out = file_problems_;
    for (const Slot& slot : slots_) {
        for (const Problem& problem : slot.problems) {
            std::string at = slot.path;
            if (problem.line != 0) {
                at += ":" + std::to_string(problem.line) + ":" + std::to_string(problem.column);
            }
            const bool unbound = slot.status == "unbound";
            out.push_back(
                {unbound ? "warning" : "error", problem.code, at + ": " + problem.message});
        }
    }
    if (trace_stopped_) {
        out.push_back({"warning", "TESSERA_MOCK_TRACE_LIMIT",
                       "the trace is full; later calls are not recorded"});
    }
    return out;
}

} // namespace tessera::dev::mock
