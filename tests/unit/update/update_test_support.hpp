// SPDX-License-Identifier: MIT
//
// Fakes for the updater suites: an in-memory file system that can "kill the process" at any
// mutating call, a lock host, and a published release in memory. No disk, socket or clock.
#pragma once

#include "tessera/appfw/update/engine.hpp"
#include "tessera/appfw/update/publish.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace update_test {

using namespace tessera::appfw::update;
namespace hal = tessera::hal;

inline int g_failures = 0;

inline void report_failure(std::string_view what, const char* file, int line) {
    tessera::testing::err() << file << ":" << line << ": " << what << "\n";
    ++g_failures;
}

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            ::update_test::report_failure(#condition, __FILE__, __LINE__);                         \
        }                                                                                          \
    } while (false)

class MemoryFs final : public hal::FileSystem {
public:
    std::map<std::string, std::string> files;
    std::set<std::string> directories;
    std::set<std::string> offline; // path prefixes that are unreachable (an unplugged share)
    // The mutating call (1-based) at which the process dies; 0 never.
    int crash_at = 0;
    int mutations = 0;
    bool dead = false;
    // Remaining bytes a write or append may add; -1 is unlimited.
    std::int64_t free_bytes = -1;

    void revive() {
        dead = false;
        crash_at = 0;
    }

    hal::FileReadResult read(std::string_view path, std::size_t max_bytes) override {
        const auto found = files.find(std::string(path));
        if (unreachable(path) || found == files.end()) {
            return std::unexpected(error(hal::FileErrorCode::NotFound, "read"));
        }
        if (found->second.size() > max_bytes) {
            return std::unexpected(error(hal::FileErrorCode::TooLarge, "read"));
        }
        return found->second;
    }
    hal::FileReadResult read_at(std::string_view path, std::uint64_t offset,
                                std::size_t max_bytes) override {
        const auto found = files.find(std::string(path));
        if (unreachable(path) || found == files.end()) {
            return std::unexpected(error(hal::FileErrorCode::NotFound, "read-at"));
        }
        if (offset >= found->second.size()) {
            return std::string();
        }
        return found->second.substr(static_cast<std::size_t>(offset), max_bytes);
    }
    hal::FileResult write(std::string_view path, std::string_view data) override {
        return put(path, data, false);
    }
    hal::FileResult write_no_follow(std::string_view path, std::string_view data) override {
        return put(path, data, false);
    }
    hal::FileResult append(std::string_view path, std::string_view data) override {
        return put(path, data, true);
    }
    hal::FileResult flush(std::string_view) override {
        return alive("flush");
    }
    hal::FileResult flush_directory(std::string_view) override {
        return alive("flush-dir");
    }
    hal::FileResult replace(std::string_view from, std::string_view to) override {
        if (auto ok = alive("replace"); !ok) {
            return ok;
        }
        const auto found = files.find(std::string(from));
        if (found == files.end()) {
            return std::unexpected(error(hal::FileErrorCode::NotFound, "replace"));
        }
        files[std::string(to)] = std::move(found->second);
        files.erase(std::string(from));
        return {};
    }
    hal::FileResult remove(std::string_view path) override {
        if (auto ok = alive("remove"); !ok) {
            return ok;
        }
        const std::string name(path);
        if (files.erase(name) != 0) {
            return {};
        }
        if (has_children(name)) {
            return std::unexpected(error(hal::FileErrorCode::Io, "remove"));
        }
        if (directories.erase(name) != 0) {
            return {};
        }
        return std::unexpected(error(hal::FileErrorCode::NotFound, "remove"));
    }
    hal::FileResult create_directory(std::string_view path) override {
        if (auto ok = alive("create-directory"); !ok) {
            return ok;
        }
        directories.insert(std::string(path));
        return {};
    }
    bool exists(std::string_view path) override {
        const std::string name(path);
        return !unreachable(path) &&
               (files.contains(name) || directories.contains(name) || has_children(name));
    }
    std::expected<std::uint64_t, hal::FileError> size(std::string_view path) override {
        const auto found = files.find(std::string(path));
        if (found == files.end()) {
            return std::unexpected(error(hal::FileErrorCode::NotFound, "size"));
        }
        return static_cast<std::uint64_t>(found->second.size());
    }
    std::expected<std::vector<hal::DirEntry>, hal::FileError>
    list(std::string_view directory) override {
        const std::string prefix = std::string(directory) + "/";
        std::map<std::string, hal::DirEntry> children;
        const auto add = [&](const std::string& path, std::uint64_t size, bool file) {
            if (!path.starts_with(prefix)) {
                return;
            }
            const std::string rest = path.substr(prefix.size());
            const std::size_t slash = rest.find('/');
            const std::string name = rest.substr(0, slash);
            const bool is_file = file && slash == std::string::npos;
            children[name] = hal::DirEntry{name, is_file ? size : 0, is_file};
        };
        for (const auto& [path, data] : files) {
            add(path, data.size(), true);
        }
        for (const auto& path : directories) {
            add(path, 0, false);
        }
        if (children.empty() && !directories.contains(std::string(directory))) {
            return std::unexpected(error(hal::FileErrorCode::NotFound, "list"));
        }
        std::vector<hal::DirEntry> out;
        for (auto& [name, entry] : children) {
            out.push_back(std::move(entry));
        }
        return out;
    }

private:
    static hal::FileError error(hal::FileErrorCode code, std::string_view step) {
        return hal::FileError{code, step, 0};
    }
    [[nodiscard]] bool unreachable(std::string_view path) const {
        for (const std::string& prefix : offline) {
            if (path.starts_with(prefix)) {
                return true;
            }
        }
        return false;
    }
    [[nodiscard]] bool has_children(const std::string& name) const {
        const std::string prefix = name + "/";
        const auto file = files.lower_bound(prefix);
        const auto directory = directories.lower_bound(prefix);
        return (file != files.end() && file->first.starts_with(prefix)) ||
               (directory != directories.end() && directory->starts_with(prefix));
    }
    hal::FileResult alive(std::string_view step) {
        if (dead || (crash_at != 0 && ++mutations >= crash_at)) {
            dead = true;
            return std::unexpected(error(hal::FileErrorCode::Io, step));
        }
        if (crash_at == 0) {
            ++mutations;
        }
        return {};
    }
    hal::FileResult put(std::string_view path, std::string_view data, bool extend) {
        const bool was_dead = dead;
        if (auto ok = alive("write"); !ok) {
            // The call the process died in leaves half of its bytes: a torn write.
            if (!was_dead) {
                auto& target = files[std::string(path)];
                target = (extend ? target : std::string()) +
                         std::string(data.substr(0, data.size() / 2));
            }
            return ok;
        }
        if (free_bytes >= 0 && static_cast<std::int64_t>(data.size()) > free_bytes) {
            return std::unexpected(error(hal::FileErrorCode::Io, "write"));
        }
        if (free_bytes >= 0) {
            free_bytes -= static_cast<std::int64_t>(data.size());
        }
        auto& target = files[std::string(path)];
        target = (extend ? target : std::string()) + std::string(data);
        return {};
    }
};

class FakeHost final : public UpdateHost {
public:
    std::set<std::string> held;
    std::set<std::string> executables;
    bool managed = false;

    bool managed_package(std::string_view) override {
        return managed;
    }

    std::expected<std::unique_ptr<HeldLock>, UpdateError> lock(std::string_view path) override {
        const std::string name(path);
        if (!held.insert(name).second) {
            return std::unexpected(UpdateError{UpdateErrorCode::Busy, "lock.held", "held"});
        }
        struct Lock final : HeldLock {
            Lock(std::set<std::string>& held, std::string name)
                : held_(held),
                  name_(std::move(name)) {}
            ~Lock() override {
                held_.erase(name_);
            }
            std::set<std::string>& held_;
            std::string name_;
        };
        return std::make_unique<Lock>(held, name);
    }
    std::expected<void, UpdateError> make_executable(std::string_view path) override {
        executables.emplace(path);
        return {};
    }
};

[[nodiscard]] inline Seed test_seed(std::uint8_t fill) {
    Seed seed{};
    seed.fill(fill);
    return seed;
}

inline constexpr std::string_view kShare = "/share/updates";
inline constexpr std::string_view kRoot = "/opt/notes";

[[nodiscard]] inline std::string payload_json(std::string_view version) {
    return "{\"id\":\"com.example.notes\",\"version\":\"" + std::string(version) +
           "\",\"platform\":\"linux-x86_64\",\"executable\":\"notes\"}";
}

// An installed app (slot a, version 1.0.0, as an installer leaves it) and a release share.
struct World {
    MemoryFs fs;
    FakeHost host;
    Seed seed = test_seed(7);
    int builds = 0;

    World() {
        fs.files[std::string(kRoot) + "/current"] = "a\n";
        fs.files[slot("a") + "/notes"] = "binary 1.0.0";
        fs.files[slot("a") + "/payload.json"] = payload_json("1.0.0");
    }

    [[nodiscard]] static std::string slot(std::string_view name) {
        return std::string(kRoot) + "/slots/" + std::string(name);
    }

    [[nodiscard]] InstallConfig install() const {
        InstallConfig config;
        config.root = kRoot;
        config.id = "com.example.notes";
        config.platform = "linux-x86_64";
        config.keys = {public_key(seed)};
        return config;
    }

    [[nodiscard]] EngineConfig engine_config() const {
        EngineConfig config;
        config.install = install();
        config.auto_apply = true;
        config.chunk_bytes = 5; // several reads per file
        return config;
    }

    // Publishes `version` to the share the way a release engineer does.
    std::expected<Manifest, UpdateError>
    publish(std::string_view version, PublishRequest request = {}, const Seed* signer = nullptr) {
        const std::string payload = "/build/" + std::to_string(++builds);
        fs.files[payload + "/notes"] = "binary " + std::string(version);
        fs.files[payload + "/assets/logo.txt"] = "logo of " + std::string(version);
        fs.files[payload + "/payload.json"] = payload_json(version);
        request.payload_dir = payload;
        request.release_dir = kShare;
        return publish_release(request, signer == nullptr ? seed : *signer, fs);
    }

    [[nodiscard]] std::unique_ptr<UpdateSource> source() {
        SourceConfig config;
        config.location = kShare;
        auto made = make_source(config, fs);
        return made ? std::move(*made) : nullptr;
    }

    // check + stage with a fresh engine, as one run of the app would.
    [[nodiscard]] std::expected<CheckResult, UpdateError> fetch(EngineConfig config) {
        const auto from = source();
        UpdateEngine engine(std::move(config), fs, host, *from);
        auto result = engine.check({});
        if (result && result->offer) {
            if (const auto staged = engine.stage(*result->offer, {}); !staged) {
                return std::unexpected(staged.error());
            }
        }
        return result;
    }
    [[nodiscard]] std::expected<CheckResult, UpdateError> fetch() {
        return fetch(engine_config());
    }

    [[nodiscard]] LaunchInfo boot() {
        auto info = launch_boot(install(), fs, host);
        CHECK(info.has_value());
        return info ? *info : LaunchInfo{};
    }

    [[nodiscard]] UpdateState state() {
        auto loaded = load_state(install(), fs);
        CHECK(loaded.has_value());
        return loaded ? *loaded : UpdateState{};
    }
};

} // namespace update_test
