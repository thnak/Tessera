// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/eval/pending.hpp"
#include "tessera/compiler/eval/stdlib.hpp"
#include "tessera/compiler/eval/value.hpp"
#include "tessera/compiler/eval/work_meter.hpp"
#include "tessera/compiler/ir/action.hpp"
#include "tessera/compiler/ir/expr.hpp"
#include "tessera/compiler/ir/types.hpp"

#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace tessera::compiler::eval {

// An expression or action the evaluator could not run. The front end rejects unsupported
// constructs, so an error here means the IR does not match its declared types (a bug in the
// caller or in lowering), never a user mistake. `code` is stable and grep-able.
struct EvalError {
    std::string code;
    std::string message;
};

// A runtime diagnostic the language defines for a total operation (ir-v1 section 4.1), reported
// without failing the evaluation.
struct Diagnostic {
    std::string code;
    std::string message;
};

// One evaluated named argument of a catalog message read.
struct MessageArg {
    std::string name;
    Value value;
};

// Every readable name: state (`state::count`), props (`prop::x`), animated values (`anim::x`),
// environment, handler parameters and loop locals by the id the IR refers to them with.
using Scope = std::unordered_map<std::string, Value>;

// Evaluates IR expressions and runs action lists with the semantics of docs/specs/ir-v1.md
// sections 4.1 and 4.2, which generated C++ must match (docs/design/designer.md section 2, the
// differential suite): int is signed 32-bit and wraps, float is binary64, `%`, `/` and the
// conversions follow the numeric table, and the pure functions are exactly the allowlist.
//
// One Evaluator is one session: `TESSERA_IR_INT_MODULO_ZERO` is reported once per expression node
// for the session's lifetime. Evaluation is pure and deterministic (no locale, clock or
// randomness); nesting deeper than kMaxDepth is an error rather than a stack overflow.
class Evaluator {
public:
    static constexpr std::size_t kMaxDepth = 256;

    [[nodiscard]] std::expected<Value, EvalError> evaluate(const ir::Expr& expr,
                                                           const Scope& scope);

    // Runs `actions` in order against `scope`, as the generated handler does: a `set` takes effect
    // when the outermost run ends, so later actions read the rendered value and only an updater's
    // parameter the latest one (state-updates-v1); an `animSet` assigns at once. The target must
    // already exist (a declared state or animated value) and keeps its type; an `int` may be
    // assigned to a `float`, as C++ converts it. On an error the earlier actions stay applied; a
    // nested run (a callback prop) that fails changes nothing. A `break`/`continue`/`return` action
    // (issue #1533) ends the enclosing list like the generated jump does; a signal no enclosing
    // loop consumes errs `TESSERA_IR_EVAL_MALFORMED`, because lowering and the validator place
    // jumps only where a loop (or, for `return`, the handler itself) can absorb them.
    [[nodiscard]] std::expected<void, EvalError> run(std::span<const ir::Action> actions,
                                                     Scope& scope);

    // One handler a host runs in several `run` calls (an effect whose timers the host starts
    // itself): its state writes commit when the guard ends. The scopes must outlive it.
    class Batch {
    public:
        explicit Batch(Evaluator& evaluator) noexcept
            : evaluator_(evaluator) {
            ++evaluator_.run_depth_;
        }
        ~Batch() {
            if (--evaluator_.run_depth_ == 0) {
                evaluator_.commit_writes();
            }
        }
        Batch(const Batch&) = delete;
        Batch& operator=(const Batch&) = delete;

    private:
        Evaluator& evaluator_;
    };

    [[nodiscard]] const std::vector<Diagnostic>& diagnostics() const noexcept {
        return diagnostics_;
    }

    // ADR-067 spike #661, off by default: the pending-UI session a transition-marked action runs
    // against. Null (the default) means a transition mark is inert, which is what keeps every
    // existing evaluation byte-identical. The session is the evaluator's half of the differential
    // test: it runs the same `tessera::ui::pending` state machine generated C++ runs.
    // A `callProp` action calls a callback prop of the component, which belongs to the caller. The
    // evaluator does not model the caller, so a host that does (the preview session, for a
    // component instance) installs a sink: it receives the `prop::<name>` target and whether the
    // call carries a payload, after the action's guard held. Without a sink the call is skipped.
    using PropCallSink = void (*)(void* context, const std::string& target, bool has_payload);
    void set_prop_call_sink(PropCallSink sink, void* context) noexcept {
        prop_sink_ = sink;
        prop_sink_context_ = context;
    }

    // The same call with its payload (#1069): a scalar `callback<...>` call carries the evaluated
    // arguments, one per parameter (ADR-162). The payload is evaluated whether or not a sink
    // exists, so a malformed argument is the same error either way. Fires after (and in addition
    // to) the sink above.
    using PropPayloadSink = void (*)(void* context, const std::string& target,
                                     std::span<const Value> payload);
    void set_prop_payload_sink(PropPayloadSink sink, void* context) noexcept {
        prop_payload_sink_ = sink;
        prop_payload_sink_context_ = context;
    }

    void notify_prop_call(const ir::Action& action) const {
        if (prop_sink_ != nullptr) {
            prop_sink_(prop_sink_context_, action.target,
                       action.value != nullptr || !action.args.empty());
        }
    }

    // A `callService` action calls a method of a service the component requires (ADR-050
    // section 3.1 item 4). The evaluator has no services, so a host that models them (the preview,
    // the Studio mock services) installs a sink: it receives the `svc::<name>` target, the method
    // and the evaluated arguments, after the action's guard held. Without a sink the call is
    // skipped.
    using ServiceCallSink = void (*)(void* context, const std::string& target,
                                     const std::string& method, const std::vector<Value>& args);
    void set_service_call_sink(ServiceCallSink sink, void* context) noexcept {
        service_sink_ = sink;
        service_sink_context_ = context;
    }

    // A `message` read (ir-v1-expr.md section 4.6) formats a catalog pattern, which the evaluator
    // has no copy of. A host that has the default-locale catalog (the preview, #1105) installs a
    // resolver: it receives the message id and the evaluated arguments and returns the formatted
    // text, or nothing for an id it does not know. Without a resolver, and on nothing, the read is
    // the visible message id, which is what the runtime shows for a missing key
    // (i18n-v1.md section 8.1). The resolver must be pure; the evaluator stays deterministic.
    using MessageResolver = std::optional<std::string> (*)(void* context, const std::string& id,
                                                           const std::vector<MessageArg>& args);
    void set_message_resolver(MessageResolver resolver, void* context) noexcept {
        message_resolver_ = resolver;
        message_resolver_context_ = context;
    }

    // ADR-140 section 5: the evaluator budget is a contract, on by default for interpreted units.
    // A handler language that can read its own result (`setS(s + s)` run thirty times) grows a
    // value exponentially in a few lines, a loop over a list is as long as the list, and an
    // expression can nest as deep as its source: none is an error in the language, so the
    // defaults bound all three. `max_value_bytes` caps the size of a value a `set` stores (strings,
    // lists, records, maps, JSON and tuples, counted recursively); `max_steps` caps handler loop
    // iterations, list-operation element evaluations and stored values since `reset_steps()`;
    // `max_depth` caps expression nesting (the fixed `kMaxDepth` safety cap still applies when a
    // field is zero, which disables that budget). Exceeding steps or value bytes is
    // `TESSERA_IR_EVAL_BUDGET`, exceeding depth is `TESSERA_IR_EVAL_DEPTH`, and no refusal leaves a
    // partial write. `Budget{}` is the interpreted default; `unlimited()` is the old unbounded
    // evaluation for a caller that opts out explicitly.
    static constexpr std::size_t kDefaultMaxValueBytes = 64 * 1024;
    static constexpr std::size_t kDefaultMaxSteps = 10000;
    static constexpr std::size_t kDefaultMaxDepth = 128;
    struct Budget {
        std::size_t max_value_bytes = kDefaultMaxValueBytes;
        std::size_t max_steps = kDefaultMaxSteps;
        std::size_t max_depth = kDefaultMaxDepth;
        [[nodiscard]] static constexpr Budget unlimited() noexcept {
            return Budget{.max_value_bytes = 0, .max_steps = 0, .max_depth = 0};
        }
    };
    void set_budget(const Budget& budget) noexcept {
        budget_ = budget;
    }
    [[nodiscard]] const Budget& budget() const noexcept {
        return budget_;
    }
    void reset_steps() noexcept {
        steps_ = 0;
    }
    [[nodiscard]] std::size_t steps() const noexcept {
        return steps_;
    }
    // Charges every evaluation to `meter` as well, which `reset_steps()` does not touch: the total
    // cap over many expressions (work_meter.hpp). Once it is spent every evaluation is refused with
    // `TESSERA_IR_EVAL_BUDGET`. Null (the default) measures nothing.
    void set_work_meter(WorkMeter* meter) noexcept {
        meter_ = meter;
    }

    // Marks the state or animated cell `id` as a 32 bit `float` (#1887 slice 3b): every store into
    // it rounds the number to binary32, as the generated C++ `float` field does. The arithmetic of
    // an expression stays binary64 (the generated code evaluates it in `double` and narrows at the
    // store), so the evaluator and the native side agree bit for bit.
    void mark_binary32(std::string id) {
        binary32_.insert(std::move(id));
    }
    // The nearest binary32 value of `value`, as a double (ties to even, overflow to infinity).
    [[nodiscard]] static double round_to_binary32(double value) noexcept {
        return static_cast<double>(static_cast<float>(value));
    }

    void set_pending_session(PendingSession* session) noexcept {
        pending_ = session;
    }
    [[nodiscard]] PendingSession* pending_session() const noexcept {
        return pending_;
    }

    // ADR-140 section 2 (#1796): the module's declared record types, so a checked cast to a named
    // record type can check and convert a JSON object. The table must outlive the evaluator's use;
    // without it a cast to a named record fails as a CastFailure value (never a crash).
    void set_record_types(const std::vector<ir::RecordType>* types) noexcept {
        record_types_ = types;
    }

    // ADR-140 section 3.2 (#1797): the module's components, so a `componentRef` value resolves to
    // the declared component. The table must outlive the evaluator's use.
    void set_components(const std::vector<ir::Component>* components) noexcept {
        components_ = components;
    }

    // ADR-140 section 3.1 (#1797): call a function value with `args` at `depth`; a closure binds
    // its captured render scope and parameters over it. Exposed for the functional setter form.
    [[nodiscard]] std::expected<Value, EvalError>
    apply_function(const FunctionValue& function, std::span<const Value> args, std::size_t depth);

    // ADR-140 section 3.3 (#1798): standard-library host seams. `Date` reads `clock` (null: epoch
    // 0, the same deterministic answer a stopped `ManualClock` gives); `Intl` formatting uses the
    // installed locale callbacks for `locale()`; `Math.random` uses `source` when installed, else
    // a SplitMix64 stream seeded by `set_random_seed` (default seed 0). None ever reads a wall
    // clock, the OS locale or an unseeded source.
    void set_clock(const runtime::Clock* clock) noexcept {
        clock_ = clock;
    }
    void set_locale(std::string locale) {
        locale_ = std::move(locale);
    }
    [[nodiscard]] const std::string& locale() const noexcept {
        return locale_;
    }
    void set_locale_callbacks(const LocaleCallbacks& callbacks) noexcept {
        locale_callbacks_ = callbacks;
    }
    void set_random_source(RandomSourceFn source, void* context) noexcept {
        random_source_ = source;
        random_context_ = context;
    }
    void set_random_seed(std::uint64_t seed) noexcept {
        random_source_ = nullptr;
        random_context_ = nullptr;
        random_state_ = seed;
    }

private:
    const std::vector<ir::RecordType>* record_types_ = nullptr;
    const std::vector<ir::Component>* components_ = nullptr;
    std::unordered_set<std::string> binary32_;

    // ADR-140 section 2 (#1796): user type guards and checked casts (evaluator_dynamic.cpp).
    [[nodiscard]] std::expected<Value, EvalError>
    eval_type_guard(const ir::Expr& expr, const Scope& scope, std::size_t depth);
    [[nodiscard]] std::expected<Value, EvalError>
    eval_check_cast(const ir::Expr& expr, const Scope& scope, std::size_t depth);
    [[nodiscard]] Value cast_value(const Value& value, std::string_view type,
                                   std::size_t depth = 0) const;

    // Issue #1533: how a `break`/`continue`/`return` action ends the list it stands in. The
    // action runner stops at the jump and reports the signal; an `If` passes it through, a
    // `ForEach` consumes break/continue (and charges the iteration it ran), and the handler
    // call absorbs a return. A malformed jump that reaches the top unabsorbed is an error.
    enum class Flow : std::uint8_t { None, Break, Continue, Return };

    // Runs one action list; on a jump the list ends and `flow` says which.
    [[nodiscard]] std::expected<void, EvalError> run_flow(std::span<const ir::Action> actions,
                                                          Scope& scope, Flow& flow);
    // The `ForEach` runner over `run_flow` (evaluator_list.cpp): consumes break/continue and
    // reports `Flow::Return` in `flow` when the body returned out of the loop.
    [[nodiscard]] std::expected<void, EvalError> run_for_each(const ir::Action& action,
                                                              Scope& scope, Flow& flow);

    // Actions that leave the value model: focus, `callProp` and `callService`. They are skipped by
    // the state/anim assignment path and handled by `run_host_action` (evaluator_service.cpp).
    [[nodiscard]] static bool is_host_action(ir::ActionKind kind) noexcept {
        return kind == ir::ActionKind::Focus || kind == ir::ActionKind::Blur ||
               kind == ir::ActionKind::ScrollIntoView || kind == ir::ActionKind::CallProp ||
               kind == ir::ActionKind::CallService || kind == ir::ActionKind::StopPropagation ||
               kind == ir::ActionKind::StartTimer || kind == ir::ActionKind::ClearTimer ||
               kind == ir::ActionKind::Await || kind == ir::ActionKind::Try ||
               kind == ir::ActionKind::Join || kind == ir::ActionKind::Mutate ||
               kind == ir::ActionKind::CreateTask || kind == ir::ActionKind::FieldArray;
    }
    [[nodiscard]] std::expected<void, EvalError> run_host_action(const ir::Action& action,
                                                                 const Scope& scope);
    // A `ref` the scope does not hold: a resource `.status` the bound pending session knows
    // (#656), otherwise `TESSERA_IR_EVAL_UNKNOWN_REF` (evaluator_service.cpp).
    [[nodiscard]] std::expected<Value, EvalError> unresolved_ref(const ir::Expr& expr,
                                                                 const Scope& scope);
    // A marked setter starts its transition before it assigns: each `useDeferredValue` first
    // settles on the value it shows now, then the mark begins.
    void start_transition(const std::string& target, const Scope& scope);
    // Every recursive evaluation: charges the work meter around `eval_expr` (evaluator_budget.cpp).
    [[nodiscard]] std::expected<Value, EvalError> eval(const ir::Expr& expr, const Scope& scope,
                                                       std::size_t depth);
    [[nodiscard]] std::expected<Value, EvalError> eval_expr(const ir::Expr& expr,
                                                            const Scope& scope, std::size_t depth);
    // A copy of `scope` for a list operation's item locals. The copy is as large as the state, so
    // it is charged to the work meter; a spent meter stops the next evaluation.
    [[nodiscard]] Scope copy_scope(const Scope& scope);
    void note_copied(const Value& value) noexcept;
    [[nodiscard]] std::expected<Value, EvalError>
    eval_binary(const ir::Expr& expr, const Scope& scope, std::size_t depth);
    [[nodiscard]] std::expected<Value, EvalError>
    eval_template(const ir::Expr& expr, const Scope& scope, std::size_t depth);
    [[nodiscard]] std::expected<Value, EvalError> eval_call(const ir::Expr& expr,
                                                            const Scope& scope, std::size_t depth);
    // ADR-140 section 3 (#1797): function values, invocations and component references.
    [[nodiscard]] std::expected<Value, EvalError>
    eval_lambda(const ir::Expr& expr, const Scope& scope, std::size_t depth);
    [[nodiscard]] std::expected<Value, EvalError>
    eval_invoke(const ir::Expr& expr, const Scope& scope, std::size_t depth);
    [[nodiscard]] std::expected<Value, EvalError> eval_component_ref(const ir::Expr& expr);
    [[nodiscard]] std::expected<Value, EvalError>
    eval_message(const ir::Expr& expr, const Scope& scope, std::size_t depth);
    // ADR-111: `[...a, x]` and the `forEach` handler loop (evaluator_list.cpp).
    [[nodiscard]] std::expected<Value, EvalError>
    eval_list_concat(const ir::Expr& expr, const Scope& scope, std::size_t depth);
    // ADR-066 item 3: `list.filter(item => <bool>)` (evaluator_list.cpp).
    [[nodiscard]] std::expected<Value, EvalError>
    eval_list_filter(const ir::Expr& expr, const Scope& scope, std::size_t depth);
    // Issue #1625: `list.sort(...)`, pure and stable (evaluator_list.cpp).
    [[nodiscard]] std::expected<Value, EvalError>
    eval_list_sort(const ir::Expr& expr, const Scope& scope, std::size_t depth);
    // Issue #1610 (ADR-134): `list[i]`, total through its fallback (evaluator_list.cpp).
    [[nodiscard]] std::expected<Value, EvalError>
    eval_list_index(const ir::Expr& expr, const Scope& scope, std::size_t depth);
    // Issue #1533: `list.map(item => <value>)` in a value position (evaluator_list.cpp).
    [[nodiscard]] std::expected<Value, EvalError>
    eval_list_map(const ir::Expr& expr, const Scope& scope, std::size_t depth);
    // Issue #1533: `list.reduce((acc, item) => <value>, init)` (evaluator_list.cpp).
    [[nodiscard]] std::expected<Value, EvalError>
    eval_list_reduce(const ir::Expr& expr, const Scope& scope, std::size_t depth);
    // Issue #1884: `list.findIndex(item[, index] => <bool>)` (evaluator_list.cpp).
    [[nodiscard]] std::expected<Value, EvalError>
    eval_list_find_index(const ir::Expr& expr, const Scope& scope, std::size_t depth);
    void report_modulo_zero(const ir::Expr& expr);
    // The one place a `set` stores: the transition mark, the budget, then the assignment
    // (evaluator_budget.cpp).
    [[nodiscard]] std::expected<void, EvalError> store(const ir::Action& action, Value& slot,
                                                       Value value, Scope& scope);
    // The state writes of the running handler, one per cell: the scope keeps the rendered values
    // until the outermost `run` ends (state-updates-v1, evaluator_flow.cpp).
    struct StateWrite {
        Scope* scope;
        std::string id;
        Value value;
    };
    [[nodiscard]] Value* pending_write(const Scope& scope, std::string_view id) noexcept;
    void write_state(Scope& scope, const std::string& id, Value value);
    void commit_writes();
    // Counts one step against the budget; an error once it is spent.
    [[nodiscard]] std::expected<void, EvalError> charge_step();
    [[nodiscard]] std::expected<void, EvalError> charge_steps(std::size_t count);
    // Refuses a call result or stored value larger than `max_value_bytes` (evaluator_budget.cpp).
    [[nodiscard]] std::expected<void, EvalError> check_value_budget(std::string_view what,
                                                                    const Value& value);
    // ADR-140 section 3.3 (#1798): standard-library calls (evaluator_stdlib.cpp). `nullopt` means
    // the name is not an interpreter standard-library function.
    [[nodiscard]] std::optional<std::expected<Value, EvalError>>
    eval_stdlib_call(std::string_view name, std::span<const Value> args, std::size_t depth);

    std::vector<Diagnostic> diagnostics_;
    std::vector<StateWrite> writes_;
    std::size_t run_writes_ = 0; // where the innermost run's entries start
    std::size_t run_depth_ = 0;
    std::unordered_set<const ir::Expr*> reported_;
    PendingSession* pending_ = nullptr;
    PropCallSink prop_sink_ = nullptr;
    void* prop_sink_context_ = nullptr;
    PropPayloadSink prop_payload_sink_ = nullptr;
    void* prop_payload_sink_context_ = nullptr;
    MessageResolver message_resolver_ = nullptr;
    void* message_resolver_context_ = nullptr;
    Budget budget_{};
    std::size_t steps_ = 0;
    WorkMeter* meter_ = nullptr;
    ServiceCallSink service_sink_ = nullptr;
    void* service_sink_context_ = nullptr;
    const runtime::Clock* clock_ = nullptr;
    std::string locale_ = "en_US";
    LocaleCallbacks locale_callbacks_{};
    RandomSourceFn random_source_ = nullptr;
    void* random_context_ = nullptr;
    std::uint64_t random_state_ = 0;
};

} // namespace tessera::compiler::eval
