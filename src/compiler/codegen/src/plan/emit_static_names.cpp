// SPDX-License-Identifier: MIT

#include "core/emit_common.hpp"
#include "emit_aria_constants.hpp"
#include "emit_multi_root.hpp"
#include "emit_static_names.hpp"
#include "expr/emit_expr.hpp"
#include "tessera/compiler/spelling.hpp"

#include <algorithm>
#include <cstddef>
#include <map>
#include <set>

namespace tessera::compiler::codegen::internal {
namespace {

// `kMaxMetadataBytes` and `kMaxClassListBytes` of the scene node
// (include/tessera/ui/scene/node_metadata.hpp).
constexpr std::size_t kMaxNameBytes = 256;
constexpr std::size_t kMaxClassBytes = 4096;
constexpr std::uint32_t kStaticBit = 0x80000000U;
constexpr std::uint32_t kSymbolSeed = 2166136261U;
constexpr std::uint32_t kClassSeed = 0x9E3779B9U;

std::uint32_t fnv1a31(std::string_view text, std::uint32_t seed) {
    std::uint32_t hash = seed;
    for (const char c : text) {
        hash ^= static_cast<std::uint8_t>(c);
        hash *= 16777619U;
    }
    return hash & ~kStaticBit;
}

bool blank(std::string_view text) {
    return std::ranges::all_of(text, [](char c) {
        return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
    });
}

bool is_space(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

std::vector<std::string> tokens_of(std::string_view text) {
    std::vector<std::string> tokens;
    for (std::size_t i = 0; i < text.size();) {
        while (i < text.size() && is_space(text[i])) {
            ++i;
        }
        const std::size_t begin = i;
        while (i < text.size() && !is_space(text[i])) {
            ++i;
        }
        if (i > begin) {
            tokens.emplace_back(text.substr(begin, i - begin));
        }
    }
    return tokens;
}

void collect(const ir::IrModule& module, const ir::Node& node, bool in_template,
             std::set<std::string>& classes, std::set<std::string>& ids,
             std::set<std::string>& tags, std::set<std::string>& components,
             std::set<std::string>& roles) {
    in_template = in_template || node.loop.has_value();
    if (node.kind == ir::NodeKind::Component && !instance_root_shape(&module, node).multi) {
        // A multi-root instance has no host node and never calls `set_component_name` (ADR-133),
        // so its component name is not a name of this component's table.
        for (const ir::Component& target : module.components) {
            if (target.id == node.component) {
                if (static_id_text(target.name)) {
                    components.emplace(target.name);
                }
                break;
            }
        }
    }
    if (node.kind != ir::NodeKind::Component && node.kind != ir::NodeKind::Slot) {
        if (const auto it = node.props.find("className"); it != node.props.end()) {
            const auto text = literal_string(it->second.get());
            if (text && static_class_text(*text)) {
                classes.emplace(*text);
            } else if (!text && !in_template) {
                // A closed dynamic class: every value it can take is a known handle.
                if (const auto values = closed_class_values(*it->second)) {
                    for (const std::string& value : *values) {
                        if (static_class_text(value)) {
                            classes.insert(value);
                        }
                    }
                }
            }
        }
        if (const auto it = node.props.find("id"); it != node.props.end()) {
            const auto text = literal_string(it->second.get());
            if (text && static_id_text(*text)) {
                ids.emplace(*text);
            }
        }
        // The alias tag and the `part` list are written as constants too (emit_element_metadata):
        // the tag is a symbol, the part list is a class-list handle like `className`.
        if (const auto it = node.props.find("tag"); it != node.props.end()) {
            const auto text = literal_string(it->second.get());
            if (text && static_id_text(*text)) {
                tags.emplace(*text);
            }
        }
        if (const auto it = node.props.find("part"); it != node.props.end()) {
            const auto text = literal_string(it->second.get());
            if (text && static_class_text(*text)) {
                classes.emplace(*text);
            }
        }
        if (const auto it = node.props.find("role"); it != node.props.end()) {
            const auto text = literal_string(it->second.get());
            if (text && aria_role_uses_static_symbol(*text)) {
                roles.emplace(*text);
            }
        }
    }
    for (const ir::Node& child : node.children) {
        collect(module, child, in_template, classes, ids, tags, components, roles);
    }
    if (node.fallback) {
        collect(module, *node.fallback, in_template, classes, ids, tags, components, roles);
    }
    if (node.item_template) {
        collect(module, *node.item_template, true, classes, ids, tags, components, roles);
    }
}

// One piece of a closed class expression: fixed text, or a choice between two fixed texts.
struct ClosedTerm {
    const ir::Expr* test = nullptr; // null: fixed text `then_text`
    std::string then_text;
    std::string else_text;
};

constexpr std::size_t kMaxClosedChoices = 4; // 16 values at most

std::optional<std::string> literal_text_of(const ir::Expr* expr) {
    if (const auto text = literal_string(expr)) {
        return std::string(*text);
    }
    return std::nullopt;
}

// The terms of a class expression whose every value is known, or nullopt when it is open.
std::optional<std::vector<ClosedTerm>> closed_terms(const ir::Expr& expr) {
    const auto term_of = [](const ir::Expr& part) -> std::optional<ClosedTerm> {
        if (const auto text = literal_text_of(&part)) {
            return ClosedTerm{nullptr, *text, {}};
        }
        if (part.kind == ir::ExprKind::Conditional && part.operands.size() == 3) {
            const auto then_text = literal_text_of(part.operands[1].get());
            const auto else_text = literal_text_of(part.operands[2].get());
            if (then_text && else_text) {
                return ClosedTerm{part.operands[0].get(), *then_text, *else_text};
            }
        }
        return std::nullopt;
    };
    std::vector<ClosedTerm> terms;
    if (expr.kind == ir::ExprKind::Template) {
        for (const ir::TemplatePart& part : expr.parts) {
            if (part.expr == nullptr) {
                terms.push_back(ClosedTerm{nullptr, part.text, {}});
            } else if (auto term = term_of(*part.expr)) {
                terms.push_back(std::move(*term));
            } else {
                return std::nullopt;
            }
        }
    } else if (auto term = term_of(expr)) {
        terms.push_back(std::move(*term));
    } else {
        return std::nullopt;
    }
    const auto choices = static_cast<std::size_t>(
        std::ranges::count_if(terms, [](const ClosedTerm& term) { return term.test != nullptr; }));
    if (choices > kMaxClosedChoices) {
        return std::nullopt;
    }
    return terms;
}

std::string quoted(std::string_view text) {
    return "\"" + spelling::escape_cpp_string(text) + "\"";
}

} // namespace

std::optional<std::vector<std::string>> closed_class_values(const ir::Expr& expr) {
    const auto terms = closed_terms(expr);
    if (!terms) {
        return std::nullopt;
    }
    std::vector<std::string> values{std::string()};
    for (const ClosedTerm& term : *terms) {
        std::vector<std::string> next;
        for (const std::string& prefix : values) {
            next.push_back(prefix + term.then_text);
            if (term.test != nullptr) {
                next.push_back(prefix + term.else_text);
            }
        }
        values = std::move(next);
    }
    if (std::ranges::any_of(values,
                            [](const std::string& v) { return v.size() > kMaxClassBytes; })) {
        return std::nullopt;
    }
    return values;
}

namespace {

std::string choice_from(const std::vector<ClosedTerm>& terms, std::size_t index,
                        const std::string& prefix, const std::vector<std::string>& tests) {
    if (index == terms.size()) {
        return static_class_expr(prefix);
    }
    const ClosedTerm& term = terms[index];
    if (term.test == nullptr) {
        return choice_from(terms, index + 1, prefix + term.then_text, tests);
    }
    std::size_t test_index = 0;
    for (std::size_t i = 0; i < index; ++i) {
        test_index += terms[i].test != nullptr ? 1 : 0;
    }
    return "(" + tests[test_index] + ") ? " +
           choice_from(terms, index + 1, prefix + term.then_text, tests) + " : " +
           choice_from(terms, index + 1, prefix + term.else_text, tests);
}

} // namespace

std::optional<std::string> closed_class_choice(const ir::Expr& expr, const ir::Component& component,
                                               std::string& error) {
    const auto terms = closed_terms(expr);
    if (!terms || !closed_class_values(expr)) {
        return std::nullopt;
    }
    std::vector<std::string> tests;
    for (const ClosedTerm& term : *terms) {
        if (term.test != nullptr) {
            ExprEmission test = emit_expr(*term.test, component);
            if (!test.error.empty()) {
                error = test.error;
                return std::nullopt;
            }
            tests.push_back(std::move(test.text));
        }
    }
    return choice_from(*terms, 0, std::string(), tests);
}

bool static_class_text(std::string_view text) {
    return !blank(text) && text.size() <= kMaxClassBytes;
}

bool static_id_text(std::string_view text) {
    return !text.empty() && text.size() <= kMaxNameBytes;
}

std::string static_class_expr(std::string_view text) {
    return "tessera::ui::style::kClassList<" + quoted(text) + ">";
}

std::string static_symbol_expr(std::string_view text) {
    return "tessera::ui::style::kSymbol<" + quoted(text) + ">";
}

std::uint32_t static_symbol_hash(std::string_view name) {
    return kStaticBit | fnv1a31(name, kSymbolSeed);
}

std::uint32_t static_class_hash(std::string_view text) {
    return kStaticBit | fnv1a31(text, kClassSeed);
}

StaticNames collect_static_names(const ir::IrModule& module, const ir::Component& component) {
    std::set<std::string> classes;
    std::set<std::string> ids;
    std::set<std::string> tags;
    std::set<std::string> components;
    std::set<std::string> roles;
    collect(module, component.root, false, classes, ids, tags, components, roles);
    return StaticNames{std::vector<std::string>(classes.begin(), classes.end()),
                       std::vector<std::string>(ids.begin(), ids.end()),
                       std::vector<std::string>(tags.begin(), tags.end()),
                       std::vector<std::string>(components.begin(), components.end()),
                       std::vector<std::string>(roles.begin(), roles.end())};
}

std::string static_name_collision(const ir::IrModule& module) {
    std::map<std::uint32_t, std::string> symbol_owner;
    std::map<std::uint32_t, std::string> class_owner;
    auto claim = [](std::map<std::uint32_t, std::string>& owner, std::uint32_t id,
                    const std::string& name, const char* kind) -> std::string {
        const auto [it, added] = owner.emplace(id, name);
        if (!added && it->second != name) {
            return std::string("TESSERA_CODEGEN_NAME_COLLISION: the ") + kind + " `" + it->second +
                   "` and `" + name +
                   "` have the same 31-bit build-time id; rename one of them (ADR-120)";
        }
        return {};
    };
    for (const ir::Component& component : module.components) {
        const StaticNames names = collect_static_names(module, component);
        for (const std::string& text : names.class_lists) {
            if (auto error = claim(class_owner, static_class_hash(text), text, "class list");
                !error.empty()) {
                return error;
            }
            for (const std::string& token : tokens_of(text)) {
                if (auto error =
                        claim(symbol_owner, static_symbol_hash(token), token, "class name");
                    !error.empty()) {
                    return error;
                }
            }
        }
        for (const std::string& id : names.ids) {
            if (auto error = claim(symbol_owner, static_symbol_hash(id), id, "id");
                !error.empty()) {
                return error;
            }
        }
        for (const std::string& tag : names.tags) {
            if (auto error = claim(symbol_owner, static_symbol_hash(tag), tag, "tag");
                !error.empty()) {
                return error;
            }
        }
        for (const std::string& name : names.components) {
            if (auto error = claim(symbol_owner, static_symbol_hash(name), name, "component name");
                !error.empty()) {
                return error;
            }
        }
        for (const std::string& name : names.roles) {
            if (auto error = claim(symbol_owner, static_symbol_hash(name), name, "role");
                !error.empty()) {
                return error;
            }
        }
    }
    return {};
}

void emit_static_names_block(CppWriter& writer, const ir::IrModule& module,
                             const ir::Component& component) {
    const StaticNames names = collect_static_names(module, component);
    if (names.empty()) {
        return;
    }
    const std::string_view module_name = module.name;
    const std::string_view component_name = component.name;
    // Every symbol the component holds: each class or part token, each id, each tag and each
    // component name it instantiates, sorted and unique.
    std::set<std::string> symbol_names(names.ids.begin(), names.ids.end());
    symbol_names.insert(names.tags.begin(), names.tags.end());
    symbol_names.insert(names.components.begin(), names.components.end());
    symbol_names.insert(names.roles.begin(), names.roles.end());
    for (const std::string& text : names.class_lists) {
        for (std::string& token : tokens_of(text)) {
            symbol_names.insert(std::move(token));
        }
    }
    writer.line("// Build-time names of " + std::string(component_name) +
                " (ADR-120): its literal class lists and ids as constants, and the tables the");
    writer.line("// process registry reads, so setting them neither interns nor allocates.");
    writer.line("#include \"tessera/foundation/value/static_names.hpp\"");
    writer.line("#include <array>");
    writer.open("namespace " + std::string(module_name) + "::gen::static_names_" +
                std::string(component_name));
    std::size_t index = 0;
    std::vector<std::string> token_arrays;
    for (const std::string& text : names.class_lists) {
        const std::vector<std::string> tokens = tokens_of(text);
        std::string line = "inline constexpr std::array<tessera::ui::style::Symbol, " +
                           std::to_string(tokens.size()) + "> kTokens" + std::to_string(index) +
                           " = {";
        for (std::size_t i = 0; i < tokens.size(); ++i) {
            line += (i == 0 ? "" : ", ") + static_symbol_expr(tokens[i]);
        }
        writer.line(line + "};");
        ++index;
    }
    if (!symbol_names.empty()) {
        writer.line("inline constexpr std::array<tessera::ui::style::StaticSymbolEntry, " +
                    std::to_string(symbol_names.size()) + "> kSymbols = {{");
        ++writer.indent;
        for (const std::string& name : symbol_names) {
            writer.line("{" + quoted(name) + ", " + static_symbol_expr(name) + "},");
        }
        --writer.indent;
        writer.line("}};");
    } else {
        writer.line(
            "inline constexpr std::array<tessera::ui::style::StaticSymbolEntry, 0> kSymbols{};");
    }
    if (!names.class_lists.empty()) {
        writer.line("inline constexpr std::array<tessera::ui::style::StaticClassListEntry, " +
                    std::to_string(names.class_lists.size()) + "> kClassLists = {{");
        ++writer.indent;
        for (std::size_t i = 0; i < names.class_lists.size(); ++i) {
            writer.line("{" + quoted(names.class_lists[i]) + ", " +
                        static_class_expr(names.class_lists[i]) + ", kTokens" + std::to_string(i) +
                        "},");
        }
        --writer.indent;
        writer.line("}};");
    } else {
        writer.line("inline constexpr std::array<tessera::ui::style::StaticClassListEntry, 0> "
                    "kClassLists{};");
    }
    writer.line("inline const bool kInstalled =");
    writer.line(
        "    tessera::ui::style::install_static_names_or_terminate(kSymbols, kClassLists);");
    writer.close(" // namespace " + std::string(module_name) + "::gen::static_names_" +
                 std::string(component_name));
    writer.line("");
}

} // namespace tessera::compiler::codegen::internal
