// SPDX-License-Identifier: MIT
//
// The service interface of the `codegen_observable_tsx` fixture (ADR-050 open question 6): what
// `ui/services.json` points at for `Navigator`. The two observables are the C++ members the
// manifest's `observables` list names; the contract is an accessor returning
// `tessera::appfw::Observable<T>&` (subscribing registers an observer, so it is not const).

#pragma once

#include "demo_types.hpp"
#include "tessera/appfw/observable.hpp"
#include "tessera/appfw/service_id.hpp"

#include <optional>
#include <string>
#include <vector>

namespace demo {

class Navigator {
public:
    static constexpr tessera::appfw::ServiceId kServiceId = tessera::appfw::service_id("demo.nav");
    virtual ~Navigator() = default;
    virtual tessera::appfw::Observable<std::string>& title() = 0;
    virtual tessera::appfw::Observable<int>& unread() = 0;
    virtual tessera::appfw::Observable<std::vector<std::string>>& tags() = 0;
    virtual tessera::appfw::Observable<std::optional<std::string>>& note() = 0;
    virtual tessera::appfw::Observable<std::optional<gen::Person>>& person() = 0;
    virtual tessera::appfw::Observable<gen::Person>& me() = 0;
};

// What the composition root provides: the service owns its observables and writes them.
class NavigatorImpl final : public Navigator {
public:
    explicit NavigatorImpl(tessera::ui::UpdateScheduler& scheduler)
        : title_(scheduler, "Inbox"),
          unread_(scheduler, 0),
          tags_(scheduler, std::vector<std::string>{"a", "b"}),
          note_(scheduler, std::nullopt),
          person_(scheduler, std::nullopt),
          me_(scheduler, gen::Person{"Zed", 40}) {}
    tessera::appfw::Observable<std::string>& title() override {
        return title_;
    }
    tessera::appfw::Observable<int>& unread() override {
        return unread_;
    }
    tessera::appfw::Observable<std::vector<std::string>>& tags() override {
        return tags_;
    }
    tessera::appfw::Observable<std::optional<std::string>>& note() override {
        return note_;
    }
    tessera::appfw::Observable<std::optional<gen::Person>>& person() override {
        return person_;
    }
    tessera::appfw::Observable<gen::Person>& me() override {
        return me_;
    }

private:
    tessera::appfw::Observable<std::string> title_;
    tessera::appfw::Observable<int> unread_;
    tessera::appfw::Observable<std::vector<std::string>> tags_;
    tessera::appfw::Observable<std::optional<std::string>> note_;
    tessera::appfw::Observable<std::optional<gen::Person>> person_;
    tessera::appfw::Observable<gen::Person> me_;
};

} // namespace demo
