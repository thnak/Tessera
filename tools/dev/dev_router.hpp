// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/appfw/navigation_route.hpp"
#include "tessera/compiler/ir/module.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The route stack of a dev session. The route table of a native app is data in its C++ composition
// root, which the interpreter does not run, so it is derived from the program instead: the patterns
// its `<Route path>` elements compare the active route with. Matching and params are the navigation
// module's own (`appfw::RouteTable`); guards, loaders and deep-link hosts are not modelled.
namespace tessera::dev {

namespace ir = tessera::compiler::ir;

// Every pattern the program compares `RouterService.pattern` with, in first-seen order.
[[nodiscard]] std::vector<std::string> route_patterns(const ir::IrModule& module);

class DevRouter {
public:
    // Rebuilds the table for a new program. The history is kept.
    void load(const ir::IrModule& module);

    [[nodiscard]] const std::vector<std::string>& patterns() const noexcept {
        return patterns_;
    }
    [[nodiscard]] const std::vector<std::string>& history() const noexcept {
        return history_;
    }
    // Replaces the whole stack (start-up route, a loaded snapshot).
    void reset(std::vector<std::string> history);
    void push(std::string_view path);
    void replace(std::string_view path);
    // False at the root.
    bool back();
    // False when nothing was popped since the last push.
    bool forward();

    // The active location without its query, the pattern it matches (empty: none), and one param
    // or query value of it.
    [[nodiscard]] std::string pathname() const;
    [[nodiscard]] std::string pattern() const;
    [[nodiscard]] std::string param(std::string_view name) const;
    [[nodiscard]] std::string query(std::string_view name) const;

private:
    [[nodiscard]] std::optional<tessera::appfw::RouteMatch> match() const;

    std::vector<std::string> patterns_;
    std::optional<tessera::appfw::RouteTable> table_;
    std::vector<std::string> history_{"/"};
    std::vector<std::string> forward_;
};

} // namespace tessera::dev
