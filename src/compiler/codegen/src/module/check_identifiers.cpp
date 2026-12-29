// SPDX-License-Identifier: MIT

#include "module/check_identifiers.hpp"

#include <algorithm>
#include <array>
#include <string_view>

namespace tessera::compiler::codegen::internal {
namespace {

// The C++23 keywords and alternative tokens that are legal TypeScript binding or property names.
// The words reserved in both languages (`class`, `new`, `this`, ...) never reach the IR.
constexpr std::array<std::string_view, 62> kKeywords = {"alignas",
                                                        "alignof",
                                                        "and",
                                                        "and_eq",
                                                        "asm",
                                                        "auto",
                                                        "bitand",
                                                        "bitor",
                                                        "bool",
                                                        "char",
                                                        "char8_t",
                                                        "char16_t",
                                                        "char32_t",
                                                        "compl",
                                                        "concept",
                                                        "consteval",
                                                        "constexpr",
                                                        "constinit",
                                                        "const_cast",
                                                        "co_await",
                                                        "co_return",
                                                        "co_yield",
                                                        "decltype",
                                                        "double",
                                                        "dynamic_cast",
                                                        "explicit",
                                                        "extern",
                                                        "float",
                                                        "friend",
                                                        "goto",
                                                        "inline",
                                                        "int",
                                                        "long",
                                                        "mutable",
                                                        "namespace",
                                                        "noexcept",
                                                        "not",
                                                        "not_eq",
                                                        "nullptr",
                                                        "operator",
                                                        "or",
                                                        "or_eq",
                                                        "register",
                                                        "reinterpret_cast",
                                                        "requires",
                                                        "short",
                                                        "signed",
                                                        "sizeof",
                                                        "static_assert",
                                                        "static_cast",
                                                        "struct",
                                                        "template",
                                                        "thread_local",
                                                        "typedef",
                                                        "typeid",
                                                        "typename",
                                                        "union",
                                                        "unsigned",
                                                        "using",
                                                        "virtual",
                                                        "wchar_t",
                                                        "xor"};

std::string check(std::string_view name, std::string_view what, std::string_view where) {
    if (std::ranges::find(kKeywords, name) == kKeywords.end()) {
        return {};
    }
    return "TESSERA_CODEGEN_UNSUPPORTED: " + std::string(what) + " `" + std::string(name) +
           "` of `" + std::string(where) +
           "` is a C++ keyword, so the generated code cannot name it; rename it";
}

std::string check_node(const ir::Node& node, std::string_view component) {
    if (node.loop) {
        if (std::string error = check(node.loop->item, "list item", component); !error.empty()) {
            return error;
        }
        if (std::string error = check(node.loop->index, "list index", component); !error.empty()) {
            return error;
        }
    }
    for (const ir::Node& child : node.children) {
        if (std::string error = check_node(child, component); !error.empty()) {
            return error;
        }
    }
    return {};
}

} // namespace

std::string keyword_identifier(const ir::IrModule& module) {
    for (const ir::RecordType& record : module.types) {
        for (const ir::RecordMember& member : record.members) {
            if (std::string error = check(member.name, "record field", record.name);
                !error.empty()) {
                return error;
            }
        }
    }
    for (const ir::Component& component : module.components) {
        for (const ir::Prop& prop : component.props) {
            // A callback prop is stored and set under a prefixed name, so a keyword is fine there.
            if (prop.type.starts_with("callback")) {
                continue;
            }
            if (std::string error = check(prop.name, "prop", component.name); !error.empty()) {
                return error;
            }
        }
        for (const ir::State& state : component.state) {
            if (std::string error = check(state.name, "state", component.name); !error.empty()) {
                return error;
            }
        }
        if (std::string error = check_node(component.root, component.name); !error.empty()) {
            return error;
        }
    }
    return {};
}

} // namespace tessera::compiler::codegen::internal
