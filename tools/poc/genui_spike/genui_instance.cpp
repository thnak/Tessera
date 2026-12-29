// SPDX-License-Identifier: MIT

#include "genui_instance.hpp"
#include "genui_trust.hpp"
#include "tessera/compiler/eval/payload_use.hpp"
#include "tessera/ui/automation/scene_snapshot.hpp"
#include "tessera/ui/automation/snapshot_json.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/layout/layout_settle.hpp"

#include <algorithm>
#include <utility>

// Defined in scene_session_events.cpp (declared in scene_session_slots.hpp, which needs the whole
// session header): the IR body of a handler or a native binding's preview block.
namespace tessera::compiler::codegen::cli {
bool resolve_body(const ir::IrModule& module, const ir::Component& component,
                  const std::string& handler_id, const std::vector<ir::Param>*& params,
                  const std::vector<ir::Action>*& actions);
}

namespace tessera::genui_spike {
namespace {

namespace ir = tessera::compiler::ir;

std::uint64_t now_of(const Clock& clock) {
    return clock ? clock() : 0;
}

Diagnostic diag(std::string code, std::string stage, std::string detail) {
    return Diagnostic{std::move(code), std::move(stage), std::move(detail)};
}

// What one settle round re-runs, as scene_prepare.cpp does: the same layout against the layout the
// previous pass published, so an `@container` rule resolves.
struct SettleRound {
    ui::Node* root = nullptr;
    const ui::style::CompiledStyleSheet* sheet = nullptr;
    ui::layout::LayoutEngine* engine = nullptr;
    const cli::SceneMetrics* metrics = nullptr;
    ui::layout::LayoutSettle* settle = nullptr;
    // The unit's attached sheet, re-attached on every settle pass (ADR-140 section 3.4).
    std::shared_ptr<const ui::style::CompiledStyleSheet> attached;
    bool boundary = false;
};

void relayout_round(void* context) {
    auto* round = static_cast<SettleRound*>(context);
    (void)cli::layout_scene(*round->root, *round->sheet, *round->engine, *round->metrics, nullptr,
                            round->settle, round->attached, round->boundary);
}

std::size_t scope_bytes(const eval::Scope& scope) {
    std::size_t total = 0;
    for (const auto& [key, value] : scope) {
        total += key.size() + value_bytes(value);
    }
    return total;
}

bool same_scope(const eval::Scope& a, const eval::Scope& b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (const auto& [key, value] : a) {
        const auto other = b.find(key);
        if (other == b.end() || !eval::identical(value, other->second)) {
            return false;
        }
    }
    return true;
}

} // namespace

std::size_t value_bytes(const eval::Value& value) {
    std::size_t total = sizeof(eval::Value);
    if (const std::string* text = value.as_string()) {
        return total + text->size();
    }
    if (const eval::List* list = value.as_list()) {
        for (const eval::Value& item : *list) {
            total += value_bytes(item);
        }
    } else if (const eval::Record* record = value.as_record()) {
        total += sizeof(eval::Record) + record->type.size();
        for (const eval::RecordField& field : record->fields) {
            total += field.name.size() + value_bytes(field.value);
        }
    } else if (const eval::MapValue* map = value.as_map()) {
        total += sizeof(eval::MapValue);
        for (const auto& entry : map->entries) {
            total += entry.first.size() + value_bytes(entry.second);
        }
    }
    return total;
}

std::size_t State::bytes() const {
    std::size_t total = scope_bytes(scope);
    for (const auto& [key, inner] : instances) {
        total += key.size() + scope_bytes(inner);
    }
    return total;
}

bool State::operator==(const State& other) const {
    if (!same_scope(scope, other.scope) || instances.size() != other.instances.size()) {
        return false;
    }
    for (const auto& [key, inner] : instances) {
        const auto found = other.instances.find(key);
        if (found == other.instances.end() || !same_scope(inner, found->second)) {
            return false;
        }
    }
    return true;
}

std::shared_ptr<const HostStyle> HostStyle::create(std::span<const cli::SheetUse> sheets,
                                                   float width, float height) {
    std::shared_ptr<HostStyle> style(new HostStyle());
    cli::PreviewSheets prepared = cli::prepare_preview_sheets(sheets);
    const ui::style::MediaContext media = cli::preview_media_context(width, height, 1.0f);
    cli::SceneMetrics metrics;
    metrics.width = width;
    metrics.height = height;
    const ui::style::StyleEnvironment environment = cli::preview_environment(metrics);
    style->sheet_ = prepared.prepared.resolve(media, &environment);
    // The resolved sheet's rules view the prepared sheets' file names, so they are kept with it.
    style->prepared_ = std::move(prepared.prepared);
    style->width_ = width;
    style->height_ = height;
    return style;
}

struct Instance::CallContext {
    Instance* instance = nullptr;
    std::size_t frame = 0;
    CallContext* outer = nullptr;
};

Instance::Instance(std::shared_ptr<const CompiledUnit> unit, std::shared_ptr<const HostStyle> style,
                   Options options)
    : unit_(std::move(unit)),
      style_(std::move(style)),
      options_(std::move(options)) {
    // ADR-140 section 6: the profile is already fixed on the unit; the instance clamps the host's
    // budget to that profile's ceiling, so a run-time caller cannot widen it.
    options_.limits = tighten(options_.limits, policy_for(unit_->profile).limits);
    // The build ceilings ride with the limits (ADR-122 decision 3): a host that narrows the scene
    // depth gets the tighter value, and zero keeps the preview's own depth.
    if (options_.max_scene_depth == 0) {
        options_.max_scene_depth = cli::kMaxPreviewDepth;
    }
    options_.max_scene_depth = std::min(options_.max_scene_depth, options_.limits.max_scene_depth);
    if (options_.first_node_id < 2) {
        options_.first_node_id = 2;
    }
    eval::Evaluator::Budget budget;
    budget.max_value_bytes = options_.limits.max_value_bytes;
    budget.max_steps = options_.limits.max_handler_steps;
    budget.max_depth = options_.limits.max_handler_depth;
    evaluator_.set_budget(budget);
    evaluator_.set_record_types(&unit_->module.types);
    evaluator_.set_service_call_sink(&Instance::on_service_call, this);
    evaluator_.set_prop_payload_sink(&Instance::on_prop_payload, this);
    // A comments-only sheet has no items: attaching it would still create a boundary and hide the
    // host's global rules for nothing, so it is treated as "the unit carried no CSS".
    if (unit_->stylesheet && !unit_->stylesheet->items.empty()) {
        // The unit's sheet is prepared once at load; resolve it here against the instance's
        // viewport and environment, the two inputs a resolve pass reads (ADR-048 decision 2).
        const ui::style::MediaContext media =
            cli::preview_media_context(style_->width(), style_->height(), 1.0f);
        cli::SceneMetrics metrics;
        metrics.width = style_->width();
        metrics.height = style_->height();
        auto sheet = std::make_shared<ui::style::CompiledStyleSheet>(
            *unit_->stylesheet, ui::style::Origin::Author, ui::style::PropertyRegistry{}, media);
        sheet->set_environment(
            std::make_shared<const ui::style::StyleEnvironment>(cli::preview_environment(metrics)));
        unit_sheet_ = std::move(sheet);
    }
}

void Instance::on_prop_payload(void* context, const std::string&,
                               std::span<const eval::Value> payload) {
    static_cast<Instance*>(context)->payload_.assign(payload.begin(), payload.end());
}

Instance::~Instance() {
    cancel_effects();
}

State Instance::capture() const {
    return State{scope_, instances_};
}

void Instance::restore(const State& state) {
    scope_ = state.scope;
    instances_ = state.instances;
    dirty_ = true;
}

bool Instance::publish(const std::string& id, eval::Value value) {
    const auto held = scope_.find(id);
    if (held != scope_.end() && eval::identical(held->second, value)) {
        return false;
    }
    scope_[id] = std::move(value);
    dirty_ = true;
    return true;
}

std::optional<Diagnostic> Instance::build() {
    const auto started = now_of(options_.clock);
    auto next = std::make_unique<ui::Node>(1);
    cli::SceneBuildLimits build_limits;
    build_limits.first_node_id = options_.first_node_id;
    build_limits.max_nodes = options_.limits.max_scene_nodes;
    build_limits.max_depth = options_.max_scene_depth;
    // The handler budget (value bytes, steps, expression depth) bounds handlers, not the render
    // expressions a build evaluates: a shallow handler budget must not stop a form from rendering
    // (genui_spike_limits). The build keeps the evaluator's default per-expression budget and is
    // bounded by the node and depth ceilings above and by the total work cap: the per-expression
    // budget times the node ceiling is far more than a frame can spend.
    build_limits.max_total_work = options_.limits.max_build_steps;
    cli::SceneBuildResult built = cli::build_scene(unit_->selected(), *next, scope_, &unit_->module,
                                                   &instances_, nullptr, nullptr, build_limits);
    const auto built_at = now_of(options_.clock);
    times_.build_ns = built_at - started;
    build_steps_ = built.work;
    if (built.work_spent) {
        return diag("GENUI_LIMIT_BUILD_STEPS", "build",
                    "the build needs more than " + std::to_string(options_.limits.max_build_steps) +
                        " evaluation steps: " + built.error);
    }
    if (!built.error.empty()) {
        // The builder's own ceilings are the first to trip when a host narrows them; name the
        // sandbox's codes rather than leaking the preview's prose.
        if (built.error.find("more nodes than") != std::string::npos) {
            return diag("GENUI_LIMIT_NODES", "build", built.error);
        }
        if (built.error.find("nests deeper") != std::string::npos ||
            built.error.find("recursion exceeded") != std::string::npos) {
            return diag("GENUI_LIMIT_DEPTH", "build", built.error);
        }
        return diag("GENUI_BUILD", "build", built.error);
    }
    if (built.nodes > options_.limits.max_scene_nodes) {
        return diag("GENUI_LIMIT_NODES", "build",
                    std::to_string(built.nodes) + " nodes exceed the " +
                        std::to_string(options_.limits.max_scene_nodes) + " node limit");
    }
    if (options_.clock && options_.limits.max_stage_ns != 0 &&
        times_.build_ns > options_.limits.max_stage_ns) {
        return diag("GENUI_LIMIT_TIME", "build", "the build exceeded its time limit");
    }

    ui::layout::LayoutEngine engine(nullptr);
    cli::SceneMetrics metrics;
    metrics.width = style_->width();
    metrics.height = style_->height();
    ui::layout::LayoutSettle settle;
    const bool boundary = policy_for(unit_->profile).css_boundary;
    SettleRound round{next.get(), &style_->sheet(), &engine, &metrics,
                      &settle,    unit_sheet_,      boundary};
    settle.set_relayout(&relayout_round, &round);
    const cli::SceneLayoutResult laid_out = cli::layout_scene(
        *next, style_->sheet(), engine, metrics, nullptr, &settle, unit_sheet_, boundary);
    if (!laid_out.error.empty()) {
        return diag("GENUI_LAYOUT", "layout", laid_out.error);
    }
    (void)settle.run();
    times_.layout_ns = now_of(options_.clock) - built_at;
    if (options_.clock && options_.limits.max_stage_ns != 0 &&
        times_.layout_ns > options_.limits.max_stage_ns) {
        return diag("GENUI_LIMIT_TIME", "layout", "the layout exceeded its time limit");
    }

    // Success: the new tree replaces the old one, which borrowed the old strings and frames. A
    // mounted instance keeps the host as its root and swaps the children there, so the host node
    // the app built under stays stable across rebuilds.
    if (external_root_ != nullptr) {
        transplant(*next, *external_root_);
        root_.reset();
    } else {
        root_ = std::move(next);
    }
    strings_ = std::move(built.strings);
    frames_ = std::move(built.frames);
    handlers_ = std::move(built.handlers);
    nodes_ = built.nodes;
    dirty_ = false;
    ++rebuilds_;
    // ADR-140 section 4: convert the compiled components' props once, here, after the scene build
    // evaluated them. This is the only conversion point; no frame path reads it again.
    compiled_props_.clear();
    for (const cli::SceneInstanceFrame& frame : frames_) {
        if (frame.component == nullptr) {
            continue;
        }
        const lowering::LibraryComponent* entry = ComponentRegistry::find(frame.component->name);
        if (entry == nullptr || !ComponentRegistry::is_compiled(*frame.component)) {
            continue;
        }
        compiled_props_.push_back(ComponentRegistry::bind(*entry, *frame.scope, frame.callbacks));
    }
    ++compiled_updates_;
    start_effects();
    return std::nullopt;
}

std::optional<Diagnostic> Instance::settle(std::size_t max_rounds) {
    for (std::size_t round = 0; round < max_rounds; ++round) {
        if (auto failed = flush()) {
            return failed;
        }
        if (!dirty_) {
            break;
        }
    }
    return std::nullopt;
}

void Instance::transplant(ui::Node& from, ui::Node& to) {
    while (!to.children().empty()) {
        (void)to.remove_child(*to.children().front());
    }
    while (!from.children().empty()) {
        std::unique_ptr<ui::Node> child = from.remove_child(*from.children().front());
        to.add_child(std::move(child));
    }
}

void Instance::mount_into(ui::Node& host) {
    if (root_ != nullptr) {
        transplant(*root_, host);
        root_.reset();
    }
    external_root_ = &host;
}

void Instance::unmount() noexcept {
    external_root_ = nullptr;
}

std::optional<Diagnostic> Instance::flush() {
    if (!dirty_ && root_ref() != nullptr) {
        return std::nullopt;
    }
    return build();
}

ui::automation::UiSnapshot Instance::snapshot() const {
    if (root_ref() == nullptr) {
        return {};
    }
    auto taken = ui::automation::snapshot_scene(*root_ref());
    return taken ? std::move(*taken) : ui::automation::UiSnapshot{};
}

std::string Instance::snapshot_json() const {
    return ui::automation::snapshot_to_json(snapshot());
}

std::size_t Instance::scene_bytes_estimate() const {
    std::size_t total = nodes_ * sizeof(ui::Node);
    for (const std::string& text : strings_) {
        total += sizeof(std::string) + text.size();
    }
    return total;
}

void Instance::on_service_call(void* context, const std::string& target, const std::string& method,
                               const std::vector<eval::Value>& args) {
    auto* self = static_cast<Instance*>(context);
    // ADR-122 decision 4: `onAction(name, payload)` lowers to this synthetic service target
    // (src/compiler/lowering handler_control.cpp). It carries no manifest and no grant: it is the
    // one host callback the sandbox exposes, and the host's lambda owns what it means.
    if (target == "svc::genui.onAction" && method == "action") {
        if (self->options_.host_action) {
            const eval::Value name =
                !args.empty() ? args.front() : eval::Value::of_string(std::string());
            const eval::Value payload = args.size() > 1 ? args[1] : eval::Value::null();
            self->options_.host_action(
                name.as_string() != nullptr ? *name.as_string() : std::string(), payload);
        }
        return;
    }
    if (self->options_.channel != nullptr) {
        self->options_.channel->on_call(*self, target, method, args);
    }
}

bool Instance::run_actions(std::size_t frame, std::span<const ir::Action> actions,
                           eval::Scope* scope) {
    // An `async` handler is a task (ADR-124): the evaluator alone would skip its awaits.
    if (tasks_.start_handler(*frames_[frame].component, *frames_[frame].scope, actions, scope)) {
        return true;
    }
    CallContext context{this, frame, active_call_};
    active_call_ = &context;
    evaluator_.set_prop_call_sink(&Instance::on_prop_call, &context);
    const bool ok =
        evaluator_.run(actions, scope != nullptr ? *scope : *frames_[frame].scope).has_value();
    active_call_ = context.outer;
    evaluator_.set_prop_call_sink(context.outer != nullptr ? &Instance::on_prop_call : nullptr,
                                  context.outer);
    return ok;
}

// A `callProp` in a callee's handler runs the caller's handler bound to that prop, in the caller's
// frame, with the loop names it captured when the instance was built.
void Instance::on_prop_call(void* context, const std::string& target, bool has_payload) {
    auto* const call = static_cast<CallContext*>(context);
    Instance& self = *call->instance;
    const cli::SceneInstanceFrame& frame = self.frames_[call->frame];
    constexpr std::string_view kPrefix = "prop::";
    const std::string prop = target.rfind(kPrefix, 0) == 0 ? target.substr(kPrefix.size()) : target;
    const auto bound = frame.callbacks.find(prop);
    if (bound == frame.callbacks.end()) {
        return;
    }
    const std::vector<ir::Param>* params = nullptr;
    const std::vector<ir::Action>* actions = nullptr;
    const cli::SceneInstanceFrame& caller = self.frames_[frame.parent];
    if (!cli::resolve_body(self.unit_->module, *caller.component, bound->second, params, actions)) {
        self.unrun_.push_back(bound->second);
        return;
    }
    // Scalar values (`(checked: bool) => ...`, #1069, ADR-162) bind to the handler's parameters in
    // order; the handler may take a prefix of them. A record payload (`TextChangeEvent`) would
    // need the event the evaluator has no value for: the evaluator reports no payload for it, so
    // the handler is unrun, as in the preview session.
    const std::vector<eval::Value> payload = std::exchange(self.payload_, {});
    const std::size_t wanted = params != nullptr ? params->size() : 0;
    if ((has_payload && (payload.empty() || wanted > payload.size())) ||
        (!has_payload && wanted != 0)) {
        self.unrun_.push_back(bound->second);
        return;
    }
    eval::Scope& caller_scope = *caller.scope;
    std::vector<std::pair<std::string, std::optional<eval::Value>>> shadowed;
    for (std::size_t i = 0; i < wanted; ++i) {
        const std::string& name = (*params)[i].name;
        const auto previous = caller_scope.find(name);
        shadowed.emplace_back(name, previous != caller_scope.end()
                                        ? std::optional<eval::Value>(previous->second)
                                        : std::nullopt);
        caller_scope[name] = payload[i];
    }
    if (const auto captured = frame.callback_captures.find(prop);
        captured != frame.callback_captures.end()) {
        for (const auto& [name, value] : captured->second) {
            const auto previous = caller_scope.find(name);
            shadowed.emplace_back(name, previous != caller_scope.end()
                                            ? std::optional<eval::Value>(previous->second)
                                            : std::nullopt);
            caller_scope[name] = value;
        }
    }
    const bool ran = self.run_actions(frame.parent, *actions);
    for (auto& [name, previous] : shadowed) {
        if (previous) {
            caller_scope[name] = std::move(*previous);
        } else {
            caller_scope.erase(name);
        }
    }
    if (ran) {
        self.ran_.push_back(bound->second);
        self.dirty_ = true;
    } else {
        self.unrun_.push_back(bound->second);
    }
}

ClickResult Instance::click(std::string_view label, std::size_t nth) {
    if (root_ref() == nullptr) {
        return {};
    }
    const ui::automation::UiSnapshot taken = snapshot();
    std::size_t seen = 0;
    for (const ui::automation::UiSnapshotNode& node : taken.nodes) {
        if (node.name != label && node.text != label) {
            continue;
        }
        const bool handles = std::ranges::any_of(handlers_, [&](const auto& handler) {
            return handler.automation_id == node.ui_id && handler.event == "onClick";
        });
        if (handles && seen++ == nth) {
            return press(node.ui_id);
        }
    }
    return {};
}

ClickResult Instance::press(std::uint64_t target) {
    ClickResult result;
    if (root_ref() == nullptr || target == 0) {
        return result;
    }
    const bool handles = std::ranges::any_of(handlers_, [&](const auto& handler) {
        return handler.automation_id == target && handler.event == "onClick";
    });
    if (!handles) {
        return result;
    }
    result.found = true;
    ran_.clear();
    unrun_.clear();
    evaluator_.reset_steps();
    for (const auto& handler : handlers_) {
        if (handler.automation_id != target || handler.event != "onClick") {
            continue;
        }
        const ir::Component& owner = *frames_[handler.frame].component;
        const std::vector<ir::Param>* params = nullptr;
        const std::vector<ir::Action>* actions = nullptr;
        if (!cli::resolve_body(unit_->module, owner, handler.handler, params, actions) ||
            actions == nullptr) {
            unrun_.push_back(handler.handler);
            continue;
        }
        if (params != nullptr && !params->empty() &&
            !eval::runs_without_payload(*actions, params->front().name)) {
            unrun_.push_back(handler.handler); // a payload parameter has no record value to bind
            continue;
        }
        eval::Scope& frame_scope = *frames_[handler.frame].scope;
        eval::Scope with_captures = frame_scope;
        for (const auto& [name, value] : handler.captures) {
            with_captures[name] = value;
        }
        if (!run_actions(handler.frame, *actions, &with_captures)) {
            unrun_.push_back(handler.handler);
            result.error = diag("GENUI_HANDLER", "handler",
                                "handler " + handler.handler + " failed or hit the budget");
            continue;
        }
        for (auto& [key, value] : frame_scope) {
            const auto found = with_captures.find(key);
            if (found != with_captures.end()) {
                value = std::move(found->second);
            }
        }
        ran_.push_back(handler.handler);
        dirty_ = true;
    }
    result.ran = ran_;
    result.unrun = unrun_;
    if (options_.channel != nullptr) {
        options_.channel->sync(*this);
    }
    if (auto failed = settle()) {
        result.error = std::move(failed);
    }
    return result;
}

} // namespace tessera::genui_spike
