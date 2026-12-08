// SPDX-License-Identifier: MIT

#include "schema_pending.hpp"
#include "tessera/ui/forms/schema_import.hpp"

#include <cmath>
#include <optional>
#include <utility>

namespace tessera::ui::forms {
namespace {

using namespace detail;
using Severity = SchemaDiagnosticSeverity;

constexpr std::size_t kMaxDepth = 8;

class Importer {
public:
    explicit Importer(std::string_view source)
        : cur_(source) {}

    SchemaImport run() {
        parse_root();
        return std::move(out_);
    }

private:
    void diag(Severity severity, std::string path, std::string code, std::string message) {
        out_.diagnostics.push_back(
            {severity, std::move(path), std::move(code), std::move(message)});
    }
    bool fail(const std::string& path, const std::string& message) {
        diag(Severity::Error, path, "syntax", message);
        return false;
    }

    bool parse_root() {
        auto z = cur_.ident();
        if (!z.has_value() || *z != "z" || !cur_.eat('.')) {
            return fail("", "expected a z.object({...}) expression");
        }
        return parse_value_after_z("", 0, &out_.fields, &out_.equalities, &out_.arrays);
    }

    // Parses one "z.<base>(...)<.method()>*" chain whose "z." prefix is consumed. Fields and
    // arrays discovered are appended to the given sinks.
    bool parse_value_after_z(const std::string& path, std::size_t depth,
                             std::vector<SchemaField>* fields, std::vector<SchemaEquality>* equals,
                             std::vector<SchemaArray>* arrays) {
        if (depth > kMaxDepth) {
            return fail(path, "schema nesting is too deep");
        }
        auto base_name = cur_.ident();
        if (!base_name.has_value()) {
            return fail(path, "expected a zod builder name");
        }
        if (*base_name == "coerce" && cur_.eat('.')) {
            base_name = cur_.ident();
            if (!base_name.has_value()) {
                return fail(path, "expected a zod builder name");
            }
        }
        Pending p;
        p.field.name = path.empty() ? "value" : path;
        p.array.name = p.field.name;
        std::vector<Arg> base_args;
        const std::string& name = *base_name;
        if (name == "object") {
            p.base = Base::Object;
            if (!cur_.eat('(') || !parse_object_body(path, depth, fields, equals, arrays) ||
                !cur_.eat(')')) {
                return fail(path, "malformed z.object({...})");
            }
        } else if (name == "array") {
            p.base = Base::Array;
            if (!parse_array_base(p, depth)) {
                return false;
            }
        } else {
            if (!cur_.parse_args(base_args)) {
                return fail(path, "expected '(' after z." + name);
            }
            start_primitive(out_.diagnostics, p, name, base_args);
        }
        // Method chain.
        while (cur_.peek() == '.') {
            cur_.eat('.');
            auto method = cur_.ident();
            if (!method.has_value()) {
                return fail(path, "expected a method name");
            }
            std::vector<Arg> args;
            if (*method == "refine" || *method == "superRefine" || *method == "transform") {
                if (!parse_refine(p, *method, path, equals)) {
                    return false;
                }
                continue;
            }
            if (!cur_.parse_args(args)) {
                return fail(path, "expected '(' after ." + *method);
            }
            apply_method(out_.diagnostics, p, *method, args, path);
        }
        finalize(out_.diagnostics, p, path, fields, arrays);
        return true;
    }

    bool parse_object_body(const std::string& prefix, std::size_t depth,
                           std::vector<SchemaField>* fields, std::vector<SchemaEquality>* equals,
                           std::vector<SchemaArray>* arrays) {
        if (!cur_.eat('{')) {
            return false;
        }
        while (!cur_.eat('}')) {
            auto key = cur_.ident();
            if (!key.has_value()) {
                key = cur_.string_lit();
            }
            if (!key.has_value() || !cur_.eat(':')) {
                return fail(prefix, "expected a property name");
            }
            const std::string child = prefix.empty() ? *key : prefix + "." + *key;
            auto z = cur_.ident();
            if (!z.has_value() || *z != "z" || !cur_.eat('.')) {
                diag(Severity::Warning, child, "unsupported_base",
                     "property is not a z.* chain; skipped");
                cur_.skip_value();
            } else if (!parse_value_after_z(child, depth + 1, fields, equals, arrays)) {
                return false;
            }
            if (!cur_.eat(',') && cur_.peek() != '}') {
                return fail(prefix, "expected ',' or '}'");
            }
        }
        return true;
    }

    bool parse_array_base(Pending& p, std::size_t depth) {
        if (!cur_.eat('(')) {
            return fail(p.field.name, "expected '(' after z.array");
        }
        auto z = cur_.ident();
        if (!z.has_value() || *z != "z" || !cur_.eat('.')) {
            diag(Severity::Warning, p.field.name, "unsupported_base", "array element is not z.*");
            p.base = Base::Skipped;
            cur_.skip_value();
            return cur_.eat(')') || fail(p.field.name, "malformed z.array(...)");
        }
        SchemaImport element;
        std::swap(out_.diagnostics, element.diagnostics);
        const bool ok = parse_value_after_z("", depth + 1, &element.fields, &element.equalities,
                                            &element.arrays);
        std::swap(out_.diagnostics, element.diagnostics);
        if (!ok) {
            return false;
        }
        for (SchemaDiagnostic& d : element.diagnostics) {
            d.path = p.field.name + "[]" + (d.path.empty() ? "" : "." + d.path);
            out_.diagnostics.push_back(std::move(d));
        }
        if (!element.arrays.empty()) {
            diag(Severity::Warning, p.field.name, "unsupported_base",
                 "nested arrays are not modelled; the array was skipped");
            p.base = Base::Skipped;
        } else {
            p.array.columns = std::move(element.fields);
            p.array.equalities = std::move(element.equalities);
        }
        return cur_.eat(')') || fail(p.field.name, "malformed z.array(...)");
    }

    // .refine(arrow[, message|{message, path}]): recognizes "p.a === p.b" on an object.
    bool parse_refine(Pending& p, const std::string& method, const std::string& path,
                      std::vector<SchemaEquality>* equals) {
        if (!cur_.eat('(')) {
            return fail(path, "expected '(' after ." + method);
        }
        const std::size_t start = cur_.pos();
        std::optional<SchemaEquality> equality;
        if (p.base == Base::Object && method == "refine") {
            equality = parse_equality_arrow(path);
            if (!equality.has_value()) {
                cur_.set_pos(start);
            }
        }
        if (!equality.has_value()) {
            cur_.skip_value();
        }
        while (cur_.eat(',')) {
            (void)cur_.parse_arg(); // the message/path options do not change the EqualTo rule
        }
        if (!cur_.eat(')')) {
            return fail(path, "malformed ." + method + "(...)");
        }
        if (equality.has_value()) {
            equals->push_back(*equality);
        } else {
            diag(Severity::Warning, path, "unsupported_method",
                 "." + method + " is not expressible in the rule matrix; it is dropped");
        }
        return true;
    }

    std::optional<SchemaEquality> parse_equality_arrow(const std::string& prefix) {
        cur_.eat('(');
        auto param = cur_.ident();
        if (!param.has_value() || !cur_.eat(')')) {
            return std::nullopt;
        }
        if (!cur_.eat('=') || !cur_.eat('>')) {
            return std::nullopt;
        }
        auto left_obj = cur_.ident();
        if (!left_obj || *left_obj != *param || !cur_.eat('.')) {
            return std::nullopt;
        }
        auto left = cur_.ident();
        if (!left || !cur_.eat('=') || !cur_.eat('=')) {
            return std::nullopt;
        }
        cur_.eat('=');
        auto right_obj = cur_.ident();
        if (!right_obj || *right_obj != *param || !cur_.eat('.')) {
            return std::nullopt;
        }
        auto right = cur_.ident();
        if (!right || (cur_.peek() != ',' && cur_.peek() != ')')) {
            return std::nullopt;
        }
        const auto join = [&prefix](const std::string& key) {
            return prefix.empty() ? key : prefix + "." + key;
        };
        return SchemaEquality{join(*right), join(*left)};
    }

    Cursor cur_;
    SchemaImport out_;
};

} // namespace

bool SchemaImport::ok() const {
    for (const SchemaDiagnostic& d : diagnostics) {
        if (d.severity == SchemaDiagnosticSeverity::Error) {
            return false;
        }
    }
    return true;
}

const SchemaField* SchemaImport::find(std::string_view name) const {
    for (const SchemaField& field : fields) {
        if (field.name == name) {
            return &field;
        }
    }
    return nullptr;
}

SchemaImport import_zod_schema(std::string_view source) {
    return Importer(source).run();
}

bool apply_schema_fields(Form& form, std::span<const SchemaField> fields,
                         std::span<const SchemaEquality> equalities) {
    for (const SchemaField& field : fields) {
        const auto id = form.add_field(field.name, field.initial);
        if (!id.has_value()) {
            return false;
        }
        for (const SyncRule& rule : field.rules) {
            if (!form.add_rule(*id, rule)) {
                return false;
            }
        }
    }
    for (const SchemaEquality& equality : equalities) {
        const auto target = form.find_field(equality.field);
        const auto other = form.find_field(equality.other);
        if (!target.has_value() || !other.has_value()) {
            return false;
        }
        SyncRule rule;
        rule.kind = RuleKind::EqualTo;
        rule.equal_to = *other;
        if (!form.add_rule(*target, std::move(rule))) {
            return false;
        }
    }
    return true;
}

bool apply_schema(Form& form, const SchemaImport& schema) {
    return apply_schema_fields(form, schema.fields, schema.equalities);
}

} // namespace tessera::ui::forms
