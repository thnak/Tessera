// SPDX-License-Identifier: MIT

#pragma once

#include "dev_router.hpp"
#include "dev_services.hpp"
#include "mock/mocks.hpp"
#include "scene_host.hpp"

#include <filesystem>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// What a dev session answers the interpreted program with: the router (dev_router.hpp), the
// `useStorage` entries, and the record of everything the developer's C++ would have supplied.
namespace tessera::dev {

namespace cli = tessera::compiler::codegen::cli;
namespace eval = tessera::compiler::eval;
namespace appfw = tessera::appfw;

struct DevDiagnostic {
    std::string severity; // "error", "warning" or "info"
    std::string code;
    std::string message;
};

// Diagnostics of the running program, each (code, message) once, in arrival order.
class DevDiagnostics {
public:
    void add(std::string severity, std::string code, std::string message);
    void clear() {
        entries_.clear();
        seen_.clear();
    }
    [[nodiscard]] const std::vector<DevDiagnostic>& entries() const noexcept {
        return entries_;
    }

private:
    std::vector<DevDiagnostic> entries_;
    std::set<std::string> seen_;
};

// The `useStorage` entries. In memory only, or written through the runtime's own `StateStorage`
// over a directory, so an entry has the runtime's name and format.
class DevStorage {
public:
    DevStorage();
    ~DevStorage();
    DevStorage(const DevStorage&) = delete;
    DevStorage& operator=(const DevStorage&) = delete;

    // Persists under `directory` from now on. False when it cannot be created.
    [[nodiscard]] bool open(const std::filesystem::path& directory);
    [[nodiscard]] bool persistent() const noexcept;
    [[nodiscard]] std::optional<std::string> load(std::string_view key);
    void save(std::string_view key, std::string text);
    // Removes every entry, the stored files included.
    void clear();
    // Every key read or written in this session with its current text.
    [[nodiscard]] std::map<std::string, std::string> entries();

private:
    struct Disk;
    std::unique_ptr<Disk> disk_;
    std::filesystem::path directory_;
    std::set<std::string> keys_;
    std::map<std::string, std::string> memory_;
};

class DevHost final : public cli::PreviewHost {
public:
    void loaded(const ir::IrModule& module) override {
        router_.load(module);
        mocks_.loaded(module);
        for (const ir::SecretWarning& secret : mocks_.secrets().warnings) {
            diagnostics_.add("warning", secret.code, secret.message);
        }
    }
    std::optional<eval::Value> observe(const ir::Service& service,
                                       const ir::Observable& observable) override;
    bool call(const ir::Service& service, std::string_view method,
              const std::vector<eval::Value>& args) override;
    std::optional<cli::PreviewServiceReply> request(const ir::Service& service,
                                                    std::string_view method,
                                                    const std::vector<eval::Value>& args) override;
    std::optional<std::expected<eval::Value, std::string>> poll(std::uint64_t ticket) override {
        if ((ticket & mock::Mocks::kTicket) != 0) {
            return mocks_.poll(ticket);
        }
        return services_ != nullptr ? services_->poll(ticket) : std::nullopt;
    }
    // The project's `*.mock.ts` services; they answer before the app's C++.
    [[nodiscard]] mock::Mocks& mocks() noexcept {
        return mocks_;
    }
    [[nodiscard]] const mock::Mocks& mocks() const noexcept {
        return mocks_;
    }
    bool native(std::string_view component, std::string_view binding,
                const std::vector<eval::Value>& args) override;
    void open_link(std::string_view href) override;
    void degraded(const std::string& message) override;
    std::optional<std::string> stored(std::string_view key) override;
    void store(std::string_view key, std::string text) override;

    // The app's C++, or null (`tessera_dev` without one). Borrowed.
    void attach(AppServices* services) noexcept {
        services_ = services;
    }
    [[nodiscard]] DevRouter& router() noexcept {
        return router_;
    }
    [[nodiscard]] DevStorage& storage() noexcept {
        return storage_;
    }
    [[nodiscard]] DevDiagnostics& diagnostics() noexcept {
        return diagnostics_;
    }
    [[nodiscard]] const DevDiagnostics& diagnostics() const noexcept {
        return diagnostics_;
    }
    // True once after a call moved the route, so the session rebuilds.
    [[nodiscard]] bool take_route_change() noexcept {
        return std::exchange(route_changed_, false);
    }

private:
    // Forwards a `RouterService` call to the app's router, which is then the source of the route.
    bool forward_route(appfw::RouterService& router, std::string_view method,
                       const std::vector<eval::Value>& args);

    AppServices* services_ = nullptr;
    mock::Mocks mocks_;
    DevRouter router_;
    DevStorage storage_;
    DevDiagnostics diagnostics_;
    bool route_changed_ = false;
};

} // namespace tessera::dev
