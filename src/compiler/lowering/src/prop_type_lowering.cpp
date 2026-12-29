// SPDX-License-Identifier: MIT

// Slice 4: the written-type to IR v1 type mapping of a declared prop (ir-v1.md section 2).
// Split out of prop_records.cpp at the file-size limit.

#include "hook_lowering_internal.hpp"
#include "prop_type_internal.hpp"
#include "tessera/compiler/ir/numeric_types.hpp"
#include "tessera/compiler/ir/types.hpp"

#include <optional>
#include <string>

namespace tessera::compiler::lowering::internal {
namespace {

bool is_void_name(const jsx::TypeNode& type) {
    return type.kind == jsx::TypeKind::Name && type.children.empty() && type.text == "void";
}

bool is_null_name(const jsx::TypeNode& type) {
    return type.kind == jsx::TypeKind::Name && type.children.empty() &&
           (type.text == "null" || type.text == "undefined");
}

std::optional<std::string> prop_type_lowering(const jsx::TypeNode& type,
                                              const AnonymousRecords* anonymous,
                                              jsx::Tier tier = jsx::Tier::Compiled);

// A list element of a value prop: the V1 list holds printable primitive values, never a slot,
// callback or nullable value (ir-v1 section 2).
std::optional<std::string> lower_list_element(const jsx::TypeNode& type,
                                              const AnonymousRecords* anonymous,
                                              jsx::Tier tier = jsx::Tier::Compiled) {
    const std::optional<std::string> element = prop_type_lowering(type, anonymous, tier);
    if (!element || *element == "children" || *element == "callback" ||
        element->rfind("optional<", 0) == 0) {
        return std::nullopt;
    }
    return element;
}

// `(a: T1, b: T2) => void` with two to four scalar parameters (ADR-162); nullopt for any other
// function type.
std::optional<std::string> lower_multi_callback(const jsx::TypeNode& type,
                                                const AnonymousRecords* anonymous, jsx::Tier tier) {
    const std::size_t count = type.param_names.size();
    if (count < 2 || count > ir::kMaxCallbackParams || type.children.size() != count + 1 ||
        !type.children.back() || !is_void_name(*type.children.back())) {
        return std::nullopt;
    }
    std::string out = "callback<";
    for (std::size_t i = 0; i < count; ++i) {
        if (!type.children[i]) {
            return std::nullopt;
        }
        const std::optional<std::string> param =
            prop_type_lowering(*type.children[i], anonymous, tier);
        if (!param || !ir::is_callback_scalar(*param)) {
            return std::nullopt;
        }
        out += (i == 0 ? "" : ",") + *param;
    }
    return out + ">";
}

// The written type -> IR v1 type mapping for one prop. `nullopt` means the V1 type list cannot
// represent it; the caller reports the prop and the source spelling, never drops it.
std::optional<std::string> prop_type_lowering(const jsx::TypeNode& type,
                                              const AnonymousRecords* anonymous, jsx::Tier tier) {
    switch (type.kind) {
    case jsx::TypeKind::Name:
        // ADR-111 item 4 / issue #1884: `Record<K, V>` / `Map<K, V>` with a string or
        // string-literal-union key is the keyed collection `map<string,V>`.
        if ((type.text == "Record" || type.text == "Map" || type.text == "ReadonlyMap") &&
            type.children.size() == 2 && type.children[0] && type.children[1]) {
            const std::optional<std::string> key =
                prop_type_lowering(*type.children[0], anonymous, tier);
            const std::optional<std::string> value =
                prop_type_lowering(*type.children[1], anonymous, tier);
            if (key && *key == "string" && value && *value != "children" && *value != "callback" &&
                value->rfind("optional<", 0) != 0) {
                return "map<string," + *value + ">";
            }
            return std::nullopt;
        }
        if (!type.children.empty() || type.text.empty()) {
            return std::nullopt; // a generic type (`Array<T>`, `Foo<T>`) has no V1 spelling
        }
        if (type.text == "Children" || type.text == "children") {
            return std::string("children");
        }
        // ADR-131: the React element types are a named slot (`ReactNode[]` an indexed one).
        if (type.text == "ReactNode" || type.text == "React.ReactNode" ||
            type.text == "ReactElement" || type.text == "React.ReactElement" ||
            type.text == "JSX.Element") {
            return std::string("element");
        }
        if (type.text == "boolean" || type.text == "bool") {
            return std::string("bool");
        }
        if (type.text == "int" || ir::is_floating_type(type.text) || type.text == "string" ||
            type.text == "color" || type.text == "length" || type.text == "node_ref") {
            return type.text;
        }
        if (type.text == "number" || type.text == "null" || type.text == "undefined" ||
            type.text == "void") {
            return std::nullopt;
        }
        // A payload record (`TextChangeEvent`) or an alias name: the IR validator accepts the
        // identifier until the type table exists, which is the existing rule for written types.
        return type.text;
    case jsx::TypeKind::StringLiteral:
        return std::string("string");
    case jsx::TypeKind::Array: {
        if (type.children.size() != 1 || !type.children[0]) {
            return std::nullopt;
        }
        const std::optional<std::string> element =
            lower_list_element(*type.children[0], anonymous, tier);
        return element ? std::optional<std::string>("list<" + *element + ">") : std::nullopt;
    }
    case jsx::TypeKind::Union: {
        bool all_string_literals = !type.children.empty();
        for (const jsx::TypePtr& child : type.children) {
            all_string_literals =
                all_string_literals && child && child->kind == jsx::TypeKind::StringLiteral;
        }
        if (all_string_literals) {
            return std::string("string");
        }
        if (type.children.size() == 2 && type.children[0] && type.children[1]) {
            const jsx::TypeNode* inner = nullptr;
            if (is_null_name(*type.children[1])) {
                inner = type.children[0].get();
            } else if (is_null_name(*type.children[0])) {
                inner = type.children[1].get();
            }
            if (inner != nullptr) {
                const std::optional<std::string> value =
                    prop_type_lowering(*inner, anonymous, tier);
                if (!value) {
                    return std::nullopt;
                }
                return value->rfind("optional<", 0) == 0
                           ? value
                           : std::optional<std::string>("optional<" + *value + ">");
            }
        }
        return std::nullopt;
    }
    case jsx::TypeKind::Function: {
        // `() => void` is the payload-free callback spelling of a prop; `(e: Record) => void` is a
        // callback with one payload record (docs/specs/component-model-v1.md section 3). Any other
        // function shape needs the type table.
        if (type.children.size() == 1 && type.children[0] && is_void_name(*type.children[0])) {
            return std::string("callback");
        }
        if (type.children.size() == 2 && type.param_names.size() == 1 && type.children[0] &&
            type.children[1] && is_void_name(*type.children[1])) {
            const std::optional<std::string> payload =
                prop_type_lowering(*type.children[0], anonymous, tier);
            if (payload && (*payload == "int" || ir::is_floating_type(*payload) ||
                            *payload == "bool" || *payload == "string")) {
                return "callback<" + *payload + ">"; // a scalar payload (#1069)
            }
            if (!payload || *payload == "children" || *payload == "callback" ||
                payload->rfind("optional<", 0) == 0) {
                return std::nullopt;
            }
            return payload;
        }
        // ADR-162: two to four scalar parameters are `callback<T1,...,Tn>`.
        if (const std::optional<std::string> several =
                lower_multi_callback(type, anonymous, tier)) {
            return several;
        }
        // ADR-140 section 3.1 (#1797): a render prop or arbitrary callback function value. The
        // interpreted tier carries it as the dynamic `function` type; the compiled tier keeps the
        // callback subset above.
        if (tier == jsx::Tier::Interpreted) {
            return std::string("function");
        }
        return std::nullopt;
    }
    case jsx::TypeKind::Tuple:
        // ADR-140 section 2 (#1796): a heterogeneous tuple prop type.
        return lower_tuple_type(type);
    case jsx::TypeKind::Predicate:
    case jsx::TypeKind::Intersection:
        return std::nullopt; // expanded at module level; one left over was already reported
    case jsx::TypeKind::Object:
        // Issue #804 (owner decision): an anonymous object type in a value position names the
        // record the collection pass synthesized for it, so the prop type is that record's name.
        // A node the collection did not register (a member the IR cannot express, or a position
        // outside a props type) stays unsupported, reported by the caller with the written
        // spelling.
        if (anonymous != nullptr) {
            if (const auto found = anonymous->find(&type); found != anonymous->end()) {
                return found->second;
            }
        }
        return std::nullopt;
    }
    return std::nullopt;
}
} // namespace

std::optional<std::string> lower_prop_type(const jsx::TypeNode& type,
                                           const AnonymousRecords* anonymous, jsx::Tier tier) {
    return prop_type_lowering(type, anonymous, tier);
}

} // namespace tessera::compiler::lowering::internal
