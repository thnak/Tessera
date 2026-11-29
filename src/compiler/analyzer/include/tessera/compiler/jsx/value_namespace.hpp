// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/jsx/ast.hpp"

#include <map>
#include <string>
#include <vector>

// ADR-058 typing rule 1 (#547, #1034): a string `enum` or an `as const` object of literals is a
// value namespace, and `Color.Red` is replaced by its literal at parse time. This header is the
// shape of one, so a namespace declared in one file can be carried to the files that import it.
namespace tessera::compiler::jsx {

struct NamespaceMember {
    std::string name;
    ExprKind kind = ExprKind::String;
    std::string text;
    double number = 0.0;
};

// Namespace name (the local name, for an import) to its members in declaration order.
using NamespaceTable = std::map<std::string, std::vector<NamespaceMember>>;

// A namespace a module declares; `exported` says whether another file can import it.
struct ValueNamespace {
    std::string name;
    bool exported = false;
    std::vector<NamespaceMember> members;
};

} // namespace tessera::compiler::jsx
