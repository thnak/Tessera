// SPDX-License-Identifier: MIT

// See dom_queries.hpp.

#include "dom_queries.hpp"
#include "shim_ast_build.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx::dom {
namespace {

constexpr std::string_view kDom = "TESSERA_JSX_SUBSET_DOM";
constexpr std::string_view kSupported =
    "a literal selector of tags, #ids and .classes joined by a space or `>`, resolved against the "
    "JSX this component writes (docs/specs/dom-substitutes-v1.md section 3.1)";

struct Compound {
    std::string tag; // lower case, empty for any
    std::string id;
    std::vector<std::string> classes;
};

struct Selector {
    std::vector<Compound> compounds;
    std::vector<char> combinators; // ' ' or '>' between compounds[i] and compounds[i + 1]
};

bool is_name_char(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '-' || c == '_';
}

// The supported selector forms, or nullopt. No attribute, pseudo-class, sibling or list forms: each
// of them would need data the compile-time view of a template does not have.
std::optional<Selector> parse_selector(std::string_view text) {
    Selector selector;
    std::size_t i = 0;
    const auto skip_space = [&] {
        while (i < text.size() && std::isspace(static_cast<unsigned char>(text[i])) != 0) {
            ++i;
        }
    };
    skip_space();
    while (i < text.size()) {
        Compound compound;
        const std::size_t start = i;
        while (i < text.size() && (is_name_char(text[i]) || text[i] == '.' || text[i] == '#')) {
            if (text[i] == '.' || text[i] == '#') {
                const char kind = text[i++];
                const std::size_t begin = i;
                while (i < text.size() && is_name_char(text[i])) {
                    ++i;
                }
                if (i == begin) {
                    return std::nullopt;
                }
                const std::string name(text.substr(begin, i - begin));
                if (kind == '.') {
                    compound.classes.push_back(name);
                } else if (compound.id.empty()) {
                    compound.id = name;
                } else {
                    return std::nullopt;
                }
            } else {
                if (i != start) {
                    return std::nullopt; // a tag after a class or id
                }
                const std::size_t begin = i;
                while (i < text.size() && is_name_char(text[i])) {
                    ++i;
                }
                compound.tag.assign(text.substr(begin, i - begin));
                std::ranges::transform(compound.tag, compound.tag.begin(), [](char c) {
                    return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                });
            }
        }
        if (i == start) {
            return std::nullopt;
        }
        selector.compounds.push_back(std::move(compound));
        const std::size_t before = i;
        skip_space();
        if (i >= text.size()) {
            break;
        }
        char combinator = ' ';
        if (text[i] == '>') {
            combinator = '>';
            ++i;
            skip_space();
        } else if (i == before) {
            return std::nullopt; // an unsupported character
        }
        if (i >= text.size()) {
            return std::nullopt; // a trailing combinator
        }
        selector.combinators.push_back(combinator);
    }
    if (selector.compounds.empty() ||
        selector.combinators.size() + 1 != selector.compounds.size()) {
        return std::nullopt;
    }
    return selector;
}

// The literal text of an attribute, `dynamic` when it is an expression that is not a literal.
struct Attribute {
    std::optional<std::string> literal;
    bool present = false;
    bool dynamic = false;
};

Attribute attribute_of(const JsxNode& node, std::initializer_list<std::string_view> names) {
    Attribute result;
    for (const JsxAttribute& attribute : node.attributes) {
        if (std::ranges::find(names, attribute.name) == names.end()) {
            continue;
        }
        result.present = true;
        if (attribute.kind == JsxAttrKind::String) {
            result.literal = attribute.string_value;
        } else if (attribute.kind == JsxAttrKind::Expression && attribute.expr &&
                   attribute.expr->kind == ExprKind::String) {
            result.literal = attribute.expr->text;
        } else {
            result.dynamic = true;
        }
    }
    return result;
}

bool has_class(std::string_view list, std::string_view name) {
    std::size_t i = 0;
    while (i < list.size()) {
        while (i < list.size() && std::isspace(static_cast<unsigned char>(list[i])) != 0) {
            ++i;
        }
        const std::size_t begin = i;
        while (i < list.size() && std::isspace(static_cast<unsigned char>(list[i])) == 0) {
            ++i;
        }
        if (list.substr(begin, i - begin) == name) {
            return true;
        }
    }
    return false;
}

std::string lowered(std::string_view text) {
    std::string out(text);
    std::ranges::transform(out, out.begin(), [](char c) {
        return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    });
    return out;
}

class Resolver {
public:
    explicit Resolver(const Selector& selector)
        : selector_(selector) {}

    // Whether the element at the end of `path` matches. A class or id the author wrote as an
    // expression cannot be decided at build time; it is reported through `undecided()`.
    bool matches(const std::vector<const JsxNode*>& path) {
        return match_from(path, path.size(), selector_.compounds.size());
    }

    [[nodiscard]] const JsxNode* undecided() const {
        return undecided_;
    }

private:
    bool compound_matches(const JsxNode& node, const Compound& compound) {
        if (!compound.tag.empty() && lowered(node.tag) != compound.tag) {
            return false;
        }
        if (!compound.id.empty()) {
            const Attribute id = attribute_of(node, {"id"});
            if (id.dynamic) {
                undecided_ = &node;
                return false;
            }
            if (!id.literal || *id.literal != compound.id) {
                return false;
            }
        }
        if (!compound.classes.empty()) {
            const Attribute classes = attribute_of(node, {"className", "class"});
            if (classes.dynamic) {
                undecided_ = &node;
                return false;
            }
            if (!classes.literal) {
                return false;
            }
            for (const std::string& name : compound.classes) {
                if (!has_class(*classes.literal, name)) {
                    return false;
                }
            }
        }
        return true;
    }

    // `path[0..end)` ends at the element that must match `compounds[count - 1]`.
    bool match_from(const std::vector<const JsxNode*>& path, std::size_t end, std::size_t count) {
        if (count == 0 || end == 0) {
            return false;
        }
        if (!compound_matches(*path[end - 1], selector_.compounds[count - 1])) {
            return false;
        }
        if (count == 1) {
            return true;
        }
        if (selector_.combinators[count - 2] == '>') {
            return match_from(path, end - 1, count - 1);
        }
        for (std::size_t ancestor = end - 1; ancestor > 0; --ancestor) {
            if (match_from(path, ancestor, count - 1)) {
                return true;
            }
        }
        return false;
    }

    const Selector& selector_;
    const JsxNode* undecided_ = nullptr;
};

// Walks the elements the component writes, in document order, with the path from the root. Elements
// of a list loop (an arrow body) are not visited: a loop makes many nodes, which no single ref can
// name.
class Walker {
public:
    template<class Visit> void walk(JsxNode& node, Visit&& visit) {
        path_.push_back(&node);
        if (node.kind == JsxKind::Element) {
            visit(node, path_);
        }
        for (const JsxPtr& child : node.children) {
            if (child) {
                walk(*child, visit);
            }
        }
        if (node.expr) {
            walk_expr(*node.expr, visit);
        }
        path_.pop_back();
    }

private:
    template<class Visit> void walk_expr(Expr& expr, Visit&& visit) {
        if (expr.kind == ExprKind::Jsx && expr.jsx) {
            walk(*expr.jsx, visit);
            return;
        }
        if (expr.kind == ExprKind::Arrow) {
            return;
        }
        if (expr.kind == ExprKind::Binary || expr.kind == ExprKind::Conditional ||
            expr.kind == ExprKind::Unary) {
            for (ExprPtr& operand : expr.operands) {
                if (operand) {
                    walk_expr(*operand, visit);
                }
            }
        }
    }

    std::vector<const JsxNode*> path_;
};

struct Query {
    std::size_t statement = 0;
    std::string name;
    std::string selector;
    std::string receiver; // the ref a `closest` starts from; empty for a document query
    bool by_id = false;
    Span span;
};

bool is_member_call(const Expr& call, std::string_view receiver_name, std::string_view member) {
    return call.kind == ExprKind::Call && call.operands.size() == 2 && call.operands[0] &&
           call.operands[0]->kind == ExprKind::Member && call.operands[0]->text == member &&
           call.operands[0]->operands.size() == 1 && call.operands[0]->operands[0] &&
           call.operands[0]->operands[0]->kind == ExprKind::Identifier &&
           (receiver_name.empty() || call.operands[0]->operands[0]->text == receiver_name) &&
           call.operands[1] && call.operands[1]->kind == ExprKind::String;
}

void fail(DiagnosticSink& sink, ModuleItem& item, std::string message, Span span) {
    sink.error(kDom, std::move(message), span, "use " + std::string(kSupported));
    item.valid = false;
}

void resolve_item(const Module& module, ModuleItem& item, DiagnosticSink& sink) {
    std::set<std::string> declared;
    for (const ModuleItem& other : module.items) {
        if (other.kind == ItemKind::Import) {
            for (const ImportName& name : other.names) {
                declared.emplace(name.local());
            }
        } else if (!other.name.empty()) {
            declared.insert(other.name);
        }
    }
    for (const Statement& statement : item.body) {
        declared.insert(statement.names.begin(), statement.names.end());
    }
    const bool document_declared = declared.contains("document");

    // The refs the component already has, so `ref.closest(...)` can name one.
    std::set<std::string> refs;
    for (const Statement& statement : item.body) {
        if (statement.kind == StatementKind::Const && statement.names.size() == 1 &&
            statement.init && statement.init->kind == ExprKind::Call &&
            !statement.init->operands.empty() &&
            statement.init->operands[0]->kind == ExprKind::Identifier &&
            statement.init->operands[0]->text == "useRef") {
            refs.insert(statement.names[0]);
        }
    }

    for (std::size_t index = 0; index < item.body.size(); ++index) {
        Statement& statement = item.body[index];
        if (statement.kind != StatementKind::Const || statement.names.size() != 1 ||
            !statement.init || statement.array_pattern) {
            continue;
        }
        const Expr& init = *statement.init;
        Query query;
        query.statement = index;
        query.name = statement.names[0];
        query.span = init.span;
        if (!document_declared && is_member_call(init, "document", "querySelector")) {
            query.selector = init.operands[1]->text;
        } else if (!document_declared && is_member_call(init, "document", "getElementById")) {
            query.selector = init.operands[1]->text;
            query.by_id = true;
        } else if (is_member_call(init, {}, "closest") &&
                   refs.contains(init.operands[0]->operands[0]->text)) {
            query.selector = init.operands[1]->text;
            query.receiver = init.operands[0]->operands[0]->text;
        } else {
            continue;
        }
        if (item.kind != ItemKind::Component || !item.returned) {
            continue; // a hook or helper has no template of its own; the next pass reports it
        }
        const std::string text = query.by_id ? "#" + query.selector : query.selector;
        const std::optional<Selector> selector = parse_selector(text);
        if (!selector) {
            fail(sink, item,
                 "the selector `" + query.selector + "` is not a form the compiler resolves",
                 query.span);
            continue;
        }

        Walker walker;
        Resolver resolver(*selector);
        JsxNode* found = nullptr;
        if (query.receiver.empty()) {
            walker.walk(*item.returned,
                        [&](JsxNode& node, const std::vector<const JsxNode*>& path) {
                            if (found == nullptr && resolver.matches(path)) {
                                found = &node;
                            }
                        });
        } else {
            // The element carrying `ref={receiver}`, then the nearest ancestor-or-self that
            // matches.
            std::vector<const JsxNode*> receiver_path;
            Walker locate;
            locate.walk(
                *item.returned, [&](JsxNode& node, const std::vector<const JsxNode*>& path) {
                    for (const JsxAttribute& attribute : node.attributes) {
                        if (attribute.name == "ref" && attribute.expr &&
                            attribute.expr->kind == ExprKind::Identifier &&
                            attribute.expr->text == query.receiver && receiver_path.empty()) {
                            receiver_path = path;
                        }
                    }
                });
            if (receiver_path.empty()) {
                fail(sink, item,
                     "the ref `" + query.receiver +
                         "` is not attached to an element of this component",
                     query.span);
                continue;
            }
            for (std::size_t end = receiver_path.size(); end > 0 && found == nullptr; --end) {
                const std::vector<const JsxNode*> prefix(receiver_path.begin(),
                                                         receiver_path.begin() +
                                                             static_cast<std::ptrdiff_t>(end));
                if (resolver.matches(prefix)) {
                    found = const_cast<JsxNode*>(prefix.back());
                }
            }
        }
        if (found == nullptr) {
            if (const JsxNode* node = resolver.undecided()) {
                fail(sink, item,
                     "the class or id of `<" + node->tag +
                         ">` is an expression, so the selector `" + query.selector +
                         "` cannot be decided at build time",
                     query.span);
            } else {
                fail(sink, item,
                     "no element of this component matches `" + query.selector +
                         "`: queries are scoped to the JSX the component writes",
                     query.span);
            }
            continue;
        }
        if (std::ranges::any_of(found->attributes,
                                [](const JsxAttribute& a) { return a.name == "ref"; })) {
            fail(sink, item, "the element `" + query.selector + "` already has a `ref`",
                 query.span);
            continue;
        }
        JsxAttribute attribute;
        attribute.name = "ref";
        attribute.name_span = found->tag_span;
        attribute.kind = JsxAttrKind::Expression;
        attribute.expr = shim::make_identifier(query.name, query.span);
        attribute.span = found->tag_span;
        found->attributes.push_back(std::move(attribute));

        auto use_ref = shim::make_call("useRef", query.span);
        auto null = std::make_unique<Expr>();
        null->kind = ExprKind::Null;
        null->span = query.span;
        use_ref->operands.push_back(std::move(null));
        use_ref->height = 3;
        statement.init = std::move(use_ref);
        refs.insert(query.name);
    }
}

} // namespace

void resolve_literal_queries(Module& module, DiagnosticSink& sink) {
    for (ModuleItem& item : module.items) {
        if (item.kind == ItemKind::Component && item.valid) {
            resolve_item(module, item, sink);
        }
    }
}

} // namespace tessera::compiler::jsx::dom
