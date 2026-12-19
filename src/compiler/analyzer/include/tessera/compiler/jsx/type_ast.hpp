// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/jsx/source_map.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// Type syntax of docs/specs/jsx-subset-v1.md section 5. Types are parsed so source looks like
// TypeScript and later lowering can pick IR types; nothing here type-checks.
namespace tessera::compiler::jsx {

struct TypeNode;
using TypePtr = std::unique_ptr<TypeNode>;

// One declared type parameter of a generic alias or component (`type Column<Row> = ...`,
// `function Table<Row extends Record<string, int>>(...)`). `constraint` is the optional
// `extends` bound; it is parsed so the declaration reads like TypeScript, but this subset has no
// type checking, so it never changes lowering.
struct TypeParam {
    std::string name;
    Span span;
    TypePtr constraint;
};

enum class TypeKind : std::uint8_t {
    Name,          // text = name (`int`, `Props`, `null`); children = generic arguments
    StringLiteral, // text = decoded contents
    Array,         // children = [element]
    Union,         // children = alternatives
    Object,        // members
    Function,      // param_names; children = parameter types followed by the return type
    Intersection,  // children = the intersected types; expanded to one Object at module level
    // ADR-140 section 2 (interpreted tier only): a heterogeneous tuple `[T1, T2]`. Homogeneous
    // tuples keep normalizing to T[] in both tiers.
    Tuple, // children = element types in order
    // ADR-140 section 2 (interpreted tier only): a user type guard return type `v is T`. `text`
    // is the parameter name, `children[0]` the target type.
    Predicate,
};

struct TypeMember {
    std::string name;
    bool optional = false;
    Span span;
    TypePtr type;
};

struct TypeNode {
    // Out of line for the same reason as Expr (ast.cpp, issue #1893).
    TypeNode() = default;
    ~TypeNode();
    TypeNode(const TypeNode&) = default;
    TypeNode(TypeNode&&) = default;
    TypeNode& operator=(const TypeNode&) = default;
    TypeNode& operator=(TypeNode&&) = default;

    TypeKind kind = TypeKind::Name;
    Span span;
    std::uint32_t height = 1; // bounded by Limits::max_nesting_depth like every AST node
    std::string text;
    std::vector<TypePtr> children;
    std::vector<TypeMember> members;
    std::vector<std::string> param_names;
};

} // namespace tessera::compiler::jsx
