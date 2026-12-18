// SPDX-License-Identifier: MIT

// Reference scans and handler reachability for the `dead-hooks` pass (issue #1559 item 4). The
// scanner is deliberately conservative: only proven state reads, handler references and mutation
// calls are collected, and developer-owned `bind::` surfaces are kept whole by the pass.

#pragma once

#include "tessera/compiler/ir/module.hpp"

#include <span>
#include <string>
#include <unordered_set>

namespace tessera::compiler::ir::optimize::internal {

struct ScanSink {
    std::unordered_set<std::string>* state_reads = nullptr;
    std::unordered_set<std::string>* state_pins = nullptr;
    std::unordered_set<std::string>* handler_refs = nullptr;
    std::unordered_set<std::string>* mutation_refs = nullptr;
};

// Visits every expression under `expr` and records what it reads, pins or names.
void scan_expr(const Expr* expr, ScanSink sink);

// Visits every action (and its nested branch lists).
void scan_actions(const std::vector<Action>& actions, ScanSink sink);

// Visits a node tree.
void scan_node(const Node& node, ScanSink sink);

struct HandlerGraph {
    std::unordered_set<std::string> reachable;
    std::unordered_set<std::string> called_mutations;
};

// Least fixed point of which handlers can run and which mutations can be called, starting from
// every external reference (node events, effects, behaviors, dispatch tables, callback props and
// binding previews). `keep_all_mutations` keeps every mutation's completion callbacks reachable,
// for a component whose bindings cannot be rewritten.
[[nodiscard]] HandlerGraph analyze_handlers(const Component& component,
                                            std::span<const Binding> bindings,
                                            bool keep_all_mutations);

// State cells read anywhere in the component, and cells pinned by a side effect that cannot be
// removed (persistence, a reducer dispatch, a clock timer, a kept mutation's internal cells).
struct StateFacts {
    std::unordered_set<std::string> reads;
    std::unordered_set<std::string> pins;
};

[[nodiscard]] StateFacts analyze_state(const Component& component,
                                       std::span<const Binding> bindings);

// Removes dead-state writes and action lists that became empty; true when anything changed.
// `removed_states` holds every state id already dropped by the pass.
[[nodiscard]] bool prune_actions(std::vector<Action>& actions,
                                 const std::unordered_set<std::string>& removed_states);

} // namespace tessera::compiler::ir::optimize::internal
