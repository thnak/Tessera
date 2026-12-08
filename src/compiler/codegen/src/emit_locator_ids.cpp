// SPDX-License-Identifier: MIT

#include "emit_locator_ids.hpp"
#include "emit_node_support.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <variant>

namespace tessera::compiler::codegen::internal {
namespace {

const std::string* literal_text(const ir::ExprPtr& expr) {
    if (expr == nullptr || expr->kind != ir::ExprKind::Literal) {
        return nullptr;
    }
    const auto* text = std::get_if<std::string>(&expr->literal);
    return text != nullptr && !text->empty() ? text : nullptr;
}

// Mirrors the automation manifest's `name`: an aria-label, else a `label` prop, else the literal
// text; a dynamic aria-label hides the fallbacks.
const std::string* static_name(const ir::Node& node) {
    for (const char* key : {"aria-label", "label"}) {
        if (const auto found = node.props.find(key); found != node.props.end()) {
            if (const std::string* text = literal_text(found->second); text != nullptr) {
                return text;
            }
            if (std::string_view(key) == "aria-label") {
                return nullptr;
            }
        }
    }
    return literal_text(node.text);
}

// ASCII snake_case: letters and digits are kept (lowercased), every other run becomes one `_`.
// CamelCase boundaries (`TextInput`) also split.
std::string snake(std::string_view text) {
    std::string out;
    bool pending = false;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        const bool upper = c >= 'A' && c <= 'Z';
        const bool lower = c >= 'a' && c <= 'z';
        const bool digit = c >= '0' && c <= '9';
        if (!upper && !lower && !digit) {
            pending = true;
            continue;
        }
        if (upper && i > 0 && text[i - 1] >= 'a' && text[i - 1] <= 'z') {
            pending = true;
        }
        if (pending && !out.empty()) {
            out += '_';
        }
        pending = false;
        out += upper ? static_cast<char>(c - 'A' + 'a') : c;
    }
    return out;
}

struct Entry {
    std::string name;
    std::uint64_t id = 0;
};

class Collector {
public:
    std::vector<Entry> entries;

    void walk(const ir::Node& node) {
        // A looped node is a template for many rows that would share one id, so it has no constant.
        if (!node.automation_id.empty() && !node.loop.has_value()) {
            if (const auto id = parse_automation_id(node.automation_id)) {
                entries.push_back({unique_name(node), *id});
            }
        }
        for (const ir::Node& child : node.children) {
            walk(child);
        }
        if (node.fallback != nullptr) {
            walk(*node.fallback);
        }
    }

private:
    std::set<std::string> used_;
    std::map<std::string, std::size_t>
        unnamed_; // per kind, so adding a Button never renames a Text

    std::string unique_name(const ir::Node& node) {
        const std::string kind = snake(ir::node_kind_name(node.kind));
        std::string base;
        if (const std::string* text = static_name(node); text != nullptr) {
            base = snake(*text);
        }
        base = base.empty() ? kind + "_" + std::to_string(++unnamed_[kind]) : base + "_" + kind;
        if (base.front() >= '0' && base.front() <= '9') {
            base.insert(0, "n");
        }
        std::string name = base;
        for (std::size_t n = 2; !used_.insert(name).second; ++n) {
            name = base + "_" + std::to_string(n);
        }
        return name;
    }
};

} // namespace

std::vector<std::string> emit_locator_ids(const ir::Component& component) {
    Collector collector;
    collector.walk(component.root);
    std::vector<std::string> lines;
    if (collector.entries.empty()) {
        return lines;
    }
    lines.push_back("  namespace " + component.name + "_ids {");
    for (const Entry& entry : collector.entries) {
        lines.push_back("    inline constexpr std::uint64_t " + entry.name + " = " +
                        std::to_string(entry.id) + "ull;");
    }
    lines.push_back("  }");
    return lines;
}

} // namespace tessera::compiler::codegen::internal
