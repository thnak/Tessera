// SPDX-License-Identifier: MIT
//
// QueryClient (ADR-108): typed values (list of records, nullable), failure mapping, stale time,
// dedupe, polling, enabled, scope, push supersession and removal.

#include "appfw_data_layer_support.hpp"

namespace data_test {
namespace {

using runtime::DataStatus;

void a_list_of_records_is_published_typed() {
    Stack stack;
    ok(stack, "1:alpha,2:beta");
    auto id = stack.client.add(list_spec());
    expect(id.has_value(), "a scoped query registers");
    stack.client.activate(*id);
    expect(stack.store.snapshot(items_key()).status == DataStatus::Loading,
           "Loading while in flight");
    pump(stack);
    const auto snapshot = stack.store.snapshot(items_key());
    expect(snapshot.status == DataStatus::Success, "Success after a 200");
    const auto list = snapshot.value_as<ItemList>();
    expect(list != nullptr && list->size() == 2 && (*list)[1] == Item{2, "beta"},
           "the list of records is the published value");
    expect(stack.client.stats().fetches_succeeded == 1, "one success counted");
}

void nullable_data_is_a_value_not_an_absence() {
    Stack stack;
    ok(stack, "null");
    appfw::QuerySpec<std::optional<Item>> spec;
    spec.key = runtime::DataKey{"item", "tenant-1", "", "", "7"};
    spec.request = [] { return net_test::request_for("https://api.example/item/7"); };
    spec.decode = decode_nullable;
    auto id = stack.client.add(std::move(spec));
    stack.client.activate(*id);
    pump(stack);
    const auto snapshot = stack.store.snapshot(stack.client.key_of(*id));
    expect(snapshot.status == DataStatus::Success && snapshot.has_value(),
           "null data is published (loaded, empty), distinct from Idle");
    const auto value = snapshot.value_as<std::optional<Item>>();
    expect(value != nullptr && !value->has_value(), "the nullable payload is empty");
}

void failures_map_to_typed_errors_and_keep_data() {
    Stack stack;
    ok(stack, "1:a");
    auto id = stack.client.add(list_spec());
    stack.client.activate(*id);
    pump(stack);

    stack.harness.fake.push_response(net_test::response_with(500, "oops"));
    stack.client.refetch(*id);
    expect(stack.store.snapshot(items_key()).status == DataStatus::Refreshing,
           "a refetch keeps data and reports Refreshing");
    pump(stack);
    auto snapshot = stack.store.snapshot(items_key());
    expect(snapshot.status == DataStatus::Error && snapshot.error &&
               snapshot.error->code == "http_500",
           "a 5xx is an http_500 error");
    expect(snapshot.value_as<ItemList>() != nullptr, "the previous value stays published");

    ok(stack, "bad");
    stack.client.refetch(*id);
    pump(stack);
    snapshot = stack.store.snapshot(items_key());
    expect(snapshot.error && snapshot.error->code == "decode",
           "a decoder rejection keeps its code");

    stack.harness.fake.push_error(net_test::NetErrorKind::Offline, "no network");
    stack.client.refetch(*id);
    pump(stack);
    snapshot = stack.store.snapshot(items_key());
    expect(snapshot.error && snapshot.error->code == "offline",
           "a transport error carries its kind");
    expect(stack.client.stats().fetches_failed == 3, "three failures counted");
}

void stale_time_gates_activation_refetch() {
    Stack stack;
    ok(stack, "1:a");
    ok(stack, "1:b");
    appfw::QueryPolicy policy;
    policy.stale_time_seconds = 30.0;
    auto id = stack.client.add(list_spec(items_key(), policy));
    stack.client.activate(*id);
    pump(stack);
    stack.client.deactivate(*id);
    advance(stack, 10.0);
    stack.client.activate(*id);
    pump(stack);
    expect(requests(stack) == 1, "a fresh value is not refetched on activation");
    stack.client.deactivate(*id);
    advance(stack, 25.0);
    stack.client.activate(*id);
    pump(stack);
    expect(requests(stack) == 2, "a stale value revalidates on activation");
    expect((*stack.store.get<ItemList>(items_key()))[0].name == "b", "with the new value");
}

void concurrent_fetches_dedupe() {
    Stack stack;
    ok(stack, "1:a", 100);
    auto id = stack.client.add(list_spec());
    stack.client.activate(*id);
    expect(!stack.client.refetch(*id), "a refetch while in flight is refused");
    expect(!stack.client.refetch(*id), "also the second time");
    pump(stack);
    advance(stack, 1.0);
    expect(requests(stack) == 1, "one request reached the back end");
    expect(stack.client.stats().fetches_deduped == 2, "two requests were deduped");
}

void polling_rearms_after_each_fetch_and_stops_on_deactivate() {
    Stack stack;
    for (int i = 0; i < 4; ++i) {
        ok(stack, "1:v" + std::to_string(i));
    }
    appfw::QueryPolicy policy;
    policy.refetch_interval_seconds = 10.0;
    auto id = stack.client.add(list_spec(items_key(), policy));
    stack.client.activate(*id);
    pump(stack);
    expect(requests(stack) == 1, "the first fetch ran at activation");
    advance(stack, 9.0);
    expect(requests(stack) == 1, "nothing before the interval");
    advance(stack, 1.0);
    expect(requests(stack) == 2, "the interval fires the next fetch");
    advance(stack, 10.0);
    expect(requests(stack) == 3, "and re-arms after it settles");
    stack.client.deactivate(*id);
    advance(stack, 100.0);
    expect(requests(stack) == 3, "no poll without an observer");
    expect(stack.harness.timers.size() == 0, "the poll timer is gone, so an idle app parks");
}

void polling_never_overlaps_a_slow_response() {
    Stack stack;
    ok(stack, "1:a", 5000);
    ok(stack, "1:b");
    appfw::QueryPolicy policy;
    policy.refetch_interval_seconds = 2.0;
    auto id = stack.client.add(list_spec(items_key(), policy));
    stack.client.activate(*id);
    pump(stack);
    advance(stack, 4.0);
    expect(requests(stack) == 1 && stack.client.stats().in_flight == 1,
           "no second poll while the first is in flight");
    advance(stack, 2.0);
    expect(requests(stack) == 1, "the interval counts from the settle, not the start");
    advance(stack, 2.0);
    expect(requests(stack) == 2, "the poll follows two seconds after the response");
}

void enabled_false_fetches_nothing() {
    Stack stack;
    ok(stack, "1:a");
    appfw::QueryPolicy policy;
    policy.enabled = false;
    auto id = stack.client.add(list_spec(items_key(), policy));
    stack.client.activate(*id);
    pump(stack);
    expect(requests(stack) == 0, "a disabled query does not fetch");
    stack.client.set_enabled(*id, true);
    pump(stack);
    expect(requests(stack) == 1, "enabling an observed query fetches");
}

void scope_is_mandatory_and_keys_are_shared() {
    Stack stack;
    auto unscoped = stack.client.add(list_spec(runtime::DataKey{"items", "", "", "", "all"}));
    expect(!unscoped.has_value() && unscoped.error().code == "missing_scope",
           "a missing scope is an error, not a default");
    auto first = stack.client.add(list_spec());
    auto second = stack.client.add(list_spec());
    expect(first.has_value() && second.has_value() && *first == *second,
           "one key is one query shared by its readers");
    expect(stack.client.remove(*first) && stack.client.stats().queries == 1,
           "a reference remains after the first remove");
    expect(stack.client.remove(*second) && stack.client.stats().queries == 0,
           "the last remove drops it");
}

void a_push_supersedes_the_fetch() {
    Stack stack;
    ok(stack, "1:late", 1000);
    auto id = stack.client.add(list_spec());
    stack.client.activate(*id);
    stack.store.set(items_key(), std::make_shared<const ItemList>(ItemList{Item{9, "pushed"}}));
    advance(stack, 2.0);
    const auto value = stack.store.get<ItemList>(items_key());
    expect(value != nullptr && (*value)[0].name == "pushed",
           "the late response never overwrites the push");
    expect(stack.store.snapshot(items_key()).status == DataStatus::Success,
           "the key stays Success");
}

void removing_an_in_flight_query_cancels_it() {
    Stack stack;
    ok(stack, "1:a", 1000);
    auto id = stack.client.add(list_spec());
    stack.client.activate(*id);
    pump(stack);
    stack.client.remove(*id);
    advance(stack, 2.0);
    expect(stack.client.stats().queries == 0, "the query is gone once its request ends");
    expect(stack.store.get<ItemList>(items_key()) == nullptr, "no value was published");
}

} // namespace

int run_query_tests() {
    a_list_of_records_is_published_typed();
    nullable_data_is_a_value_not_an_absence();
    failures_map_to_typed_errors_and_keep_data();
    stale_time_gates_activation_refetch();
    concurrent_fetches_dedupe();
    polling_rearms_after_each_fetch_and_stops_on_deactivate();
    polling_never_overlaps_a_slow_response();
    enabled_false_fetches_nothing();
    scope_is_mandatory_and_keys_are_shared();
    a_push_supersedes_the_fetch();
    removing_an_in_flight_query_cancels_it();
    return net_test::g_failures;
}

} // namespace data_test
