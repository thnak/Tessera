// SPDX-License-Identifier: MIT

#pragma once

#include "scene_host.hpp"
#include "tessera/appfw/router_service.hpp"
#include "tessera/compiler/ir/module.hpp"
#include "tessera/dev/run.hpp"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The app's C++ inside a dev session: its composition root, the generated bridge, and the queue,
// clock and subscriptions that carry answers back to the interpreted program. Single-threaded: a
// service may answer from a worker, but only through the completion queue drained here.
namespace tessera::dev {

namespace cli = tessera::compiler::codegen::cli;
namespace eval = tessera::compiler::eval;
namespace ir = tessera::compiler::ir;

class AppServices {
public:
    [[nodiscard]] static std::expected<std::unique_ptr<AppServices>, std::string>
    create(const Program& program, const std::filesystem::path& project);
    ~AppServices();

    AppServices(const AppServices&) = delete;
    AppServices& operator=(const AppServices&) = delete;

    [[nodiscard]] App& app() noexcept {
        return *app_;
    }
    [[nodiscard]] appfw::RouterService* router() noexcept;

    // Each is nullopt / false when the bridge does not know the member.
    [[nodiscard]] std::optional<eval::Value> observe(const ir::Service& service,
                                                     const ir::Observable& observable);
    [[nodiscard]] std::optional<cli::PreviewServiceReply>
    request(const ir::Service& service, std::string_view method,
            const std::vector<eval::Value>& args);
    [[nodiscard]] std::optional<std::expected<eval::Value, std::string>> poll(std::uint64_t ticket);

    // Moves the services' clock and fires what became due.
    void advance(double seconds);
    // Runs what is queued (completions, notifications, the app's frame boundary).
    void pump();
    // True once after an observable the program read has changed.
    [[nodiscard]] bool take_changed() noexcept {
        return watches_.take();
    }
    // True while a call or a timer of the services is still to come.
    [[nodiscard]] bool busy() const;
    [[nodiscard]] double next_timer_wait() const;

private:
    AppServices();

    ui::UpdateScheduler scheduler_;
    runtime::CompletionQueue completions_;
    runtime::ManualClock clock_;
    runtime::TimerQueue timers_;
    std::unique_ptr<App> app_;
    bridge::Registry registry_;
    bridge::Watches watches_;
    std::map<std::uint64_t, std::shared_ptr<bridge::Pending>> pending_;
    std::uint64_t next_ticket_ = 1;
};

} // namespace tessera::dev
