// SPDX-License-Identifier: MIT
//
// The composition root: every object the generated components resolve through `useService`, built
// in the one valid order and frozen into a ServiceContext. main.cpp (the window) and the TestApp
// tests both build it from here, so a test drives the same wiring a launch gets.
//
// What it owns: the route table and NavController (the `Routes` of ui/App.tsx name its patterns;
// the notebook route nests the note route, ui/App.tsx),
// the router service the react-router shim lowers to, the LocaleService over the en and vi
// catalogs, the generated zustand store, the NotesService and the window's OverlayService (bound
// once the host exists, so the library Dialog/AlertDialog components mount over it).
#pragma once

#include "NotesUiStore.store.hpp"
#include "notes_service.hpp"
#include "tessera/appfw/i18n_catalog_json.hpp"
#include "tessera/appfw/i18n_service.hpp"
#include "tessera/appfw/navigation_route.hpp"
#include "tessera/appfw/navigation_stack.hpp"
#include "tessera/appfw/overlay_service.hpp"
#include "tessera/appfw/router_service.hpp"
#include "tessera/appfw/service_context.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <expected>
#include <functional>
#include <memory>
#include <string>

namespace notes {

// A RouterService that commits the NavController after every request. The controller publishes a
// route at "the frame boundary" and the window driver offers no hook for it yet, so the request
// that arrives from a handler (a click, a hotkey) is committed right away, which is the same
// instant a frame boundary would be for an input-driven change.
class CommittingRouter final : public tessera::appfw::RouterService {
  public:
    CommittingRouter(tessera::appfw::NavController& controller,
                     tessera::appfw::NavRouterService& inner)
        : controller_(&controller), inner_(&inner) {}

    void push(std::string_view path) override {
        inner_->push(path);
        (void)controller_->commit();
    }
    void replace(std::string_view path) override {
        inner_->replace(path);
        (void)controller_->commit();
    }
    void back() override {
        inner_->back();
        (void)controller_->commit();
    }
    void forward() override {
        inner_->forward();
        (void)controller_->commit();
    }
    [[nodiscard]] tessera::appfw::NavigationErrorCode last_error() const noexcept override {
        return inner_->last_error();
    }
    [[nodiscard]] tessera::appfw::Observable<std::string>& pathname() noexcept override {
        return inner_->pathname();
    }
    [[nodiscard]] tessera::appfw::Observable<std::string>& search() noexcept override {
        return inner_->search();
    }
    [[nodiscard]] tessera::appfw::Observable<std::string>& hash() noexcept override {
        return inner_->hash();
    }
    [[nodiscard]] tessera::appfw::Observable<std::string>& pattern() noexcept override {
        return inner_->pattern();
    }
    [[nodiscard]] tessera::appfw::Observable<std::string>& param(std::string_view key) override {
        return inner_->param(key);
    }
    void set_transition(std::string_view effect, int duration_ms, std::string_view easing,
                        bool shared_elements) override {
        inner_->set_transition(effect, duration_ms, easing, shared_elements);
    }
    void block(bool when) override { inner_->block(when); }
    void set_block(std::string_view key, bool when) override { inner_->set_block(key, when); }
    void proceed() override {
        inner_->proceed();
        (void)controller_->commit();
    }
    void reset_block() override { inner_->reset_block(); }
    void set_query(std::string_view key, std::string_view value) override {
        inner_->set_query(key, value);
        (void)controller_->commit();
    }
    void set_query2(std::string_view key1, std::string_view value1, std::string_view key2,
                    std::string_view value2) override {
        inner_->set_query2(key1, value1, key2, value2);
        (void)controller_->commit();
    }
    void set_query3(std::string_view key1, std::string_view value1, std::string_view key2,
                    std::string_view value2, std::string_view key3,
                    std::string_view value3) override {
        inner_->set_query3(key1, value1, key2, value2, key3, value3);
        (void)controller_->commit();
    }
    void set_query4(std::string_view key1, std::string_view value1, std::string_view key2,
                    std::string_view value2, std::string_view key3, std::string_view value3,
                    std::string_view key4, std::string_view value4) override {
        inner_->set_query4(key1, value1, key2, value2, key3, value3, key4, value4);
        (void)controller_->commit();
    }
    [[nodiscard]] tessera::appfw::Observable<int>& query_int(std::string_view key) override {
        return inner_->query_int(key);
    }
    [[nodiscard]] tessera::appfw::Observable<std::string>& block_state() noexcept override {
        return inner_->block_state();
    }
    [[nodiscard]] tessera::appfw::Observable<std::string>& query(std::string_view key) override {
        return inner_->query(key);
    }

  private:
    tessera::appfw::NavController* controller_;
    tessera::appfw::NavRouterService* inner_;
};

// The window's OverlayHost arrives after AppRoot::create (WindowHost or capture_frame creates it),
// so the service is frozen into the context with a pointer bound before the app mounts. Components
// with an `<Overlay>` (AlertDialog) resolve OverlayService::host() at mount and keep the pointer.
class DeferredOverlayService final : public tessera::appfw::OverlayService {
  public:
    void bind(tessera::ui::OverlayHost& host) noexcept { host_ = &host; }
    [[nodiscard]] tessera::ui::OverlayHost& host() noexcept override { return *host_; }

  private:
    tessera::ui::OverlayHost* host_ = nullptr;
};

struct AppRootConfig {
    // The directory holding en.json and vi.json (the project's `locales`).
    std::string locales_dir = "locales";
    // The timestamp of a saved note; the window passes the wall clock, a test a fixed string.
    std::function<std::string()> now;
};

class AppRoot {
  public:
    [[nodiscard]] static std::expected<std::unique_ptr<AppRoot>, std::string>
    create(tessera::ui::UpdateScheduler& scheduler, const AppRootConfig& config);

    AppRoot(const AppRoot&) = delete;
    AppRoot& operator=(const AppRoot&) = delete;

    [[nodiscard]] tessera::appfw::ServiceContext& services() noexcept { return services_; }
    [[nodiscard]] NotesService& notes() noexcept { return *notes_; }
    [[nodiscard]] tessera::store::NotesUiStore& ui() noexcept { return *ui_; }
    [[nodiscard]] tessera::appfw::LocaleService& locale() noexcept { return *locale_; }
    [[nodiscard]] tessera::appfw::NavController& nav() noexcept { return *controller_; }
    [[nodiscard]] tessera::appfw::RouterService& router() noexcept { return *router_; }
    // Must be called before the generated app mounts, with the window's overlay host.
    void attach_overlays(tessera::ui::OverlayHost& host) noexcept { overlay_service_.bind(host); }

  private:
    AppRoot() = default;

    tessera::appfw::LoadedMessages catalog_;
    std::unique_ptr<tessera::appfw::RouteTable> table_;
    std::unique_ptr<tessera::appfw::NavController> controller_;
    std::unique_ptr<tessera::appfw::NavRouterService> nav_router_;
    std::unique_ptr<CommittingRouter> router_;
    std::unique_ptr<tessera::appfw::LocaleService> locale_;
    std::unique_ptr<tessera::store::NotesUiStore> ui_;
    std::unique_ptr<NotesService> notes_;
    DeferredOverlayService overlay_service_;
    tessera::appfw::ServiceContext services_;
};

} // namespace notes
