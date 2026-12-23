// SPDX-License-Identifier: MIT
//
// The service channel of the generative-UI spike (ADR-122 decision 5): the evaluator already had
// the outgoing half (the `callService` sink); this pins the incoming half the spike adds. A host
// service publishes plain values (a number, a list of records) at a frame boundary into the
// evaluator scope, a binding such as `{items.map(...)}` re-evaluates, a handler calls a granted
// method, and the result of the call comes back as the service's next observable value. Nothing
// here touches a network or a clock: the service is an in-memory book.

#include "genui_service.hpp"
#include "genui_spike_support.hpp"
#include "tessera/compiler/services/manifest_types.hpp"

#include <expected>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace {

using namespace genui_test;
namespace eval = tessera::compiler::eval;
namespace services = tessera::compiler::services;

services::ServicesManifest manifest() {
    services::ManifestService book;
    book.id = "demo.orders";
    book.name = "OrderBook";
    book.cpp_type = "demo::OrderBook";
    book.header = "demo/orders.hpp";
    book.methods.push_back({"add", {{"customer", "string"}, {"total", "int"}}, "int"});
    book.methods.push_back({"remove", {{"id", "int"}}, "void"});
    book.observables.push_back({"items", "list<Order>"});
    book.observables.push_back({"count", "int"});
    services::ServicesManifest out;
    out.services.push_back(std::move(book));
    return out;
}

constexpr std::string_view kOrders = R"tsx(import { useService, useObservable } from "tessera";
import { Button } from "tessera-ui/Button";
type Order = { id: int; customer: string; total: int };
export function Orders() {
  const book = useService<OrderBook>();
  const items = useObservable(book.items);
  const count = useObservable(book.count);
  return (
    <View>
      <Text>{`Orders: ${count}`}</Text>
      {items.map((o) => <Text key={o.id}>{`${o.customer}: ${o.total}`}</Text>)}
      <Button label="Add order" onPress={() => book.add("Zed", 5)}>
        <Text>Add</Text>
      </Button>
      <Button label="Remove order" onPress={() => book.remove(1)}>
        <Text>Remove</Text>
      </Button>
    </View>
  );
}
)tsx";

// The host's implementation: an in-memory order book with a version per observable.
class OrderBook final : public gs::HostService {
public:
    [[nodiscard]] std::optional<eval::Value> read(std::string_view member) const override {
        if (member == "count") {
            return eval::Value::of_int(static_cast<std::int32_t>(rows_.size()));
        }
        if (member == "items") {
            eval::List list;
            for (const Row& row : rows_) {
                eval::Record record;
                record.type = "Order";
                record.fields.push_back({"id", eval::Value::of_int(row.id)});
                record.fields.push_back({"customer", eval::Value::of_string(row.customer)});
                record.fields.push_back({"total", eval::Value::of_int(row.total)});
                list.push_back(eval::Value::of_record(std::move(record)));
            }
            return eval::Value::of_list(std::move(list));
        }
        return std::nullopt;
    }
    [[nodiscard]] std::uint64_t version(std::string_view) const override {
        return version_;
    }
    std::expected<eval::Value, std::string> call(std::string_view method,
                                                 const std::vector<eval::Value>& args) override {
        if (method == "add" && args.size() == 2 && args[0].as_string() != nullptr &&
            args[1].as_int() != nullptr) {
            rows_.push_back({next_id_++, *args[0].as_string(), *args[1].as_int()});
            ++version_;
            return eval::Value::of_int(static_cast<std::int32_t>(rows_.size()));
        }
        if (method == "remove" && args.size() == 1 && args[0].as_int() != nullptr) {
            std::erase_if(rows_, [&](const Row& row) { return row.id == *args[0].as_int(); });
            ++version_;
            return eval::Value::null();
        }
        return std::unexpected("bad call " + std::string(method));
    }
    // The host pushes a new list without any call from the sandbox (a refresh, another user's
    // order).
    void push(std::string customer, int total) {
        rows_.push_back({next_id_++, std::move(customer), total});
        ++version_;
    }

private:
    struct Row {
        std::int32_t id;
        std::string customer;
        std::int32_t total;
    };
    std::vector<Row> rows_;
    std::int32_t next_id_ = 1;
    std::uint64_t version_ = 1;
};

struct Rig {
    services::ServicesManifest granted = manifest();
    OrderBook book;
    gs::Grant grant;
    std::unique_ptr<gs::ServiceBroker> broker;
    std::unique_ptr<gs::Instance> instance;

    explicit Rig(std::size_t max_calls = 8, std::vector<std::string> methods = {"add"}) {
        for (const std::string& method : methods) {
            grant.methods["demo.orders"].insert(method);
        }
        grant.max_calls_per_frame = max_calls;
        broker = std::make_unique<gs::ServiceBroker>("conversation-1/message-7", grant);
        broker->register_service("demo.orders", book);
        gs::CompileOptions options;
        options.grant = &granted;
        auto unit = gs::compile(kOrders, gs::repository_package(), options);
        check(unit.has_value(),
              "the service source compiles against the granted manifest: " +
                  (unit ? std::string() : unit.error().code + " " + unit.error().detail));
        if (!unit) {
            return;
        }
        gs::Instance::Options instance_options;
        instance_options.channel = broker.get();
        instance = std::make_unique<gs::Instance>(*unit, style(), instance_options);
        broker->sync(*instance); // the first frame boundary: every observable is published
        const auto built = instance->build();
        check(!built, "the first build succeeds: " + (built ? built->detail : std::string()));
    }
};

void test_the_front_end_type_checks_against_the_grant() {
    // A manifest that lists no `remove` rejects the call before anything runs.
    services::ServicesManifest narrow = manifest();
    std::erase_if(narrow.services.front().methods,
                  [](const services::ManifestMethod& m) { return m.name == "remove"; });
    gs::CompileOptions options;
    options.grant = &narrow;
    auto unit = gs::compile(kOrders, gs::repository_package(), options);
    check(!unit.has_value() && unit.error().code == "GENUI_ANALYZE" &&
              unit.error().detail.find("TESSERA_REACT_SERVICE_METHOD") != std::string::npos,
          "a method outside the granted manifest is a diagnostic");
    auto none = gs::compile(kOrders, gs::repository_package(), gs::CompileOptions{});
    check(!none.has_value() &&
              none.error().detail.find("TESSERA_REACT_SERVICE_UNKNOWN") != std::string::npos,
          "a service that is not granted at all is a diagnostic");
}

void test_an_observable_value_pushed_by_the_host_re_evaluates_the_binding() {
    Rig rig;
    if (!rig.instance) {
        return;
    }
    gs::Instance& view = *rig.instance;
    check(has_text(view, "Orders: 0") && count_text(view, "Zed: 5") == 0,
          "the first frame shows the empty book");
    const std::size_t rebuilds = view.rebuilds();
    rig.book.push("Ada", 12);
    rig.book.push("Grace", 30);
    // Nothing changes until the frame boundary: the evaluator is pure and reads its scope.
    check(has_text(view, "Orders: 0"), "the tree does not move between frame boundaries");
    rig.broker->sync(view);
    check(!view.flush(), "the flush rebuilds");
    check(view.rebuilds() == rebuilds + 1, "one rebuild for the whole batch of pushes");
    check(has_text(view, "Orders: 2") && has_text(view, "Ada: 12") && has_text(view, "Grace: 30"),
          "the list of records re-evaluates the map and the count");
    // An unchanged service publishes nothing and costs no rebuild.
    rig.broker->sync(view);
    check(!view.flush() && view.rebuilds() == rebuilds + 1,
          "an unchanged observable does not rebuild");
}

void test_a_handler_calls_a_granted_method_and_gets_its_result_back() {
    Rig rig;
    if (!rig.instance) {
        return;
    }
    gs::Instance& view = *rig.instance;
    const gs::ClickResult clicked = view.click("Add order");
    check(clicked.found && !clicked.ran.empty() && clicked.unrun.empty() && !clicked.error,
          "the press runs the Button's handler and the caller's");
    check(rig.broker->log().size() == 1, "one service call reached the broker");
    if (rig.broker->log().empty()) {
        return;
    }
    const gs::CallRecord& call = rig.broker->log().front();
    check(call.allowed && call.service == "demo.orders" && call.method == "add" &&
              call.args.size() == 2,
          "the call carries the interface, the method and the evaluated arguments");
    check(call.instance == "conversation-1/message-7", "the call carries the sandbox instance id");
    check(call.result && call.result->as_int() != nullptr && *call.result->as_int() == 1,
          "the service's return value is recorded");
    // The result comes back to the UI through the observable the service updates.
    check(has_text(view, "Orders: 1") && has_text(view, "Zed: 5"),
          "the new row and count are on screen");
}

void test_a_method_that_is_not_granted_is_refused_at_call_time() {
    Rig rig;
    if (!rig.instance) {
        return;
    }
    (void)rig.instance->click("Remove order"); // in the manifest, not in the grant
    check(rig.broker->log().size() == 1 && !rig.broker->log().front().allowed &&
              rig.broker->log().front().refusal.find("not granted") != std::string::npos,
          "the broker refuses and logs it");
    check(has_text(*rig.instance, "Orders: 0"), "a refused call changes nothing");
}

void test_the_per_frame_call_budget_is_enforced() {
    Rig rig(1);
    if (!rig.instance) {
        return;
    }
    (void)rig.instance->click("Add order");
    (void)rig.instance->click("Add order");
    // Each click is a frame (the sync resets the counter), so both succeed; two calls in one
    // handler do not.
    check(rig.broker->log().size() == 2 && rig.broker->log()[0].allowed &&
              rig.broker->log()[1].allowed,
          "one call per frame stays within the budget");
    gs::ServiceBroker burst("burst", [] {
        gs::Grant grant;
        grant.methods["demo.orders"] = {"add"};
        grant.max_calls_per_frame = 1;
        return grant;
    }());
    OrderBook book;
    burst.register_service("demo.orders", book);
    check(rig.instance != nullptr, "the burst check has an instance to call through");
    burst.on_call(*rig.instance, "svc::book", "add",
                  {eval::Value::of_string("a"), eval::Value::of_int(1)});
    burst.on_call(*rig.instance, "svc::book", "add",
                  {eval::Value::of_string("b"), eval::Value::of_int(2)});
    check(burst.log().size() == 2 && burst.log()[0].allowed && !burst.log()[1].allowed &&
              burst.log()[1].refusal.find("budget") != std::string::npos,
          "the second call in one frame is refused");
}

void test_a_service_with_no_registration_is_refused() {
    Rig rig;
    if (!rig.instance) {
        return;
    }
    gs::ServiceBroker bare("bare", gs::Grant{});
    bare.on_call(*rig.instance, "svc::book", "add", {});
    check(bare.log().size() == 1 && !bare.log().front().allowed,
          "no registered service means no call");
}

void test_the_last_value_is_part_of_the_cached_state() {
    Rig rig;
    if (!rig.instance) {
        return;
    }
    rig.book.push("Ada", 12);
    rig.broker->sync(*rig.instance);
    check(!rig.instance->flush(), "the list is published");
    const std::string before = rig.instance->snapshot_json();
    const gs::State state = rig.instance->capture();
    check(state.scope.contains("obs::items") && state.scope.contains("obs::count"),
          "the observables ride in the state");
    rig.instance.reset();

    // A woken instance shows the cached data at once, with no service attached at all.
    auto unit = gs::compile(kOrders, gs::repository_package(), [&] {
        gs::CompileOptions options;
        options.grant = &rig.granted;
        return options;
    }());
    check(unit.has_value(), "the IR compiles again for the wake");
    if (!unit) {
        return;
    }
    gs::Instance woken(*unit, style(), gs::Instance::Options{});
    woken.restore(state);
    check(!woken.build(), "the wake builds");
    check(woken.snapshot_json() == before && has_text(woken, "Ada: 12"),
          "the stale-while-revalidate frame is the last one shown");
}

} // namespace

int main() {
    test_the_front_end_type_checks_against_the_grant();
    test_an_observable_value_pushed_by_the_host_re_evaluates_the_binding();
    test_a_handler_calls_a_granted_method_and_gets_its_result_back();
    test_a_method_that_is_not_granted_is_refused_at_call_time();
    test_the_per_frame_call_budget_is_enforced();
    test_a_service_with_no_registration_is_refused();
    test_the_last_value_is_part_of_the_cached_state();
    return finish("genui_spike_service_tests");
}
