// SPDX-License-Identifier: MIT
//
// InterceptedHttpService (ADR-108): request interceptors, single-flight 401 refresh, retry-once,
// cancellation while waiting.

#include "appfw_data_layer_support.hpp"
#include "tessera/appfw/http_interceptors.hpp"

namespace data_test {
namespace {

struct Wrapped {
    explicit Wrapped(appfw::InterceptorConfig config)
        : service(stack.harness.client, stack.harness.completions, std::move(config)) {}

    // Returns the delivered result slot for one submit.
    std::shared_ptr<std::optional<appfw::NetResult>> submit() {
        auto slot = std::make_shared<std::optional<appfw::NetResult>>();
        auto ticket = service.submit(net_test::request_for("https://api.example/x"), {},
                                     [slot](appfw::NetResult r) { slot->emplace(std::move(r)); });
        expect(ticket.has_value(), "the wrapper accepts a valid request");
        if (ticket.has_value()) {
            last = *ticket;
        }
        return slot;
    }

    Stack stack;
    appfw::InterceptedHttpService service;
    appfw::NetTicket last;
};

appfw::InterceptorConfig bearer_config(std::shared_ptr<std::string> token) {
    appfw::InterceptorConfig config;
    config.request.push_back(
        [](appfw::NetRequest& r) { net_test::set_header(r.headers, "Accept-Language", "vi"); });
    config.request.push_back([token](appfw::NetRequest& r) {
        net_test::set_header(r.headers, "Authorization", "Bearer " + *token);
    });
    return config;
}

std::string header(const appfw::NetRequest& request, std::string_view name) {
    const std::string* value = appfw::find_header(request.headers, name);
    return value != nullptr ? *value : std::string("<none>");
}

void interceptors_run_in_order_on_every_request() {
    auto token = std::make_shared<std::string>("t1");
    Wrapped wrapped(bearer_config(token));
    ok(wrapped.stack, "x");
    auto slot = wrapped.submit();
    pump(wrapped.stack);
    const auto& sent = wrapped.stack.harness.fake.received().at(0);
    expect(header(sent, "Accept-Language") == "vi" && header(sent, "Authorization") == "Bearer t1",
           "Accept-Language and the Bearer token are applied");
    expect(slot->has_value() && (*slot)->has_value() && (**slot)->status == 200,
           "the response is delivered");
}

void a_401_refreshes_once_and_retries_with_the_new_token() {
    auto token = std::make_shared<std::string>("old");
    int refreshes = 0;
    auto config = bearer_config(token);
    config.refresh = [&](appfw::InterceptorConfig::RefreshDone done) {
        ++refreshes;
        *token = "new";
        done(true);
    };
    Wrapped wrapped(std::move(config));
    wrapped.stack.harness.fake.push_response(net_test::response_with(401));
    ok(wrapped.stack, "fine");
    auto slot = wrapped.submit();
    pump(wrapped.stack);
    const auto& received = wrapped.stack.harness.fake.received();
    expect(refreshes == 1 && received.size() == 2, "one refresh, one retry");
    expect(header(received.at(0), "Authorization") == "Bearer old" &&
               header(received.at(1), "Authorization") == "Bearer new",
           "the retry re-reads the token");
    expect(slot->has_value() && (**slot)->status == 200 && (**slot)->body == "fine",
           "the caller sees only the retried response");
    expect(wrapped.service.stats().retries == 1, "one retry counted");
}

void concurrent_401s_share_one_refresh() {
    auto token = std::make_shared<std::string>("old");
    int refreshes = 0;
    appfw::InterceptorConfig::RefreshDone pending;
    auto config = bearer_config(token);
    config.refresh = [&](appfw::InterceptorConfig::RefreshDone done) {
        ++refreshes;
        pending = std::move(done);
    };
    Wrapped wrapped(std::move(config));
    wrapped.stack.harness.fake.push_response(net_test::response_with(401));
    wrapped.stack.harness.fake.push_response(net_test::response_with(401));
    ok(wrapped.stack, "a");
    ok(wrapped.stack, "b");
    auto first = wrapped.submit();
    auto second = wrapped.submit();
    pump(wrapped.stack);
    expect(refreshes == 1 && wrapped.service.stats().waiting == 2, "two waiters, one refresh");
    expect(!first->has_value() && !second->has_value(), "nothing is delivered while refreshing");
    *token = "new";
    pending(true);
    pump(wrapped.stack);
    expect(refreshes == 1 && wrapped.stack.harness.fake.received().size() == 4,
           "both were retried");
    expect(first->has_value() && second->has_value() && (**first)->status == 200 &&
               (**second)->status == 200,
           "both callers get a 200");
}

void a_failed_refresh_delivers_the_401() {
    auto token = std::make_shared<std::string>("old");
    auto config = bearer_config(token);
    config.refresh = [](appfw::InterceptorConfig::RefreshDone done) { done(false); };
    Wrapped wrapped(std::move(config));
    wrapped.stack.harness.fake.push_response(net_test::response_with(401, "denied"));
    auto slot = wrapped.submit();
    pump(wrapped.stack);
    expect(slot->has_value() && (**slot)->status == 401 && (**slot)->body == "denied",
           "the original 401 is delivered");
    expect(wrapped.stack.harness.fake.received().size() == 1 &&
               wrapped.service.stats().refresh_failures == 1,
           "no retry after a refused refresh");
}

void a_second_401_is_not_retried_again() {
    auto token = std::make_shared<std::string>("old");
    int refreshes = 0;
    auto config = bearer_config(token);
    config.refresh = [&](appfw::InterceptorConfig::RefreshDone done) {
        ++refreshes;
        done(true);
    };
    Wrapped wrapped(std::move(config));
    wrapped.stack.harness.fake.push_response(net_test::response_with(401));
    wrapped.stack.harness.fake.push_response(net_test::response_with(401, "still"));
    auto slot = wrapped.submit();
    pump(wrapped.stack);
    expect(refreshes == 1 && wrapped.stack.harness.fake.received().size() == 2,
           "a request is retried at most once");
    expect(slot->has_value() && (**slot)->status == 401 && (**slot)->body == "still",
           "the second 401 is delivered");
}

void cancelling_a_waiting_request_delivers_cancelled() {
    auto token = std::make_shared<std::string>("old");
    appfw::InterceptorConfig::RefreshDone pending;
    auto config = bearer_config(token);
    config.refresh = [&](appfw::InterceptorConfig::RefreshDone done) { pending = std::move(done); };
    Wrapped wrapped(std::move(config));
    wrapped.stack.harness.fake.push_response(net_test::response_with(401));
    auto slot = wrapped.submit();
    pump(wrapped.stack);
    expect(wrapped.service.cancel(wrapped.last), "a waiting request cancels");
    expect(!slot->has_value(), "the cancellation is not delivered inline");
    pump(wrapped.stack);
    expect(slot->has_value() && !slot->value().has_value() &&
               slot->value().error().kind == appfw::NetErrorKind::Cancelled,
           "cancelled arrives through the queue");
    pending(true);
    pump(wrapped.stack);
    expect(wrapped.stack.harness.fake.received().size() == 1, "no retry for a cancelled request");
}

void other_statuses_pass_through_and_cancel_forwards() {
    int refreshes = 0;
    appfw::InterceptorConfig config;
    config.refresh = [&](appfw::InterceptorConfig::RefreshDone done) {
        ++refreshes;
        done(true);
    };
    Wrapped wrapped(std::move(config));
    wrapped.stack.harness.fake.push_response(net_test::response_with(403));
    auto forbidden = wrapped.submit();
    pump(wrapped.stack);
    expect(refreshes == 0 && forbidden->has_value() && (**forbidden)->status == 403,
           "only the refresh status triggers a refresh");
    wrapped.stack.harness.fake.push_response(net_test::response_with(200), 1000);
    auto slow = wrapped.submit();
    expect(wrapped.service.cancel(wrapped.last),
           "an in-flight request cancels through the inner service");
    pump(wrapped.stack);
    expect(slow->has_value() && !slow->value().has_value() &&
               slow->value().error().kind == appfw::NetErrorKind::Cancelled,
           "the inner service reports cancelled");
}

} // namespace

int run_interceptor_tests() {
    interceptors_run_in_order_on_every_request();
    a_401_refreshes_once_and_retries_with_the_new_token();
    concurrent_401s_share_one_refresh();
    a_failed_refresh_delivers_the_401();
    a_second_401_is_not_retried_again();
    cancelling_a_waiting_request_delivers_cancelled();
    other_statuses_pass_through_and_cancel_forwards();
    return net_test::g_failures;
}

} // namespace data_test
