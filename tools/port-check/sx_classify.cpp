// SPDX-License-Identifier: MIT

#include "sx_classify.hpp"
#include "sx_names.hpp"
#include "sx_parse.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <optional>
#include <set>
#include <sstream>
#include <utility>

namespace tessera::port_check {
namespace {

using Declarations = std::vector<std::pair<std::string, std::string>>;

struct Rule {
    std::string media; // `(min-width: 900px)`, empty for the base rule
    std::string selector;
    Declarations declarations;
};

std::string trimmed(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front())) != 0) {
        s.remove_prefix(1);
    }
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back())) != 0) {
        s.remove_suffix(1);
    }
    return std::string(s);
}

bool starts_with(std::string_view text, std::string_view prefix) {
    return text.substr(0, prefix.size()) == prefix;
}

std::optional<double> as_number(std::string_view text) {
    if (text.empty()) {
        return std::nullopt;
    }
    std::size_t i = text[0] == '-' ? 1 : 0;
    bool digits = false;
    bool dot = false;
    for (; i < text.size(); ++i) {
        if (std::isdigit(static_cast<unsigned char>(text[i])) != 0) {
            digits = true;
        } else if (text[i] == '.' && !dot) {
            dot = true;
        } else {
            return std::nullopt;
        }
    }
    return digits ? std::optional<double>(std::strtod(std::string(text).c_str(), nullptr))
                  : std::nullopt;
}

std::string number_text(double value) {
    std::ostringstream out;
    out << value;
    return out.str();
}

// The inside of a plain string literal (no `${}`), or nullopt.
std::optional<std::string> as_string_literal(std::string_view text) {
    if (text.size() < 2) {
        return std::nullopt;
    }
    const char quote = text.front();
    if ((quote != '"' && quote != '\'' && quote != '`') || text.back() != quote) {
        return std::nullopt;
    }
    const std::string_view inner = text.substr(1, text.size() - 2);
    if (inner.find(quote) != std::string_view::npos || inner.find('\\') != std::string_view::npos ||
        (quote == '`' && inner.find("${") != std::string_view::npos)) {
        return std::nullopt;
    }
    return std::string(inner);
}

// A key that selects rather than names a property: `&:hover`, `.child`, `@media ...`.
bool is_selector_key(std::string_view key) {
    return key.find_first_of("&@:. >[#+~") != std::string_view::npos;
}

class Classifier {
public:
    Classifier(const SxParse& parse, const SxOptions& options, SxResult& result)
        : theme_(parse.theme_name),
          class_selector_("." + options.class_name),
          result_(result) {
        walk(parse.entries, class_selector_, "");
    }

    void finish() {
        std::ostringstream css;
        for (const SxDiagnostic& item : result_.manual) {
            css << "/* sx-classify: manual - " << item.key << ": " << item.message << " */\n";
        }
        std::vector<std::string> medias;
        for (const Rule& rule : rules_) {
            if (!rule.media.empty() &&
                std::find(medias.begin(), medias.end(), rule.media) == medias.end()) {
                medias.push_back(rule.media);
            }
        }
        for (const Rule& rule : rules_) {
            if (rule.media.empty()) {
                print_rule(css, rule, "");
            }
        }
        for (const std::string& media : medias) {
            css << "@media " << media << " {\n";
            for (const Rule& rule : rules_) {
                if (rule.media == media) {
                    print_rule(css, rule, "  ");
                }
            }
            css << "}\n";
        }
        result_.stylesheet = css.str();
        result_.theme_tokens.assign(tokens_.begin(), tokens_.end());
        std::ostringstream attribute;
        for (std::size_t i = 0; i < result_.custom_properties.size(); ++i) {
            attribute << (i == 0 ? "style={{ " : ", ") << '"' << result_.custom_properties[i].first
                      << "\": " << result_.custom_properties[i].second;
        }
        if (!result_.custom_properties.empty()) {
            attribute << " }}";
        }
        result_.style_attribute = attribute.str();
    }

private:
    static void print_rule(std::ostringstream& css, const Rule& rule, const std::string& indent) {
        if (rule.declarations.empty()) {
            return;
        }
        css << indent << rule.selector << " {\n";
        for (const auto& [property, value] : rule.declarations) {
            css << indent << "  " << property << ": " << value << ";\n";
        }
        css << indent << "}\n";
    }

    void manual(const std::string& key, const std::string& message) {
        result_.manual.push_back({key, message});
    }

    void declare(const std::string& selector, const std::string& media, const std::string& property,
                 const std::string& value) {
        for (Rule& rule : rules_) {
            if (rule.selector != selector || rule.media != media) {
                continue;
            }
            for (auto& entry : rule.declarations) {
                if (entry.first == property) {
                    entry.second = value; // a later key overrides, as in the object
                    return;
                }
            }
            rule.declarations.emplace_back(property, value);
            return;
        }
        rules_.push_back({media, selector, {{property, value}}});
    }

    std::string token(const std::string& name) {
        tokens_.insert(name);
        ++result_.theme_count;
        return "var(" + name + ")";
    }

    // `theme.palette.primary.main`, `theme.spacing(2)`, `alpha(<theme expr>, 0.5)`.
    std::optional<std::string> theme_expression(const std::string& text) {
        const std::string expr = trimmed(text);
        if (starts_with(expr, "alpha(") && expr.back() == ')') {
            const std::string inside = expr.substr(6, expr.size() - 7);
            int depth = 0;
            std::size_t comma = std::string::npos;
            for (std::size_t i = 0; i < inside.size(); ++i) {
                depth += inside[i] == '(' ? 1 : (inside[i] == ')' ? -1 : 0);
                if (inside[i] == ',' && depth == 0) {
                    comma = i;
                }
            }
            const auto amount = comma == std::string::npos
                                    ? std::nullopt
                                    : as_number(trimmed(inside.substr(comma + 1)));
            if (!amount) {
                return std::nullopt;
            }
            const auto base = theme_expression(inside.substr(0, comma));
            if (!base) {
                return std::nullopt;
            }
            return "color-mix(in srgb, " + *base + " " + number_text(*amount * 100) +
                   "%, transparent)";
        }
        const std::string palette = theme_ + ".palette.";
        if (starts_with(expr, palette)) {
            const auto name = palette_token(expr.substr(palette.size()));
            return name ? std::optional<std::string>(token(*name)) : std::nullopt;
        }
        const std::string spacing = theme_ + ".spacing(";
        if (starts_with(expr, spacing) && expr.back() == ')') {
            const auto count =
                as_number(trimmed(expr.substr(spacing.size(), expr.size() - spacing.size() - 1)));
            if (!count) {
                return std::nullopt;
            }
            ++result_.static_count;
            return number_text(*count * 8) + "px";
        }
        if (expr == theme_ + ".shape.borderRadius") {
            return token("--radius-md");
        }
        return std::nullopt;
    }

    std::string custom_property(const std::string& property, const std::string& tag,
                                const std::string& expression) {
        std::string name = "--sx-" + property + tag;
        for (int n = 2;; ++n) {
            const auto found =
                std::find_if(result_.custom_properties.begin(), result_.custom_properties.end(),
                             [&](const auto& entry) { return entry.first == name; });
            if (found == result_.custom_properties.end()) {
                result_.custom_properties.emplace_back(name, expression);
                break;
            }
            if (found->second == expression) {
                break;
            }
            name = "--sx-" + property + tag + "-" + std::to_string(n);
        }
        ++result_.dynamic_count;
        return "var(" + name + ")";
    }

    // The CSS value for one `sx` value expression, or nullopt after recording manual work.
    std::optional<std::string> value(const std::string& key, const std::string& property,
                                     const std::string& tag, const std::string& text) {
        if (const auto number = as_number(text)) {
            ++result_.static_count;
            if (*number == 0) {
                return std::string("0");
            }
            if (is_spacing_property(property)) {
                return number_text(*number * 8) + "px";
            }
            if (is_sizing_property(property) && *number > -1 && *number < 1) {
                return number_text(*number * 100) + "%";
            }
            return is_unitless_property(property) ? number_text(*number)
                                                  : number_text(*number) + "px";
        }
        if (const auto literal = as_string_literal(text)) {
            if (is_color_property(property)) {
                if (const auto name = palette_token(*literal)) {
                    return token(*name);
                }
            }
            ++result_.static_count;
            return *literal;
        }
        std::string body = text;
        const std::size_t arrow = text.find("=>");
        if (arrow != std::string::npos) {
            body = trimmed(text.substr(arrow + 2));
            if (body.size() >= 2 && body.front() == '(' && body.back() == ')') {
                body = trimmed(body.substr(1, body.size() - 2));
            }
        }
        if (arrow != std::string::npos || starts_with(text, theme_ + ".") ||
            starts_with(text, "alpha(" + theme_ + ".")) {
            if (const auto mapped = theme_expression(body)) {
                return mapped;
            }
            manual(key, "the theme expression `" + body + "` has no token mapping");
            return std::nullopt;
        }
        if (is_spacing_property(property) || is_sizing_property(property)) {
            manual(key,
                   "check: the dynamic value of `" + property +
                       "` is a final length; MUI would scale a number by 8px or read <= 1 as a "
                       "fraction");
        }
        return custom_property(property, tag, text);
    }

    void walk(const std::vector<SxEntry>& entries, const std::string& selector,
              const std::string& media) {
        for (const SxEntry& entry : entries) {
            if (entry.key.empty() && !entry.spread) {
                manual("''", "an empty key names no property");
                continue;
            }
            if (entry.spread || entry.computed) {
                manual(entry.spread ? "..." + entry.value : "[" + entry.key + "]",
                       entry.spread ? "a spread has unknown keys; write the entries out"
                                    : "a computed key is not known at build time");
                continue;
            }
            if (entry.is_object && is_selector_key(entry.key)) {
                nested(entry, selector, media);
            } else if (entry.is_object) {
                responsive(entry, selector, media);
            } else if (is_selector_key(entry.key)) {
                manual(entry.key, "a selector key needs an object value");
            } else {
                for (const std::string& property : sx_properties(entry.key)) {
                    if (auto css = value(entry.key, property, tag_for(selector), entry.value)) {
                        declare(selector, media, property, *css);
                    }
                }
            }
        }
    }

    // A custom property name part for a nested selector, so `&:hover` and the base do not clash.
    std::string tag_for(const std::string& selector) const {
        std::string tag;
        for (std::size_t i = class_selector_.size(); i < selector.size(); ++i) {
            const char c = selector[i];
            tag += std::isalnum(static_cast<unsigned char>(c)) != 0 ? c : '-';
        }
        return tag.empty() ? tag
                           : "-" + tag.substr(tag.find_first_not_of('-') == std::string::npos
                                                  ? 0
                                                  : tag.find_first_not_of('-'));
    }

    void nested(const SxEntry& entry, const std::string& selector, const std::string& media) {
        if (starts_with(entry.key, "@media")) {
            if (!media.empty()) {
                manual(entry.key, "a media query nested in another is not classified");
                return;
            }
            walk(entry.children, selector, trimmed(entry.key.substr(6)));
            return;
        }
        if (entry.key.front() == '@') {
            manual(entry.key, "only @media blocks are classified");
            return;
        }
        std::string resolved;
        if (entry.key.find('&') == std::string::npos) {
            resolved = selector + " " + entry.key;
        } else {
            for (const char c : entry.key) {
                resolved += c == '&' ? selector : std::string(1, c);
            }
        }
        walk(entry.children, resolved, media);
    }

    void responsive(const SxEntry& entry, const std::string& selector, const std::string& media) {
        const bool all_breakpoints =
            std::all_of(entry.children.begin(), entry.children.end(), [](const SxEntry& child) {
                return !child.is_object && !child.spread && !child.computed &&
                       breakpoint_min_width(child.key).has_value();
            });
        if (!all_breakpoints || !media.empty()) {
            manual(entry.key, "an object value must be breakpoints (xs, sm, md, lg, xl)");
            return;
        }
        ++result_.responsive_count;
        for (const std::string& property : sx_properties(entry.key)) {
            for (const SxEntry& child : entry.children) {
                const int width = *breakpoint_min_width(child.key);
                const std::string tag = tag_for(selector) + (width == 0 ? "" : "-" + child.key);
                if (auto css = value(entry.key, property, tag, child.value)) {
                    declare(selector,
                            width == 0 ? "" : "(min-width: " + std::to_string(width) + "px)",
                            property, *css);
                }
            }
        }
    }

    std::string theme_;
    std::string class_selector_;
    SxResult& result_;
    std::vector<Rule> rules_;
    std::set<std::string> tokens_;
};

} // namespace

SxResult classify_sx(std::string_view sx_text, const SxOptions& options) {
    SxResult result;
    const SxParse parse = parse_sx_object(sx_text);
    if (!parse.error.empty()) {
        result.error = parse.error;
        return result;
    }
    Classifier classifier(parse, options, result);
    classifier.finish();
    return result;
}

std::string render_sx_text(const SxResult& result) {
    if (!result.error.empty()) {
        return "sx-classify: " + result.error + "\n";
    }
    std::ostringstream out;
    out << "/* stylesheet */\n" << result.stylesheet;
    if (!result.style_attribute.empty()) {
        out << "\n// element\n" << result.style_attribute << "\n";
    }
    if (!result.theme_tokens.empty()) {
        out << "\n// theme tokens the stylesheet reads (the bundled themes define the built-in "
               "ones)\n";
        for (const std::string& token : result.theme_tokens) {
            out << "//   " << token
                << (is_builtin_token(token) ? "" : "  (define in the project theme)") << "\n";
        }
    }
    out << "\n// " << result.static_count << " static, " << result.theme_count << " theme, "
        << result.dynamic_count << " dynamic, " << result.responsive_count << " responsive, "
        << result.manual.size() << " manual\n";
    return out.str();
}

} // namespace tessera::port_check
