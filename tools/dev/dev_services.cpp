// SPDX-License-Identifier: MIT

#include "dev_services.hpp"

#include <algorithm>
#include <utility>

namespace tessera::dev {
namespace {

constexpr std::size_t kCompletionBudget = 1024; // per drain: a service that reposts cannot spin
constexpr std::size_t kMaxPending = 64;

std::string member_of(const ir::Service& service, std::string_view member) {
    return service.type + "." + std::string(member);
}

} // namespace

AppServices::AppServices() = default;

AppServices::~AppServices() {
    watches_.clear(); // before the observables
    pending_.clear();
    app_.reset();
}

std::expected<std::unique_ptr<AppServices>, std::string>
AppServices::create(const Program& program, const std::filesystem::path& project) {
    std::unique_ptr<AppServices> services(new AppServices());
    std::string error;
    services->app_ = program.make_app(AppContext{services->scheduler_, services->completions_,
                                                 services->clock_, services->timers_, project},
                                      error);
    if (services->app_ == nullptr) {
        return std::unexpected("the app's composition root failed: " +
                               (error.empty() ? std::string("no app") : error));
    }
    if (program.register_bridges != nullptr) {
        program.register_bridges(services->registry_);
    }
    services->pump();
    return services;
}

appfw::RouterService* AppServices::router() noexcept {
    return app_->services().find<appfw::RouterService>();
}

std::optional<eval::Value> AppServices::observe(const ir::Service& service,
                                                const ir::Observable& observable) {
    const bridge::Registry::Read* read = registry_.find_read(member_of(service, observable.member));
    return read != nullptr ? (*read)(app_->services(), observable.key, watches_) : std::nullopt;
}

std::optional<cli::PreviewServiceReply> AppServices::request(const ir::Service& service,
                                                             std::string_view method,
                                                             const std::vector<eval::Value>& args) {
    const bridge::Registry::Call* call = registry_.find_call(member_of(service, method));
    if (call == nullptr) {
        return std::nullopt;
    }
    const runtime::TaskContext context{
        &completions_, runtime::CompletionPriority::Visible, {}, &clock_, &timers_};
    std::optional<bridge::Reply> reply = (*call)(app_->services(), args, context);
    if (!reply) {
        return std::nullopt;
    }
    cli::PreviewServiceReply out{std::move(reply->value), 0};
    if (reply->pending != nullptr) {
        (void)completions_.run(kCompletionBudget);
        if (reply->pending->result) {
            out.value = std::move(*reply->pending->result); // it answered at once
        } else if (pending_.size() < kMaxPending) {
            out.pending = next_ticket_++;
            pending_.emplace(out.pending, std::move(reply->pending));
        } else {
            out.value = std::unexpected(std::string("too many calls are in flight"));
        }
    }
    return out;
}

std::optional<std::expected<eval::Value, std::string>> AppServices::poll(std::uint64_t ticket) {
    const auto found = pending_.find(ticket);
    if (found == pending_.end() || !found->second->result) {
        return std::nullopt;
    }
    std::expected<eval::Value, std::string> result = std::move(*found->second->result);
    pending_.erase(found);
    return result;
}

void AppServices::advance(double seconds) {
    clock_.advance(seconds);
    (void)timers_.fire_due(clock_.now_seconds());
}

void AppServices::pump() {
    (void)completions_.run(kCompletionBudget);
    (void)scheduler_.flush();
    app_->commit();
    (void)scheduler_.flush();
}

bool AppServices::busy() const {
    return !pending_.empty() || timers_.size() != 0;
}

double AppServices::next_timer_wait() const {
    return std::max(0.0, timers_.next_deadline_seconds() - clock_.now_seconds());
}

} // namespace tessera::dev
