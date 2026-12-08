// SPDX-License-Identifier: MIT
//
// Mutation (ADR-108): status, error mapping, keyed invalidation, double-submit dedupe, reset and
// the no-callback-after-owner rule.

#include "appfw_data_layer_support.hpp"

namespace data_test {
namespace {

using appfw::MutationStatus;

appfw::MutationSpec invalidating_items() {
    appfw::MutationSpec spec;
    spec.invalidates.push_back(appfw::QueryMatcher{"items", "tenant-1", ""});
    return spec;
}

appfw::NetRequest post_item() {
    appfw::NetRequest request = net_test::request_for("https://api.example/items");
    request.method = appfw::HttpMethod::Post;
    return request;
}

void success_invalidates_observed_and_marks_unobserved_stale() {
    Stack stack;
    appfw::QueryPolicy long_fresh;
    long_fresh.stale_time_seconds = 3600.0;
    ok(stack, "1:a");
    ok(stack, "9:other");
    auto observed = stack.client.add(list_spec(items_key("all"), long_fresh));
    auto idle = stack.client.add(list_spec(items_key("archived"), long_fresh));
    stack.client.activate(*observed);
    stack.client.activate(*idle);
    pump(stack);
    stack.client.deactivate(*idle);
    // Each query consumed one scripted response above; script the mutation and the one refetch.
    stack.harness.fake.push_response(net_test::response_with(201, "created"));
    ok(stack, "1:a,2:new");

    bool succeeded = false;
    auto spec = invalidating_items();
    spec.on_success = [&succeeded](const appfw::NetResponse& r) { succeeded = r.status == 201; };
    auto mutation = stack.client.make_mutation(std::move(spec));
    expect(mutation.has_value(), "a scoped mutation is created");
    expect(mutation->mutate(post_item()), "mutate is accepted");
    expect(mutation->state().pending(), "Pending while in flight");
    const std::size_t before = requests(stack);
    pump(stack);
    expect(succeeded && mutation->state().status == MutationStatus::Success, "Success after a 2xx");
    expect(requests(stack) == before + 1 + 1, "the mutation and the observed query's refetch ran");
    expect((*stack.store.get<ItemList>(items_key("all"))).size() == 2,
           "the observed list refreshed");

    stack.client.activate(*idle);
    pump(stack);
    expect(requests(stack) == before + 3,
           "the unobserved query revalidates on activation despite a long stale time");
}

void an_error_surfaces_and_invalidates_nothing() {
    Stack stack;
    ok(stack, "1:a");
    auto id = stack.client.add(list_spec());
    stack.client.activate(*id);
    pump(stack);
    stack.harness.fake.push_response(net_test::response_with(422, "invalid"));

    runtime::DataError seen;
    auto spec = invalidating_items();
    spec.on_error = [&seen](const runtime::DataError& e) { seen = e; };
    auto mutation = stack.client.make_mutation(std::move(spec));
    const std::size_t before = requests(stack);
    mutation->mutate(post_item());
    pump(stack);
    expect(mutation->state().status == MutationStatus::Error &&
               mutation->state().http_status == 422 && seen.code == "http_422",
           "a 422 is an http_422 error and on_error ran");
    expect(requests(stack) == before + 1, "no invalidation refetch after a failure");
}

void double_submit_is_deduped() {
    Stack stack;
    stack.harness.fake.push_response(net_test::response_with(200), 100);
    auto mutation = stack.client.make_mutation({});
    expect(mutation->mutate(post_item()), "the first submit is accepted");
    pump(stack);
    expect(!mutation->mutate(post_item()), "a second submit while pending is refused");
    advance(stack, 1.0);
    expect(requests(stack) == 1 && mutation->state().completed == 1, "one request, one completion");
    stack.harness.fake.push_response(net_test::response_with(200));
    expect(mutation->mutate(post_item()), "a new call is accepted after completion");
    pump(stack);
    expect(mutation->state().completed == 2, "the second call completed");
}

void reset_cancels_and_a_late_result_is_ignored() {
    Stack stack;
    stack.harness.fake.push_response(net_test::response_with(200), 1000);
    bool called = false;
    appfw::MutationSpec spec;
    spec.on_success = [&called](const appfw::NetResponse&) { called = true; };
    auto mutation = stack.client.make_mutation(std::move(spec));
    mutation->mutate(post_item());
    pump(stack);
    mutation->reset();
    expect(mutation->state().status == MutationStatus::Idle, "reset returns to Idle");
    advance(stack, 2.0);
    expect(!called && mutation->state().status == MutationStatus::Idle &&
               mutation->state().completed == 0,
           "the cancelled call completes nothing");
}

void no_callback_after_the_owner_is_gone() {
    Stack stack;
    stack.harness.fake.push_response(net_test::response_with(200), 1000);
    bool called = false;
    {
        appfw::MutationSpec spec;
        spec.on_success = [&called](const appfw::NetResponse&) { called = true; };
        auto mutation = stack.client.make_mutation(std::move(spec));
        mutation->mutate(post_item());
        pump(stack);
    }
    advance(stack, 2.0);
    expect(!called, "a destroyed mutation never calls back");
}

void an_unscoped_invalidation_is_refused() {
    Stack stack;
    appfw::MutationSpec spec;
    spec.invalidates.push_back(appfw::QueryMatcher{"items", "", ""});
    auto mutation = stack.client.make_mutation(std::move(spec));
    expect(!mutation.has_value() && mutation.error().code == "missing_scope",
           "a matcher without a scope is a diagnostic");
}

void invalidation_during_a_fetch_refetches_once_it_settles() {
    Stack stack;
    ok(stack, "1:old", 1000);
    ok(stack, "1:new");
    auto id = stack.client.add(list_spec());
    stack.client.activate(*id);
    pump(stack);
    stack.client.invalidate(appfw::QueryMatcher{"items", "tenant-1", ""});
    advance(stack, 2.0);
    expect(requests(stack) == 2, "the stale in-flight result is followed by a fresh fetch");
    expect((*stack.store.get<ItemList>(items_key()))[0].name == "new", "the newest value wins");
}

} // namespace

int run_mutation_tests() {
    success_invalidates_observed_and_marks_unobserved_stale();
    an_error_surfaces_and_invalidates_nothing();
    double_submit_is_deduped();
    reset_cancels_and_a_late_result_is_ignored();
    no_callback_after_the_owner_is_gone();
    an_unscoped_invalidation_is_refused();
    invalidation_during_a_fetch_refetches_once_it_settles();
    return net_test::g_failures;
}

} // namespace data_test
