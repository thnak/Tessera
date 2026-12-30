// SPDX-License-Identifier: MIT

#include "bridge_gen.hpp"

#include <algorithm>
#include <optional>
#include <set>
#include <string_view>

namespace tessera::dev {
namespace {

namespace ir = tessera::compiler::ir;
namespace services = tessera::compiler::services;

// The `T` of `prefix<T>`, or empty.
std::string_view inner(std::string_view type, std::string_view prefix) {
    if (type.starts_with(prefix) && type.ends_with('>')) {
        return type.substr(prefix.size(), type.size() - prefix.size() - 1);
    }
    return {};
}

class Writer {
public:
    explicit Writer(const ir::IrModule& module)
        : module_(module) {}

    // The C++ expression converting a value of the IR type `type`, out of C++ (`to`) or into it.
    std::optional<std::string> converter(std::string_view type, bool to) const {
        const std::string way = to ? "bridge::to_" : "bridge::from_";
        if (type == "bool" || type == "string") {
            return way + std::string(type);
        }
        if (type == "int" || type == "float" || type == "length") {
            if (!to) {
                return way + "number";
            }
            return way + (type == "int" ? "int" : "float");
        }
        for (const std::string_view container : {"list", "optional", "map"}) {
            const std::string prefix =
                container == "map" ? "map<string," : std::string(container) + "<";
            const std::string_view element = inner(type, prefix);
            if (element.empty()) {
                continue;
            }
            const auto item = converter(element, to);
            return item ? std::optional(way + std::string(container) + "(" + *item + ")")
                        : std::nullopt;
        }
        if (!record(type)) {
            return std::nullopt;
        }
        const std::string name(type);
        return to ? "[](const auto& v) { return to_" + name + "(v); }"
                  : "[](const bridge::Value& v, auto& out) { from_" + name + "(v, out); }";
    }

    void records(std::string& out) const {
        for (const ir::RecordType& type : module_.types) {
            out += "template<class T> bridge::Value to_" + type.name + "(const T& value);\n";
            out += "template<class T> void from_" + type.name +
                   "(const bridge::Value& value, T& out);\n";
        }
        for (const ir::RecordType& type : module_.types) {
            std::string to;
            std::string from;
            for (const ir::RecordMember& member : type.members) {
                const std::string_view held = inner(member.type, "optional<");
                const bool optional = member.optional || !held.empty();
                const std::string_view base = held.empty() ? std::string_view(member.type) : held;
                const auto encode = converter(base, true);
                const auto decode = converter(base, false);
                if (!encode || !decode) {
                    to += "    // `" + member.name + "`: no conversion for `" + member.type + "`\n";
                    continue;
                }
                if (optional) {
                    to += "    if (value." + member.name +
                          ") {\n        record.fields.push_back({\"" + member.name + "\", (" +
                          *encode + ")(*value." + member.name + ")});\n    }\n";
                    from += "    bridge::from_field(value, \"" + member.name + "\", out." +
                            member.name + ", bridge::from_optional(" + *decode + "));\n";
                } else {
                    to += "    record.fields.push_back({\"" + member.name + "\", (" + *encode +
                          ")(value." + member.name + ")});\n";
                    from += "    bridge::from_field(value, \"" + member.name + "\", out." +
                            member.name + ", " + *decode + ");\n";
                }
            }
            out += "\ntemplate<class T> bridge::Value to_" + type.name +
                   "([[maybe_unused]] const T& value) {\n" +
                   "    tessera::compiler::eval::Record record;\n    record.type = \"" + type.name +
                   "\";\n" + to + "    return bridge::Value::of_record(std::move(record));\n}\n";
            out += "\ntemplate<class T>\nvoid from_" + type.name +
                   "([[maybe_unused]] const bridge::Value& value, [[maybe_unused]] T& out) {\n" +
                   from + "}\n";
        }
    }

private:
    [[nodiscard]] bool record(std::string_view name) const {
        return std::ranges::any_of(module_.types,
                                   [&](const ir::RecordType& t) { return t.name == name; });
    }

    const ir::IrModule& module_;
};

std::string quoted(std::string_view text) {
    return "\"" + std::string(text) + "\"";
}

void add_observable(const Writer& writer, const std::string& type, const std::string& name,
                    const std::string& value_type, bool keyed, BridgeSource& out,
                    std::string& body) {
    const auto encode = writer.converter(value_type, true);
    if (!encode) {
        out.skipped.push_back(type + "." + name + ": no conversion for `" + value_type + "`");
        return;
    }
    body += "    registry.observable<" + type + ">(\n        " + quoted(type) + ", " +
            quoted(name) +
            ",\n        [](auto& service, [[maybe_unused]] std::string_view key) -> auto& {\n" +
            "            return service." + name + (keyed ? "(key)" : "()") +
            ";\n        },\n        " + *encode + ");\n";
}

template<class Params>
void add_method(const Writer& writer, const std::string& type, const std::string& name,
                const Params& params, const std::string& returns, bool async, BridgeSource& out,
                std::string& body) {
    std::string decoders;
    for (const auto& param : params) {
        const auto decode = writer.converter(param.type, false);
        if (!decode) {
            out.skipped.push_back(type + "." + name + ": no conversion for `" + param.type + "`");
            return;
        }
        decoders += ",\n        " + *decode;
    }
    std::optional<std::string> encode = std::string("nothing");
    if (returns != "void") {
        encode = writer.converter(returns, true);
    }
    if (!encode) {
        out.skipped.push_back(type + "." + name + ": no conversion for `" + returns + "`");
        return;
    }
    body += std::string("    registry.") + (async ? "async_method" : "method") + "<" + type +
            ">(\n        " + quoted(type) + ", " + quoted(name) + ", &" + type + "::" + name +
            ", " + *encode + decoders + ");\n";
}

} // namespace

BridgeSource generate_bridge(const ir::IrModule& module,
                             const services::ServicesManifest& manifest) {
    BridgeSource out;
    const Writer writer(module);
    std::set<std::string> headers;
    std::string body;
    for (const services::ManifestService& service : manifest.services) {
        if (service.cpp_type.ends_with("RouterService")) {
            continue; // the dev session forwards the router itself
        }
        headers.insert(service.header);
        for (const services::ManifestObservable& observable : service.observables) {
            add_observable(writer, service.cpp_type, observable.name, observable.type,
                           observable.keyed, out, body);
        }
        for (const services::ManifestMethod& method : service.methods) {
            add_method(writer, service.cpp_type, method.name, method.params, method.returns,
                       method.async, out, body);
        }
    }
    for (const ir::Store& store : module.stores) {
        const std::string type = "tessera::store::" + store.name;
        headers.insert(store.name + ".store.hpp");
        add_observable(writer, type, "state", store.state_type, false, out, body);
        for (const ir::StoreAction& action : store.actions) {
            add_method(writer, type, action.name, action.params, "void", false, out, body);
        }
    }

    std::string& text = out.text;
    text = "// Generated by tessera_dev_bridge from ui/services.json and the program's stores.\n"
           "// Part of a development binary only; do not edit.\n"
           "#include \"tessera/dev/run.hpp\"\n";
    for (const std::string& header : headers) {
        text += "#include \"" + header + "\"\n";
    }
    text += "\nnamespace {\n\nnamespace bridge = tessera::dev::bridge;\n\n";
    writer.records(text);
    text +=
        "\n[[maybe_unused]] const auto nothing = [](const auto&) { return bridge::Value::null(); "
        "};\n\nvoid register_bridges([[maybe_unused]] bridge::Registry& registry) {\n" +
        body +
        "}\n\n} // namespace\n\n"
        "int main(int argc, char** argv) {\n"
        "    return tessera::dev::run_cli(argc, argv,\n"
        "                                 {&tessera::dev::make_app, &register_bridges, "
        "TESSERA_DEV_PROJECT_DIR});\n"
        "}\n";
    return out;
}

} // namespace tessera::dev
