// SPDX-License-Identifier: MIT
//
// The accessibility scenario file (tests/a11y/scenarios/): what an application must expose to any
// assistive technology. The notation is platform neutral (role and state words, window
// coordinates) so the Windows UI Automation client can read the same file.
//
//   title <window title>
//   action <role "name"> -> <name that must appear>
//   tab <role "name">               one line per Tab press, in order
//   resize <width> <height>
//   [initial] | [after-action] | [after-resize]
//   <indent><role> "<name>" states=a,b actions=x bounds=x,y,w,h

#pragma once

#include "atspi_client.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace atspi_test {

inline constexpr int kMaxTreeDepth = 16;

struct Scenario {
    std::string title;
    std::string action;
    std::string action_result;
    std::vector<std::string> tab_order;
    unsigned resize_width = 0;
    unsigned resize_height = 0;
    std::vector<std::string> initial;
    std::vector<std::string> after_action;
    std::vector<std::string> after_resize;
};

[[nodiscard]] std::optional<Scenario> load_scenario(const std::string& path);

// One tree line from what AT-SPI reported (role number, state bits).
[[nodiscard]] std::string describe_node(int depth, std::uint32_t role, std::string_view name,
                                        std::uint64_t states,
                                        const std::vector<std::string>& actions,
                                        const Rect& bounds);

[[nodiscard]] bool has_state(std::uint64_t states, std::string_view name);

} // namespace atspi_test
