// SPDX-License-Identifier: MIT

// Deterministic text dumps of types and modules, for tests (no spans).

#include "tessera/compiler/jsx/parser.hpp"

namespace tessera::compiler::jsx {
namespace {

void append_type(std::string& out, const TypeNode& type) {
    switch (type.kind) {
    case TypeKind::Name:
        out += type.text;
        if (!type.children.empty()) {
            out.push_back('<');
            for (std::size_t i = 0; i < type.children.size(); ++i) {
                out += i == 0 ? "" : ",";
                append_type(out, *type.children[i]);
            }
            out.push_back('>');
        }
        return;
    case TypeKind::StringLiteral:
        out += "\"" + type.text + "\"";
        return;
    case TypeKind::Array:
        append_type(out, *type.children[0]);
        out += "[]";
        return;
    case TypeKind::Union:
        for (std::size_t i = 0; i < type.children.size(); ++i) {
            out += i == 0 ? "" : "|";
            append_type(out, *type.children[i]);
        }
        return;
    case TypeKind::Intersection:
        for (std::size_t i = 0; i < type.children.size(); ++i) {
            out += i == 0 ? "" : "&";
            append_type(out, *type.children[i]);
        }
        return;
    case TypeKind::Object:
        out.push_back('{');
        for (std::size_t i = 0; i < type.members.size(); ++i) {
            out += (i == 0 ? "" : ",") + type.members[i].name;
            out += type.members[i].optional ? "?:" : ":";
            append_type(out, *type.members[i].type);
        }
        out.push_back('}');
        return;
    case TypeKind::Function:
        out.push_back('(');
        for (std::size_t i = 0; i < type.param_names.size(); ++i) {
            out += (i == 0 ? "" : ",") + type.param_names[i] + ":";
            append_type(out, *type.children[i]);
        }
        out += ")=>";
        append_type(out, *type.children.back());
        return;
    case TypeKind::Tuple:
        out.push_back('[');
        for (std::size_t i = 0; i < type.children.size(); ++i) {
            out += i == 0 ? "" : ",";
            append_type(out, *type.children[i]);
        }
        out.push_back(']');
        return;
    case TypeKind::Predicate:
        out += type.text + " is ";
        append_type(out, *type.children[0]);
        return;
    }
}

std::string type_text(const TypeNode& type) {
    std::string out;
    append_type(out, type);
    return out;
}

const char* kind_name(ItemKind kind) {
    switch (kind) {
    case ItemKind::Import:
        return "import";
    case ItemKind::ReExport:
        return "re-export";
    case ItemKind::TypeAlias:
        return "type";
    case ItemKind::Const:
        return "const";
    case ItemKind::Component:
        return "component";
    case ItemKind::Helper:
        return "helper";
    case ItemKind::Hook:
        return "hook";
    case ItemKind::Unknown:
        break;
    }
    return "unknown";
}

void dump_import_name(std::string& out, const ImportName& name, bool item_type_only = false) {
    out += " ";
    if (name.type_only && !item_type_only) {
        out += "type ";
    }
    out += name.name;
    if (!name.local_name.empty()) {
        out += " as " + name.local_name;
    }
}

std::string dump_type_params(const ModuleItem& item) {
    if (item.type_params.empty()) {
        return {};
    }
    std::string out = "<";
    for (std::size_t i = 0; i < item.type_params.size(); ++i) {
        if (i != 0) {
            out += ",";
        }
        out += item.type_params[i].name;
        if (item.type_params[i].constraint) {
            out += " extends " + type_text(*item.type_params[i].constraint);
        }
    }
    out += ">";
    return out;
}

void dump_statement(std::string& out, const Statement& statement) {
    if (statement.kind == StatementKind::Expression) {
        out += " (expr " + (statement.bind_id.empty() ? "" : "@" + statement.bind_id + " ") +
               dump(*statement.init) + ")";
        return;
    }
    out += " (const ";
    out += statement.bind_id.empty() ? "" : "@" + statement.bind_id + " ";
    out += statement.array_pattern ? "[" : "";
    for (std::size_t i = 0; i < statement.names.size(); ++i) {
        out += (i == 0 ? "" : " ") + statement.names[i];
    }
    out += statement.array_pattern ? "]" : "";
    if (statement.type) {
        out += " : " + type_text(*statement.type);
    }
    out += " " + dump(*statement.init) + ")";
}

void dump_item(std::string& out, const ModuleItem& item) {
    out += "\n  ";
    if (!item.valid) {
        out += std::string("(invalid ") + kind_name(item.kind) +
               (item.name.empty() ? "" : " " + item.name) + ")";
        return;
    }
    switch (item.kind) {
    case ItemKind::Import:
        if (item.side_effect) {
            out += "(import-side-effect \"" + item.source + "\")";
            return;
        }
        out += item.type_only ? "(import-type \"" : "(import \"";
        out += item.source + "\"";
        for (const auto& name : item.names) {
            dump_import_name(out, name, item.type_only);
        }
        out += ")";
        return;
    case ItemKind::ReExport:
        out += "(export-type";
        if (!item.source.empty()) {
            out += " \"" + item.source + "\"";
        }
        for (const auto& name : item.names) {
            dump_import_name(out, name);
        }
        out += ")";
        return;
    case ItemKind::TypeAlias:
        out += "(type " + item.name + dump_type_params(item) + " " + type_text(*item.type) + ")";
        return;
    case ItemKind::Const:
        out += "(const " + item.name;
        if (item.type) {
            out += " : " + type_text(*item.type);
        }
        out += " " + dump(*item.init) + ")";
        return;
    case ItemKind::Helper:
        // A module-scope helper is recognised so the component beside it compiles, but it is not
        // lowered, so the dump reports only its name.
        out += "(helper " + item.name + ")";
        return;
    case ItemKind::Component:
        out += (item.exported ? "(export-component " : "(component ") + item.name +
               dump_type_params(item);
        if (item.has_props) {
            out += " (props ";
            if (item.props_destructured) {
                out += "{";
                for (std::size_t i = 0; i < item.props_bindings.size(); ++i) {
                    const auto& binding = item.props_bindings[i];
                    out += (i == 0 ? "" : ",") + binding.name;
                    if (binding.default_value) {
                        out += "=" + dump(*binding.default_value);
                    }
                }
                out += "}";
            } else {
                out += item.props_name;
            }
            out += " : " + type_text(*item.props_type) + ")";
        }
        if (item.type) {
            out += " (returns " + type_text(*item.type) + ")";
        }
        out += " (body";
        for (const auto& statement : item.body) {
            dump_statement(out, statement);
        }
        out += ") (return " + dump(*item.returned) + "))";
        return;
    case ItemKind::Hook:
        // Spike #659: a custom hook declaration. It has no JSX return, so `returned` is null and
        // the value is `hook_return` (docs/specs/custom-hooks-v1.md section 2).
        out += (item.exported ? "(export-hook " : "(hook ") + item.name;
        out += " (params";
        for (const auto& param : item.hook_params) {
            out += " (" + param.name + " : " + type_text(*param.type);
            if (param.default_value) {
                out += " = " + dump(*param.default_value);
            }
            out += ")";
        }
        out += ")";
        if (item.type) {
            out += " (returns " + type_text(*item.type) + ")";
        }
        out += " (body";
        for (const auto& statement : item.body) {
            dump_statement(out, statement);
        }
        out += ") (return " + (item.hook_return ? dump(*item.hook_return) : std::string("<none>")) +
               "))";
        return;
    case ItemKind::Unknown:
        out += "(unknown)";
        return;
    }
}

} // namespace

std::string dump(const TypeNode& type) {
    return type_text(type);
}

std::string dump(const Module& module) {
    std::string out = "(module";
    for (const auto& item : module.items) {
        dump_item(out, item);
    }
    out += ")";
    return out;
}

} // namespace tessera::compiler::jsx
