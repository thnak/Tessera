// SPDX-License-Identifier: MIT
//
// `TestApp`'s assertions. Each takes the caller's location so a failure sink points at the test.
#include "tessera/testing/test_app.hpp"

#include <string>

namespace tessera::testing {

bool TestApp::expect_text(std::uint64_t automation_id, std::string_view expected,
                          std::string_view what, std::source_location where) const {
    const std::optional<std::string> actual = text_of(automation_id);
    if (!actual.has_value()) {
        return expect(false,
                      std::string(what) + ": node " + std::to_string(automation_id) +
                          " has no text payload",
                      where);
    }
    if (*actual == expected) {
        return true;
    }
    return expect(false,
                  std::string(what) + ": node " + std::to_string(automation_id) + " text is \"" +
                      *actual + "\", expected \"" + std::string(expected) + "\"",
                  where);
}

bool TestApp::expect_exists(std::uint64_t automation_id, std::string_view what,
                            std::source_location where) const {
    if (find(automation_id) != nullptr) {
        return true;
    }
    return expect(false,
                  std::string(what) + ": node " + std::to_string(automation_id) + " is absent",
                  where);
}

bool TestApp::expect_absent(std::uint64_t automation_id, std::string_view what,
                            std::source_location where) const {
    if (find(automation_id) == nullptr) {
        return true;
    }
    return expect(false,
                  std::string(what) + ": node " + std::to_string(automation_id) +
                      " is present but should be absent",
                  where);
}

} // namespace tessera::testing
