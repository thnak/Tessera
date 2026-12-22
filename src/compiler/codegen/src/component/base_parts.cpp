// SPDX-License-Identifier: MIT

// Takes the legacy header and source texts of a component apart and rewrites single definitions for
// the class that will own them (see base_parts.hpp). The writer output is deterministic (two-space
// indent, LF), so the reshaping is too.

#include "base_parts.hpp"
#include "tessera/compiler/spelling.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

Lines split_lines(const std::string& text) {
    Lines lines;
    std::size_t start = 0;
    while (start < text.size()) {
        const std::size_t end = text.find('\n', start);
        if (end == std::string::npos) {
            lines.push_back(text.substr(start));
            break;
        }
        lines.push_back(text.substr(start, end - start));
        start = end + 1;
    }
    return lines;
}

std::string with_static(const std::string& line) {
    const std::size_t at = indent_of(line);
    return line.substr(0, at) + "static " + line.substr(at);
}

bool contains_token(std::string_view text, std::string_view token) {
    for (std::size_t at = text.find(token); at != std::string_view::npos;
         at = text.find(token, at + 1)) {
        const bool left = at == 0 || !is_word(text[at - 1]);
        const bool right = at + token.size() >= text.size() || !is_word(text[at + token.size()]);
        if (left && right) {
            return true;
        }
    }
    return false;
}

// Replaces each whole-word `token` for which `accept(text, at)` holds.
template<class Accept>
std::string replace_token(const std::string& text, std::string_view token,
                          std::string_view replacement, Accept accept) {
    if (token.empty()) {
        return text; // find("") matches everywhere and never advances
    }
    std::string out;
    std::size_t last = 0;
    for (std::size_t at = text.find(token); at != std::string::npos;
         at = text.find(token, at + token.size())) {
        const bool left = at == 0 || !is_word(text[at - 1]);
        const std::size_t after = at + token.size();
        const bool right = after >= text.size() || !is_word(text[after]);
        if (left && right && accept(text, at)) {
            out.append(text, last, at - last);
            out.append(replacement);
            last = after;
        }
    }
    out.append(text, last, std::string::npos);
    return out;
}

// The component used as a type inside a body: `Name*`, `Name&`, `<Name>`; never a string literal,
// a qualified name or a field that merely shares the spelling.
bool used_as_type(const std::string& text, std::size_t at, std::size_t size) {
    if (at > 0 && (text[at - 1] == '"' || text[at - 1] == ':')) {
        return false;
    }
    std::size_t next = at + size;
    while (next < text.size() && text[next] == ' ') {
        ++next;
    }
    if (next < text.size() && text[next] == ':' && at > 0 && text[at - 1] == '&') {
        // `&Name::member`: the address of one of the component's own members (an environment
        // consumer's thunk). A qualified name that merely starts with the component's spelling
        // stays.
        return text.compare(next, 2, "::") == 0;
    }
    return next < text.size() && (text[next] == '*' || text[next] == '&' || text[next] == '>');
}

std::string with_class_type(const std::string& line, const std::string& name,
                            const std::string& type) {
    return replace_token(line, name, type, [&](const std::string& text, std::size_t at) {
        return used_as_type(text, at, name.size());
    });
}

// `[[attr]] int f()` -> `[[attr]] inline int f()`: the attribute list must stay first.
std::string with_inline(const std::string& line) {
    std::size_t at = indent_of(line);
    while (line.compare(at, 2, "[[") == 0) {
        const std::size_t close = line.find("]]", at);
        if (close == std::string::npos) {
            break;
        }
        at = close + 2;
        while (at < line.size() && line[at] == ' ') {
            ++at;
        }
    }
    return line.substr(0, at) + "inline " + line.substr(at);
}

// The `static_assert` message quotes a project-relative source path, which on Linux may hold a
// carriage return or a newline; the shared escaper keeps the literal on one line (#1502).
std::string escape_message(std::string_view text) {
    return spelling::escape_cpp_string(text);
}

std::string function_name(const std::string& line) {
    const std::size_t paren = line.find('(');
    if (paren == std::string::npos) {
        return {};
    }
    std::size_t begin = paren;
    while (begin > 0 && is_word(line[begin - 1])) {
        --begin;
    }
    return line.substr(begin, paren - begin);
}

} // namespace

bool parse_base_parts(const std::string& legacy_header, const std::string& legacy_source,
                      BaseParts& parts, std::string& error) {
    const std::string& name = parts.name;
    // ---- legacy header: preamble, comment, auxiliary declarations, struct body
    const Lines header = split_lines(legacy_header);
    std::size_t ns_open = 0;
    // The static-name block (ADR-120) is a namespace of its own ahead of the module namespace, so
    // the module's is the one whose next line opens `gen`.
    while (ns_open < header.size() &&
           !(starts_with(header[ns_open], "namespace ") && ns_open + 1 < header.size() &&
             header[ns_open + 1] == "  namespace gen {")) {
        ++ns_open;
    }
    if (ns_open + 4 >= header.size() || header[ns_open + 1] != "  namespace gen {") {
        return base_fail(error, "the generated header of `" + name + "` has an unexpected shape");
    }
    parts.module_open = header[ns_open];
    Lines body(header.begin() + static_cast<std::ptrdiff_t>(ns_open) + 2, header.end() - 2);
    const std::string struct_line = "    struct " + name + " {";
    std::size_t struct_at = 0;
    while (struct_at < body.size() && body[struct_at] != struct_line) {
        ++struct_at;
    }
    std::size_t struct_end = body.size();
    while (struct_end > 0 && body[struct_end - 1] != "    };") {
        --struct_end;
    }
    if (struct_at >= body.size() || struct_end == 0 || struct_end - 1 <= struct_at) {
        return base_fail(error, "the generated header of `" + name + "` has no component struct");
    }
    --struct_end;
    parts.preamble.assign(header.begin(), header.begin() + static_cast<std::ptrdiff_t>(ns_open));
    parts.comment = body.empty() ? std::string() : body.front();
    Lines& aux = parts.aux;
    for (std::size_t i = 1; i < struct_at; ++i) {
        aux.push_back(body[i]);
    }
    parts.struct_body.assign(body.begin() + static_cast<std::ptrdiff_t>(struct_at) + 1,
                             body.begin() + static_cast<std::ptrdiff_t>(struct_end));
    std::vector<std::string>& aux_names = parts.aux_names;
    for (const std::string& line : aux) {
        const std::string_view text = trimmed(line);
        if (starts_with(text, "struct ")) {
            const std::string_view rest = text.substr(7);
            aux_names.emplace_back(rest.substr(0, rest.find(' ')));
        } else if (starts_with(text, "inline constexpr ")) {
            const std::size_t eq = text.find(" =");
            if (eq != std::string_view::npos) {
                std::size_t begin = eq;
                while (begin > 0 && is_word(text[begin - 1])) {
                    --begin;
                }
                aux_names.emplace_back(text.substr(begin, eq - begin));
            }
        }
    }
    parts.has_aux = std::any_of(aux.begin(), aux.end(),
                                [](const std::string& line) { return !trimmed(line).empty(); });

    // ---- legacy source: includes, helper namespaces, member definitions
    const Lines source = split_lines(legacy_source);
    std::size_t gen_open = 0;
    for (std::size_t i = 0; i < source.size(); ++i) {
        if (starts_with(source[i], "#include ") && source[i] != "#include \"" + name + ".hpp\"") {
            parts.extra_includes.push_back(source[i]);
        }
        if (source[i] == "  namespace gen {") {
            gen_open = i;
            break;
        }
    }
    if (gen_open == 0 || source.size() < gen_open + 3) {
        return base_fail(error, "the generated source of `" + name + "` has an unexpected shape");
    }
    const Lines source_body(source.begin() + static_cast<std::ptrdiff_t>(gen_open) + 1,
                            source.end() - 2);
    std::vector<Item> detail_items;
    for (Item& item : group_items(source_body)) {
        const std::string_view first = trimmed(item.code.front());
        if (first == "namespace {") {
            Lines inner(item.code.begin() + 1, item.code.end() - 1);
            for (Item& inner_item : group_items(inner)) {
                detail_items.push_back(std::move(inner_item));
            }
            continue;
        }
        const std::string& line = item.code.front();
        const std::size_t paren = line.find('(');
        const bool member =
            line.find(name + "::") != std::string::npos && line.find(name + "::") < paren;
        if (member) {
            parts.members.push_back(std::move(item));
            continue;
        }
        // A free function of the gen namespace: re-indent into the detail namespace.
        for (std::string& code_line : item.code) {
            code_line = "  " + code_line;
        }
        for (std::string& lead_line : item.lead) {
            lead_line = "  " + lead_line;
        }
        detail_items.push_back(std::move(item));
    }

    // Detail helpers: component-typed ones become templates, the rest are `inline`.
    for (Item& item : detail_items) {
        const std::string_view first = trimmed(item.code.front());
        if (starts_with(first, "constexpr") || starts_with(first, "struct") ||
            starts_with(first, "using") || starts_with(first, "enum") ||
            starts_with(first, "inline constexpr")) {
            parts.free_items.push_back(std::move(item));
            continue;
        }
        bool mentions = false;
        for (const std::string& line : item.code) {
            mentions = mentions || contains_token(line, name);
        }
        if (mentions) {
            if (const std::string thunk = function_name(item.code.front()); !thunk.empty()) {
                parts.thunk_names.insert(thunk);
            }
            for (std::string& line : item.code) {
                line = "  " + with_class_type(line, name, parts.type);
            }
            for (std::string& line : item.lead) {
                line = "  " + line;
            }
            item.code.front() = with_static(item.code.front());
            parts.thunk_items.push_back(std::move(item));
        } else {
            item.code.front() = with_inline(item.code.front());
            parts.free_items.push_back(std::move(item));
        }
    }
    return true;
}

std::string BaseParts::qualify_aux(std::string line) const {
    for (const std::string& aux_name : aux_names) {
        line = replace_token(line, aux_name, detail + "::" + aux_name,
                             [](const std::string& text, std::size_t at) {
                                 return at < 2 || text.compare(at - 2, 2, "::") != 0;
                             });
    }
    return line;
}

void BaseParts::append_member(Lines& out, Item item, bool templated, const Lines& contract) const {
    append(out, item.lead);
    std::string& head = item.code.front();
    // A merged item whose head is a body line (no `Name::` before its `(`) is not a
    // member signature; guard the replace so a missing name cannot throw here. The
    // grouping fix in emit_base_accessors.cpp keeps such items from forming.
    if (const std::size_t at = head.find(name + "::");
        at != std::string::npos && at < head.find('(')) {
        head.replace(at, name.size() + 2, type + "::");
    }
    if (templated) {
        // Not `inline`: `extern template` does not suppress the instantiation of an inline member,
        // so the word made every includer compile the body again (issue #1893).
        out.push_back("    template <class Self>");
    }
    const bool is_build = head.find(type + "::build(") != std::string::npos;
    int depth = 0;
    bool opened = false;
    for (const std::string& line : item.code) {
        std::string text = qualify_aux(with_class_type(line, name, type));
        for (const std::string& thunk : thunk_names) {
            text = replace_token(
                text, thunk, thunks + "::" + thunk, [&](const std::string& whole, std::size_t at) {
                    // `&thunk` (an adapter address) or `thunk(` (a helper
                    // call), never a member access of the same spelling.
                    if (at > 0 && whole[at - 1] == '&') {
                        return true;
                    }
                    const std::size_t next = at + thunk.size();
                    return next < whole.size() && whole[next] == '(' &&
                           (at == 0 || (whole[at - 1] != '.' && whole[at - 1] != '>'));
                });
        }
        out.push_back(text);
        depth += brace_delta(line);
        if (!opened && depth > 0) {
            opened = true;
            if (has_detail()) {
                out.push_back("      using namespace " + detail + ";");
            }
            if (is_build) {
                append(out, contract);
            }
        }
    }
}

bool emit_contract(const ir::Component& component, const std::vector<const ir::Binding*>& bindings,
                   Lines& contract, Lines& concept_lines, std::string& error,
                   LineMapMarkers* markers) {
    const std::string& name = component.name;
    const std::string base = name + "Base";
    // Contract: one static_assert per binding, first thing build() does.
    //
    // These are the developer-facing statements of the generated base: a binding the developer
    // class does not define (or defines with the wrong signature) fails *here*, so they are what
    // the
    // `#line` map covers (issue #78). Mapping them means a compile error names the TSX line that
    // asked for the binding instead of a line of the generated header.
    concept_lines.push_back("    template <class Self>");
    if (bindings.empty()) {
        concept_lines.push_back("    concept " + name + "Contract = true;");
    } else {
        concept_lines.push_back("    concept " + name + "Contract = requires {");
    }
    for (const ir::Binding* binding : bindings) {
        const std::optional<BindingShape> shape = binding_shape(*binding, error);
        if (!shape) {
            return false;
        }
        const std::string member = binding->region;
        const std::string pointer = shape->return_type + " (Self::*)(" +
                                    (shape->event ? shape->param_type : std::string()) + ")";
        const std::string own = "!std::is_same_v<decltype(&Self::" + member + "), decltype(&" +
                                base + "<Self>::" + member + ")>";
        const std::string fits =
            "std::is_convertible_v<decltype(&Self::" + member + "), " + pointer + ">";
        const std::string message = "TESSERA_CG_MISSING_BINDING: component `" + name + "` needs `" +
                                    binding_signature(*binding, *shape) + "` for " + binding->id +
                                    " (" + binding->source.file + ":" +
                                    std::to_string(binding->source.line) + ":" +
                                    std::to_string(binding->source.column) +
                                    "); define it in the developer class (ADR-040)";
        if (markers != nullptr) {
            contract.push_back(marker_line(markers->add(binding->source)));
        }
        contract.push_back("      static_assert(" + own + " &&");
        contract.push_back("                        " + fits + ",");
        contract.push_back("                    \"" + escape_message(message) + "\");");
        if (markers != nullptr) {
            contract.push_back(std::string(kLineMapEnd));
        }
        // The thunk is private, so outside the base `&Self::member` of a class that does not define
        // `member` names an inaccessible base member: the requirement is simply false. (The
        // authoritative check is the static_assert in build(), which runs inside the friend.)
        concept_lines.push_back("      requires " + fits + ";");
    }
    if (!bindings.empty()) {
        concept_lines.push_back("    };");
    }
    return true;
}

std::string finish_lines(const std::string& path, const Lines& lines,
                         const LineMapMarkers* markers) {
    std::string text;
    for (const std::string& line : lines) {
        text += line;
        text += '\n';
    }
    // Markers become directives only now, on the finished text: the reshaping rewrites
    // identifiers, prefixes `inline`/`static` and re-indents bodies, so a directive written earlier
    // would be reshaped like source. Resolving here also means the restoring `#line` can name the
    // exact generated line it resumes on (see apply_line_map).
    return markers == nullptr ? text : apply_line_map(path, text, *markers);
}

} // namespace tessera::compiler::codegen::internal
