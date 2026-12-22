// SPDX-License-Identifier: MIT

#include "genui_fixtures.hpp"
#include "genui_instance.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <mutex>

namespace tessera::genui_spike {
namespace {

std::string trim(std::string text) {
    const auto not_space = [](unsigned char c) { return !std::isspace(c); };
    text.erase(text.begin(), std::ranges::find_if(text, not_space));
    text.erase(std::ranges::find_if(text.rbegin(), text.rend(), not_space).base(), text.end());
    return text;
}

// The text between the braces of `export type <Name>Props = { ... }`, or nullopt.
std::optional<std::string> props_body(std::string_view source, std::string_view name) {
    const std::string head = "export type " + std::string(name) + "Props = {";
    const std::size_t start = source.find(head);
    if (start == std::string_view::npos) {
        return std::nullopt;
    }
    std::size_t depth = 1;
    std::size_t index = start + head.size();
    const std::size_t begin = index;
    while (index < source.size() && depth > 0) {
        depth += source[index] == '{' ? 1 : 0;
        depth -= source[index] == '}' ? 1 : 0;
        ++index;
    }
    return std::string(source.substr(begin, index - 1 - begin));
}

// Splits the body into `name?: type` members at the top level of ; and newlines, dropping comments.
std::vector<std::string> members_of(const std::string& body) {
    std::string clean;
    for (std::size_t i = 0; i < body.size(); ++i) {
        if (body.compare(i, 2, "//") == 0) {
            while (i < body.size() && body[i] != '\n') {
                ++i;
            }
        }
        if (i < body.size()) {
            clean += body[i];
        }
    }
    std::vector<std::string> out;
    std::string current;
    int depth = 0;
    for (const char c : clean) {
        depth += (c == '(' || c == '{' || c == '[' || c == '<') ? 1 : 0;
        depth -= (c == ')' || c == '}' || c == ']' || c == '>') ? 1 : 0;
        if ((c == ';' || c == ',') && depth <= 0) {
            out.push_back(trim(current));
            current.clear();
            continue;
        }
        current += c;
    }
    if (!trim(current).empty()) {
        out.push_back(trim(current));
    }
    return out;
}

} // namespace

std::optional<std::string> read_text_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

std::string fixture(std::string_view name) {
    return read_text_file(std::string(TESSERA_GENUI_FIXTURES_DIR) + "/" + std::string(name) +
                          ".tsx")
        .value_or("");
}

const PackageSources& repository_package() {
    static const PackageSources package = PackageSources::from_directory(TESSERA_GENUI_PACKAGE_DIR);
    return package;
}

std::vector<std::string> component_names(const PackageSources& package) {
    std::vector<std::string> out;
    const std::string prefix = std::string(PackageSources::kRoot) + "/";
    for (const std::string& path : package.paths()) {
        const std::string rest = path.substr(prefix.size());
        if (rest.find('/') == std::string::npos && rest.size() > 4) {
            out.push_back(rest.substr(0, rest.size() - 4));
        }
    }
    return out;
}

namespace {

// The stable code in a diagnostic detail (`... TESSERA_IR_UNSUPPORTED: ...`), or the whole detail.
std::string code_in(const std::string& detail) {
    const std::size_t start = detail.find("TESSERA_");
    if (start == std::string::npos) {
        return detail.substr(0, 60);
    }
    std::size_t end = start;
    while (end < detail.size() &&
           (std::isupper(static_cast<unsigned char>(detail[end])) != 0 ||
            std::isdigit(static_cast<unsigned char>(detail[end])) != 0 || detail[end] == '_')) {
        ++end;
    }
    return detail.substr(start, end - start);
}

} // namespace

std::string gap_outcome(const Gap& gap) {
    auto unit = compile(gap.source, repository_package(), CompileOptions{});
    if (!unit) {
        const std::string inner = code_in(unit.error().detail);
        return "compile:" + (inner.starts_with("TESSERA_") ? inner : unit.error().code);
    }
    Instance instance(*unit, HostStyle::create({}, 320.0f, 240.0f), Instance::Options{});
    if (auto failed = instance.build()) {
        return "build:" + code_in(failed->detail);
    }
    if (gap.click.empty()) {
        return "ok";
    }
    const ClickResult clicked = instance.click(gap.click);
    if (!clicked.found) {
        return "click:not-found";
    }
    return clicked.unrun.empty() ? "ok:ran" : "click:unrun";
}

std::optional<ComponentCase> component_case(const PackageSources& package, std::string_view name) {
    const std::string* text =
        package.find(std::string(PackageSources::kRoot) + "/" + std::string(name) + ".tsx");
    if (text == nullptr) {
        return std::nullopt;
    }
    const auto body = props_body(*text, name);
    if (!body) {
        return std::nullopt;
    }
    ComponentCase out;
    out.name = std::string(name);
    std::string attributes;
    bool children = false;
    for (const std::string& member : members_of(*body)) {
        const std::size_t colon = member.find(':');
        if (colon == std::string::npos) {
            continue;
        }
        std::string prop = trim(member.substr(0, colon));
        const std::string type = trim(member.substr(colon + 1));
        if (prop.empty() || prop.back() == '?') {
            continue; // optional
        }
        std::string value;
        if (type == "string") {
            value = "\"x\"";
        } else if (type == "int") {
            value = "{1}";
        } else if (type == "boolean" || type == "bool") {
            value = "{true}";
        } else if (type == "int[]") {
            value = "{[1, 2]}";
        } else if (type == "double[]") {
            value = "{[0.5, 1.5]}";
        } else if (type == "string[]") {
            value = "{[\"a\", \"b\"]}";
        } else if (type == "Children") {
            children = true;
            continue;
        } else if (type == "ReactNode") {
            value = "{<Text>x</Text>}"; // a named slot (ADR-131)
        } else if (type == "ReactNode[]") {
            value = "{[<Text>x</Text>]}"; // an indexed slot (ADR-131)
        } else if (type.starts_with("() =>")) {
            value = "{() => setN(n + 1)}";
        } else if (type.starts_with("(") && type.find("=>") != std::string::npos &&
                   type.find("Event") == std::string::npos) {
            const std::size_t close = type.find(')');
            value = "{" + type.substr(0, close + 1) + " => setN(n + 1)}";
        } else {
            out.skipped.push_back(prop + ": " + type);
            continue;
        }
        attributes += " " + prop + "=" + value;
    }
    out.source = "import { useState } from \"tessera\";\n"
                 "import { " +
                 out.name + " } from \"tessera-ui/" + out.name +
                 "\";\n"
                 "export function Probe() {\n"
                 "  const [n, setN] = useState<int>(0);\n"
                 "  return " +
                 (children ? "<" + out.name + attributes + "><Text>x</Text></" + out.name + ">"
                           : "<" + out.name + attributes + " />") +
                 ";\n}\n";
    return out;
}

} // namespace tessera::genui_spike
