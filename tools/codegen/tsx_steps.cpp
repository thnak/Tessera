// SPDX-License-Identifier: MIT

// The tessera_tsx step language and its execution: parse the script, then
// play each step on one PreviewSession. Parsing mirrors
// tests/parity/parity_runner.cpp's token rules (`call`/`click`, the same
// argument tokens) and extends them with the input steps the session
// already dispatches; execution mirrors `run_input_script`'s click path
// (find, press, release) and adds the focused-field verbs the canvas uses.

#include "scene_session.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/element_kind.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/state_snapshot.hpp"
#include "tsx_steps.hpp"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::cli {
namespace {

namespace ui = tessera::ui;

// One whitespace-delimited word from `rest`, advancing past it.
std::string_view take_word(std::string_view& rest) {
    const std::size_t first = rest.find_first_not_of(" \t");
    if (first == std::string_view::npos) {
        rest = {};
        return {};
    }
    rest = rest.substr(first);
    const std::size_t end = rest.find_first_of(" \t");
    const std::string_view word = rest.substr(0, end);
    rest = end == std::string_view::npos ? std::string_view() : rest.substr(end);
    return word;
}

// The parity runner's argument token: an int, a float, `true`/`false`, or a
// double-quoted string with `\"` and `\\` escapes (any other escape keeps
// the escaped character). Returns false with `error` naming the token.
bool take_argument(std::string_view& rest, eval::Value& out, std::string& error) {
    const std::string_view word = take_word(rest);
    if (word.empty()) {
        error = "an argument is missing";
        return false;
    }
    if (word.front() == '"') {
        std::string text;
        std::size_t index = 1;
        bool closed = false;
        while (index < word.size()) {
            const char character = word[index];
            if (character == '\\' && index + 1 < word.size()) {
                text.push_back(word[index + 1]);
                index += 2;
                continue;
            }
            if (character == '"') {
                closed = true;
                ++index;
                break;
            }
            text.push_back(character);
            ++index;
        }
        if (!closed || index != word.size()) {
            error = "the string `" + std::string(word) + "` is not terminated";
            return false;
        }
        out = eval::Value::of_string(std::move(text));
        return true;
    }
    if (word == "true" || word == "false") {
        out = eval::Value::of_bool(word == "true");
        return true;
    }
    if (word.find_first_of(".eE") == std::string_view::npos) {
        long long whole = 0;
        const auto [ptr, code] = std::from_chars(word.data(), word.data() + word.size(), whole);
        if (code == std::errc{} && ptr == word.data() + word.size()) {
            out = eval::Value::of_int(static_cast<int>(whole));
            return true;
        }
    }
    double number = 0.0;
    const auto [ptr, code] = std::from_chars(word.data(), word.data() + word.size(), number);
    if (code == std::errc{} && ptr == word.data() + word.size()) {
        out = eval::Value::of_float(number);
        return true;
    }
    error = "`" + std::string(word) + "` is not an int, float, bool or \"quoted string\"";
    return false;
}

// A double-quoted string spanning the rest of the line (`type`'s payload
// may hold spaces). The closing quote ends it; trailing words are an error.
bool take_quoted_text(std::string_view& rest, std::string& out, std::string& error) {
    const std::size_t first = rest.find_first_not_of(" \t");
    if (first == std::string_view::npos || rest[first] != '"') {
        error = "a double-quoted string is expected";
        return false;
    }
    std::size_t index = first + 1;
    bool closed = false;
    while (index < rest.size()) {
        const char character = rest[index];
        if (character == '\\' && index + 1 < rest.size()) {
            out.push_back(rest[index + 1]);
            index += 2;
            continue;
        }
        if (character == '"') {
            closed = true;
            ++index;
            break;
        }
        out.push_back(character);
        ++index;
    }
    if (!closed) {
        error = "the string is not terminated";
        return false;
    }
    if (rest.find_first_not_of(" \t", index) != std::string_view::npos) {
        error = "nothing may follow the closing quote";
        return false;
    }
    rest = rest.substr(index);
    return true;
}

bool take_id(std::string_view& rest, std::uint64_t& out, std::string& error) {
    const std::string_view word = take_word(rest);
    const auto [ptr, code] = std::from_chars(word.data(), word.data() + word.size(), out);
    if (word.empty() || code != std::errc{} || ptr != word.data() + word.size()) {
        error = "an automation id (a decimal number) is expected, got `" + std::string(word) + "`";
        return false;
    }
    return true;
}

bool take_whole(std::string_view& rest, std::int64_t& out, std::string& error) {
    const std::string_view word = take_word(rest);
    const auto [ptr, code] = std::from_chars(word.data(), word.data() + word.size(), out);
    if (word.empty() || code != std::errc{} || ptr != word.data() + word.size() || out < 0) {
        error = "a non-negative whole number is expected, got `" + std::string(word) + "`";
        return false;
    }
    return true;
}

// The key spellings a script names: the logical keys of `ui::key` plus the
// printable letters and digits (their upper-case ASCII codes, as the HAL
// carries them). `Enter` is the spelling the forms fixture uses.
bool key_from(std::string_view word, std::uint32_t& out) {
    static constexpr std::pair<std::string_view, std::uint32_t> kKeys[] = {
        {"Enter", ui::key::kEnter},
        {"Escape", ui::key::kEscape},
        {"Tab", ui::key::kTab},
        {"Backspace", ui::key::kBackspace},
        {"Delete", ui::key::kDelete},
        {"Insert", ui::key::kInsert},
        {"Home", ui::key::kHome},
        {"End", ui::key::kEnd},
        {"PageUp", ui::key::kPageUp},
        {"PageDown", ui::key::kPageDown},
        {"ArrowLeft", ui::key::kArrowLeft},
        {"ArrowUp", ui::key::kArrowUp},
        {"ArrowDown", ui::key::kArrowDown},
        {"ArrowRight", ui::key::kArrowRight},
        {"Space", ui::key::kSpace},
    };
    for (const auto& [name, code] : kKeys) {
        if (word == name) {
            out = code;
            return true;
        }
    }
    if (word.size() == 1) {
        const unsigned char character = static_cast<unsigned char>(word.front());
        if ((character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') ||
            (character >= '0' && character <= '9')) {
            out = static_cast<std::uint32_t>(
                character >= 'a' && character <= 'z' ? character - 'a' + 'A' : character);
            return true;
        }
    }
    if (word.rfind("F", 0) == 0 && word.size() >= 2 && word.size() <= 3) {
        std::uint32_t number = 0;
        const auto [ptr, code] =
            std::from_chars(word.data() + 1, word.data() + word.size(), number);
        if (code == std::errc{} && ptr == word.data() + word.size() && number >= 1 &&
            number <= 12) {
            out = ui::key::kF1 + number - 1;
            return true;
        }
    }
    return false;
}

std::string line_error(std::size_t line, std::string_view message) {
    return "line " + std::to_string(line) + ": " + std::string(message);
}

// The cells whose value differs between two snapshots, by name, in snapshot
// order. A list cell compares element-wise; scalars compare by variant.
bool same_scalar(const ui::StateScalar& a, const ui::StateScalar& b) {
    return a == b;
}

std::vector<std::string> changed_cells(const ui::StateSnapshot& before,
                                       const ui::StateSnapshot& after) {
    std::vector<std::string> changed;
    for (std::size_t index = 0; index < after.size(); ++index) {
        bool differs = index >= before.size();
        if (!differs && before[index].name != after[index].name) {
            differs = true;
        }
        if (!differs && before[index].is_list != after[index].is_list) {
            differs = true;
        }
        if (!differs && before[index].is_list) {
            differs = before[index].items.size() != after[index].items.size();
            for (std::size_t item = 0; !differs && item < after[index].items.size(); ++item) {
                differs = !same_scalar(before[index].items[item], after[index].items[item]);
            }
        } else if (!differs) {
            differs = !same_scalar(before[index].value, after[index].value);
        }
        if (differs) {
            changed.push_back(after[index].name);
        }
    }
    for (std::size_t index = after.size(); index < before.size(); ++index) {
        changed.push_back(before[index].name);
    }
    return changed;
}

// A node's own text: its paint text, when it carries any.
std::string_view node_text(const ui::Node& node) {
    const std::optional<ui::PaintData>& data = node.paint_data();
    return data.has_value() ? std::string_view(data->text) : std::string_view();
}

// The first rendered node whose visible text or accessible name is `label`,
// in preorder — the label spelling of a click, resolved before the same
// centre-press gesture `PreviewSession::click` performs by id.
const ui::Node* find_by_label(const ui::Node& root, std::string_view label) {
    if (!root.rendered()) {
        return nullptr;
    }
    const std::string_view text = node_text(root);
    bool matches = !label.empty() && text == label;
    if (!matches) {
        for (const ui::AriaAttribute& attribute : root.aria_attributes()) {
            if (attribute.name == "aria-label" && attribute.value == label) {
                matches = true;
                break;
            }
        }
    }
    if (matches) {
        return &root;
    }
    for (const auto& child : root.children()) {
        if (const ui::Node* found = find_by_label(*child, label)) {
            return found;
        }
    }
    return nullptr;
}

} // namespace

std::string_view tsx_script_format() noexcept {
    return "one step per line: `click <automationId|\"label\">`, `call <id> [arg...]`, "
           "`type <automationId> \"text\"`, `key <Enter|...>`, `advance <ms>`, `settle`, "
           "`snapshot` or `state`";
}

bool parse_tsx_script(std::string_view text, std::vector<TsxStep>& out, std::string& error) {
    out.clear();
    std::size_t line_number = 0;
    std::size_t begin = 0;
    while (begin <= text.size()) {
        const std::size_t end = text.find('\n', begin);
        std::string_view line = text.substr(
            begin, end == std::string_view::npos ? std::string_view::npos : end - begin);
        ++line_number;
        begin = end == std::string_view::npos ? text.size() + 1 : end + 1;

        const std::size_t first = line.find_first_not_of(" \t\r");
        if (first == std::string_view::npos) {
            continue;
        }
        const std::size_t last = line.find_last_not_of(" \t\r");
        line = line.substr(first, last - first + 1);
        if (line.front() == '#') {
            continue;
        }
        std::string_view rest = line;
        const std::string_view verb = take_word(rest);
        TsxStep step;
        step.line = line_number;
        step.kind = std::string(verb);
        if (verb == "click") {
            std::string_view probe = rest;
            if (take_word(probe).front() == '"') {
                step.kind = "click-label";
                if (!take_quoted_text(rest, step.label, error)) {
                    error = line_error(line_number, error);
                    return false;
                }
            } else if (!take_id(rest, step.automation_id, error)) {
                error = line_error(line_number, error);
                return false;
            }
            if (rest.find_first_not_of(" \t") != std::string_view::npos) {
                error = line_error(line_number, "`click` takes one target");
                return false;
            }
        } else if (verb == "call") {
            step.target = std::string(take_word(rest));
            if (step.target.empty()) {
                error = line_error(line_number, "`call` needs a handler or binding id");
                return false;
            }
            while (rest.find_first_not_of(" \t") != std::string_view::npos) {
                eval::Value argument;
                if (!take_argument(rest, argument, error)) {
                    error = line_error(line_number, error);
                    return false;
                }
                step.args.push_back(std::move(argument));
            }
        } else if (verb == "type") {
            step.kind = "type";
            if (!take_id(rest, step.automation_id, error) ||
                !take_quoted_text(rest, step.text, error)) {
                error = line_error(line_number, error);
                return false;
            }
        } else if (verb == "key") {
            const std::string_view word = take_word(rest);
            if (!key_from(word, step.key)) {
                error = line_error(line_number, "`key` needs a key name such as Enter, got `" +
                                                    std::string(word) + "`");
                return false;
            }
            if (rest.find_first_not_of(" \t") != std::string_view::npos) {
                error = line_error(line_number, "`key` takes one key");
                return false;
            }
        } else if (verb == "advance") {
            if (!take_whole(rest, step.advance_ms, error)) {
                error = line_error(line_number, error);
                return false;
            }
            if (rest.find_first_not_of(" \t") != std::string_view::npos) {
                error = line_error(line_number, "`advance` takes one amount");
                return false;
            }
        } else if (verb == "settle" || verb == "snapshot" || verb == "state") {
            if (rest.find_first_not_of(" \t") != std::string_view::npos) {
                error = line_error(line_number, "`" + std::string(verb) + "` takes no arguments");
                return false;
            }
        } else {
            error = line_error(
                line_number,
                "expected `click`, `call`, `type`, `key`, `advance`, `settle`, `snapshot` or "
                "`state`, got `" +
                    std::string(verb) + "`");
            return false;
        }
        out.push_back(std::move(step));
    }
    return true;
}

void execute_tsx_steps(PreviewSession& session, const std::vector<TsxStep>& steps,
                       std::vector<TsxStepResult>& results) {
    results.clear();
    for (std::size_t index = 0; index < steps.size(); ++index) {
        const TsxStep& step = steps[index];
        const ui::StateSnapshot before = session.state();
        TsxStepResult result;
        result.step = index;
        result.kind = step.kind;

        if (step.kind == "click") {
            const PreviewClickResult click = session.click(step.automation_id);
            result.found = click.found;
            result.dispatched = click.dispatched;
            result.ran = click.ran;
            result.unrun = click.unrun;
            result.unrun_reason = session.last_unrun_reason();
        } else if (step.kind == "click-label") {
            const ui::Node* node = find_by_label(session.root(), step.label);
            result.found = node != nullptr;
            if (node != nullptr && node->automation_id() != 0) {
                const PreviewClickResult click = session.click(node->automation_id());
                result.dispatched = click.dispatched;
                result.ran = click.ran;
                result.unrun = click.unrun;
                result.unrun_reason = session.last_unrun_reason();
            }
        } else if (step.kind == "call") {
            // The parity runner's other verb, in session form: run the named
            // handler's (or binding preview's) body against the root scope.
            // A body that cannot run — a payload parameter, an evaluator
            // error, the budget — reports unrun with the session's reason.
            if (session.call_handler(step.target, step.args)) {
                result.ran.push_back(step.target);
                result.dispatched = true;
            } else {
                result.unrun.push_back(step.target);
                result.unrun_reason = session.last_unrun_reason();
            }
        } else if (step.kind == "type") {
            // Click the field first (focus), then send the text through the
            // router, exactly as the canvas types into its focused field.
            const PreviewClickResult focus = session.click(step.automation_id);
            result.found = focus.found;
            PreviewInput input;
            input.kind = PreviewInput::Kind::Text;
            input.text = step.text;
            result.dispatched = session.dispatch(input);
            result.ran = session.last_ran();
            result.unrun = session.last_unrun();
            result.unrun_reason = session.last_unrun_reason();
        } else if (step.kind == "key") {
            PreviewInput input;
            input.kind = PreviewInput::Kind::KeyDown;
            input.key = step.key;
            result.dispatched = session.dispatch(input);
            result.ran = session.last_ran();
            result.unrun = session.last_unrun();
            result.unrun_reason = session.last_unrun_reason();
        } else if (step.kind == "advance") {
            // The session clock (ADR-104): resumes the async-effect runs whose sleep elapsed.
            session.advance(static_cast<std::uint64_t>(std::max<std::int64_t>(step.advance_ms, 0)));
            result.dispatched = true;
        } else {
            // settle / snapshot / state: every dispatch already settles its tree, so these
            // move nothing beyond the state they report.
            result.dispatched = false;
        }

        result.state = session.state();
        result.changed = changed_cells(before, result.state);
        results.push_back(std::move(result));
    }
}

} // namespace tessera::compiler::codegen::cli
