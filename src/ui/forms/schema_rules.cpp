// SPDX-License-Identifier: MIT

#include "form_rules.hpp"
#include "schema_internal.hpp"

#include <algorithm>
#include <memory>
#include <utility>

namespace tessera::ui::forms::detail {

bool has_glob_meta(std::string_view text) {
    return text.find_first_of("*?") != std::string_view::npos;
}

std::optional<std::string> regex_to_glob(std::string_view body, std::string_view flags) {
    if (!flags.empty() && flags.find_first_not_of("u") != std::string_view::npos) {
        return std::nullopt; // i, m, s, g, y change matching in ways the glob cannot express
    }
    bool anchored_start = false;
    bool anchored_end = false;
    if (!body.empty() && body.front() == '^') {
        anchored_start = true;
        body.remove_prefix(1);
    }
    if (!body.empty() && body.back() == '$') {
        std::size_t slashes = 0;
        for (std::size_t i = body.size() - 1; i > 0 && body[i - 1] == '\\'; --i) {
            ++slashes;
        }
        if (slashes % 2 == 0) {
            anchored_end = true;
            body.remove_suffix(1);
        }
    }
    std::string glob;
    const auto push_star = [&glob] {
        if (glob.empty() || glob.back() != '*') {
            glob.push_back('*');
        }
    };
    if (!anchored_start) {
        push_star();
    }
    for (std::size_t i = 0; i < body.size(); ++i) {
        const char c = body[i];
        if (c == '\\') {
            if (i + 1 >= body.size()) {
                return std::nullopt;
            }
            const char next = body[++i];
            if (std::string_view(".-/\\()[]{}|^$+").find(next) == std::string_view::npos) {
                return std::nullopt; // \d, \w, \s, \*, \? ...
            }
            glob.push_back(next);
        } else if (c == '.') {
            if (i + 1 < body.size() && body[i + 1] == '*') {
                push_star();
                ++i;
            } else if (i + 1 < body.size() && body[i + 1] == '+') {
                glob.push_back('?');
                push_star();
                ++i;
            } else if (i + 1 < body.size() && body[i + 1] == '?') {
                return std::nullopt;
            } else {
                glob.push_back('?');
            }
        } else if (std::string_view("*+?()[]{}|^$").find(c) != std::string_view::npos) {
            return std::nullopt;
        } else {
            glob.push_back(c);
        }
    }
    if (!anchored_end) {
        push_star();
    }
    if (glob.empty()) {
        return std::nullopt;
    }
    return glob;
}

SyncRule wrap_rule(SyncRule inner, bool skip_empty, std::string code, std::string message) {
    if (!skip_empty && code.empty() && message.empty()) {
        return inner;
    }
    SyncRule rule;
    rule.kind = RuleKind::Custom;
    rule.custom =
        [inner = std::move(inner), skip_empty, code = std::move(code),
         message = std::move(message)](const FormValue& value) -> std::optional<RuleIssueTemplate> {
        if (skip_empty && value.empty_string()) {
            return std::nullopt;
        }
        std::optional<RuleIssueTemplate> issue = evaluate_sync_rule(inner, value, nullptr);
        if (issue.has_value()) {
            if (!code.empty()) {
                issue->code = code;
            }
            if (!message.empty()) {
                issue->message = message;
            }
        }
        return issue;
    };
    return rule;
}

SyncRule one_of_rule(std::vector<std::string> values, bool skip_empty, std::string message) {
    SyncRule rule;
    rule.kind = RuleKind::Custom;
    rule.custom = [values = std::move(values), skip_empty, message = std::move(message)](
                      const FormValue& value) -> std::optional<RuleIssueTemplate> {
        if (value.kind != FormValueKind::String) {
            return RuleIssueTemplate{"enum", message.empty() ? "Invalid option" : message};
        }
        if (skip_empty && value.text.empty()) {
            return std::nullopt;
        }
        if (std::find(values.begin(), values.end(), value.text) != values.end()) {
            return std::nullopt;
        }
        return RuleIssueTemplate{"enum", message.empty() ? "Invalid option" : message};
    };
    return rule;
}

} // namespace tessera::ui::forms::detail
