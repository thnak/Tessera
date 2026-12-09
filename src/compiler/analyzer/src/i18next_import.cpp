// SPDX-License-Identifier: MIT

#include "tessera/compiler/jsx/i18next_import.hpp"
#include "tessera/compiler/jsx/json.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <map>
#include <utility>

namespace tessera::compiler::jsx {
namespace {

constexpr std::array<std::string_view, 6> kPluralForms{"zero", "one",  "two",
                                                       "few",  "many", "other"};
constexpr std::size_t kMaxFlattenDepth = 16;
constexpr std::string_view kOrdinalMarker = "_ordinal";

struct Converter {
    std::map<std::string, std::string> out;
    std::vector<std::string>& notes;

    // One i18next string as an ICU pattern body; `in_plural` turns `{{count}}` into `#`.
    std::string pattern(const std::string& id, std::string_view text, bool in_plural) {
        std::string result;
        for (std::size_t i = 0; i < text.size(); ++i) {
            const char c = text[i];
            if (c == '{' && text.substr(i, 2) == "{{") {
                const std::size_t close = text.find("}}", i + 2);
                if (close != std::string_view::npos) {
                    std::string_view name = text.substr(i + 2, close - i - 2);
                    if (!name.empty() && name.front() == '-') {
                        name.remove_prefix(1);
                    }
                    std::string_view format;
                    const std::size_t comma = name.find(',');
                    if (comma != std::string_view::npos) {
                        format = name.substr(comma + 1);
                        name = name.substr(0, comma);
                    }
                    const auto trim = [](std::string_view& text) {
                        while (!text.empty() && text.front() == ' ') {
                            text.remove_prefix(1);
                        }
                        while (!text.empty() && text.back() == ' ') {
                            text.remove_suffix(1);
                        }
                    };
                    trim(name);
                    trim(format);
                    // `{{n, number}}`, `{{d, datetime}}` and `{{t, time}}` are ICU arguments of
                    // the same name; any other format (a custom formatter, options) is dropped.
                    std::string icu_type;
                    if (format == "number") {
                        icu_type = "number";
                    } else if (format == "datetime") {
                        icu_type = "date";
                    } else if (format == "time") {
                        icu_type = "time";
                    } else if (!format.empty()) {
                        notes.push_back(id + ": the format `" + std::string(format) + "` of `{{" +
                                        std::string(name) + "}}` is dropped");
                    }
                    if (!icu_type.empty()) {
                        result += "{" + std::string(name) + ", " + icu_type + "}";
                    } else {
                        result += in_plural && name == "count" ? std::string("#")
                                                               : "{" + std::string(name) + "}";
                    }
                    i = close + 1;
                    continue;
                }
            }
            if (c == '$' && text.substr(i, 3) == "$t(") {
                notes.push_back(id + ": nesting `$t(...)` is kept as text");
            }
            if (c == '{' || c == '}') {
                result += std::string("'") + c + "'";
            } else if (c == '#' && in_plural) {
                result += "'#'";
            } else if (c == '\'') {
                result += "''";
            } else {
                result += c;
            }
        }
        return result;
    }

    void flatten(const std::string& prefix, const json::Value::Object& object, std::size_t depth) {
        if (depth > kMaxFlattenDepth) {
            notes.push_back(prefix + ": nested deeper than " + std::to_string(kMaxFlattenDepth) +
                            " levels, skipped");
            return;
        }
        std::map<std::string, std::map<std::string, std::string_view>> plurals;
        for (const auto& [name, value] : object) {
            const std::string id = prefix.empty() ? name : prefix + "." + name;
            if (const auto text = value.as_string()) {
                const std::size_t cut = name.rfind('_');
                const std::string_view suffix = cut == std::string::npos
                                                    ? std::string_view()
                                                    : std::string_view(name).substr(cut + 1);
                if (std::ranges::find(kPluralForms, suffix) != kPluralForms.end() && cut > 0) {
                    plurals[name.substr(0, cut)][std::string(suffix)] = *text;
                    continue;
                }
                out[id] = pattern(id, *text, false);
            } else if (const auto* child = value.as_object()) {
                flatten(id, *child, depth + 1);
            } else {
                notes.push_back(id + ": not a string or an object, skipped");
            }
        }
        for (const auto& [base, forms] : plurals) {
            const std::string id = prefix.empty() ? base : prefix + "." + base;
            if (forms.count("other") == 0) {
                notes.push_back(id + ": plural forms without `_other`, skipped");
                continue;
            }
            const bool ordinal =
                base.size() > kOrdinalMarker.size() && base.ends_with(kOrdinalMarker);
            std::string body = ordinal ? "{count, selectordinal," : "{count, plural,";
            for (const std::string_view form : kPluralForms) {
                const auto found = forms.find(std::string(form));
                if (found != forms.end()) {
                    body += " " + std::string(form) + " {" + pattern(id, found->second, true) + "}";
                }
            }
            out[id] = body + "}";
        }
    }
};

void append_json_string(std::string& out, std::string_view text) {
    out += '"';
    for (const char c : text) {
        switch (c) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\t':
            out += "\\t";
            break;
        case '\r':
            out += "\\r";
            break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                constexpr std::string_view kHex = "0123456789abcdef";
                out += "\\u00";
                out += kHex[(static_cast<unsigned char>(c) >> 4) & 0xF];
                out += kHex[static_cast<unsigned char>(c) & 0xF];
            } else {
                out += c;
            }
        }
    }
    out += '"';
}

} // namespace

std::string i18next_to_icu(std::string_view text) {
    std::vector<std::string> notes;
    Converter converter{{}, notes};
    return converter.pattern(std::string(), text, false);
}

std::string flat_catalog_json(const std::map<std::string, std::string>& messages) {
    std::string out = "{";
    bool first = true;
    for (const auto& [id, text] : messages) {
        out += first ? "\n  " : ",\n  ";
        first = false;
        append_json_string(out, id);
        out += ": ";
        append_json_string(out, text);
    }
    out += first ? "}\n" : "\n}\n";
    return out;
}

std::optional<I18nextImport> import_i18next(std::string_view json_text, std::string_view ns,
                                            std::string& error) {
    json::Error parse_error;
    const auto root = json::parse(json_text, &parse_error);
    if (!root) {
        error =
            "the i18next file is not valid JSON (byte " + std::to_string(parse_error.offset) + ")";
        return std::nullopt;
    }
    const auto* object = root->as_object();
    if (object == nullptr) {
        error = "the i18next file is not a JSON object";
        return std::nullopt;
    }
    I18nextImport result;
    Converter converter{{}, result.notes};
    converter.flatten(std::string(ns), *object, 0);
    result.catalog_json = flat_catalog_json(converter.out);
    return result;
}

} // namespace tessera::compiler::jsx