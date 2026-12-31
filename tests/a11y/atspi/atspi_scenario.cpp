// SPDX-License-Identifier: MIT

#include "atspi_scenario.hpp"

#include <array>
#include <fstream>
#include <sstream>
#include <utility>

namespace atspi_test {
namespace {

struct Numbered {
    std::uint32_t number;
    std::string_view word;
};

// `AtspiRole` and `AtspiStateType` values of at-spi2-core's atspi-constants.h, written out here on
// purpose: the test must disagree with the provider when the provider is wrong.
constexpr std::array<Numbered, 9> kRoles{{{20, "filler"},
                                          {29, "label"},
                                          {39, "panel"},
                                          {43, "button"},
                                          {61, "text"},
                                          {73, "paragraph"},
                                          {75, "application"},
                                          {79, "textbox"},
                                          {85, "section"}}};
constexpr std::array<Numbered, 11> kStates{{{4, "checked"},
                                            {7, "editable"},
                                            {8, "enabled"},
                                            {11, "focusable"},
                                            {12, "focused"},
                                            {23, "selected"},
                                            {24, "sensitive"},
                                            {25, "showing"},
                                            {30, "visible"},
                                            {36, "invalid"},
                                            {41, "checkable"}}};

constexpr std::size_t kMaxScenarioLines = 200;

std::string join(const std::vector<std::string>& words) {
    std::string out;
    for (const std::string& word : words) {
        out += out.empty() ? word : "," + word;
    }
    return out;
}

} // namespace

std::string describe_node(int depth, std::uint32_t role, std::string_view name,
                          std::uint64_t states, const std::vector<std::string>& actions,
                          const Rect& bounds) {
    std::string out(static_cast<std::size_t>(depth) * 2U, ' ');
    std::string role_word = "role" + std::to_string(role);
    for (const Numbered& entry : kRoles) {
        if (entry.number == role) {
            role_word = std::string(entry.word);
        }
    }
    std::vector<std::string> state_words;
    for (std::uint32_t bit = 0; bit < 64; ++bit) {
        if ((states & (std::uint64_t{1} << bit)) == 0) {
            continue;
        }
        std::string word = "state" + std::to_string(bit);
        for (const Numbered& entry : kStates) {
            if (entry.number == bit) {
                word = std::string(entry.word);
            }
        }
        state_words.push_back(std::move(word));
    }
    out += role_word + " \"" + std::string(name) + "\" states=" + join(state_words) +
           " actions=" + join(actions) + " bounds=" + std::to_string(bounds.x) + "," +
           std::to_string(bounds.y) + "," + std::to_string(bounds.width) + "," +
           std::to_string(bounds.height);
    return out;
}

bool has_state(std::uint64_t states, std::string_view name) {
    for (const Numbered& entry : kStates) {
        if (entry.word == name) {
            return (states & (std::uint64_t{1} << entry.number)) != 0;
        }
    }
    return false;
}

std::optional<Scenario> load_scenario(const std::string& path) {
    std::ifstream file(path);
    if (!file) {
        return std::nullopt;
    }
    Scenario scenario;
    std::vector<std::string>* section = nullptr;
    std::string line;
    for (std::size_t count = 0; count < kMaxScenarioLines && std::getline(file, line); ++count) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty() || line.front() == '#') {
            continue;
        }
        if (line == "[initial]") {
            section = &scenario.initial;
        } else if (line == "[after-action]") {
            section = &scenario.after_action;
        } else if (line == "[after-resize]") {
            section = &scenario.after_resize;
        } else if (section != nullptr) {
            section->push_back(line);
        } else if (line.starts_with("title ")) {
            scenario.title = line.substr(6);
        } else if (line.starts_with("action ")) {
            const std::size_t arrow = line.find(" -> ");
            if (arrow == std::string::npos) {
                return std::nullopt;
            }
            scenario.action = line.substr(7, arrow - 7);
            scenario.action_result = line.substr(arrow + 4);
        } else if (line.starts_with("tab ")) {
            scenario.tab_order.push_back(line.substr(4));
        } else if (line.starts_with("resize ")) {
            std::istringstream values(line.substr(7));
            values >> scenario.resize_width >> scenario.resize_height;
        } else {
            return std::nullopt;
        }
    }
    if (scenario.title.empty() || scenario.initial.empty()) {
        return std::nullopt;
    }
    return scenario;
}

} // namespace atspi_test
