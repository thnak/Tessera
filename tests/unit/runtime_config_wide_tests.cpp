// SPDX-License-Identifier: MIT

// Wide-object duplicate-key behavior of the runtime-config JSON parser (split from
// `runtime_config_tests.cpp` for the source-size budget; review small-fix batch): a 5000-member
// object parses, and a duplicate at the end is still found at its exact key offset now that the
// check is a sided set instead of a quadratic scan.

#include "tessera/runtime/config.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstddef>
#include <string>
#include <string_view>

namespace {

using tessera::parse_runtime_config;
using tessera::RuntimeConfigErrorCode;

bool expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "runtime_config_wide: " << message << "\n";
    }
    return condition;
}

// A wide object with distinct keys parses, and a duplicate at the end is still found at its key
// offset (the sided-set duplicate check replaced a quadratic scan; 5000 members keeps the case
// structural - a regression shows up as wall time, not a wrong answer). The top level is
// document-driven, so the wide object sits at the top level rather than inside `runtime` (whose
// unknown keys are semantic errors, not parse errors).
bool test_wide_object_duplicate_scan() {
    constexpr int kWideMembers = 5000;
    std::string clean = "{";
    for (int index = 0; index < kWideMembers; ++index) {
        clean += "\"k" + std::to_string(index) + "\":0,";
    }
    clean += "\"last\":0}";
    const auto parsed_clean = parse_runtime_config(clean);
    if (!expect(parsed_clean.has_value(),
                "a wide object with distinct keys parses (unknown keys are semantic, not "
                "parse errors)")) {
        return false;
    }

    std::string wide = "{";
    for (int index = 0; index < kWideMembers; ++index) {
        wide += "\"k" + std::to_string(index) + "\":0,";
    }
    wide += "\"k0\":0}";
    const std::size_t duplicate_offset = wide.rfind("\"k0\":0}");
    const auto parsed_wide = parse_runtime_config(wide);
    return expect(!parsed_wide.has_value() &&
                      parsed_wide.error().code == RuntimeConfigErrorCode::MalformedJson &&
                      parsed_wide.error().offset == duplicate_offset,
                  "a duplicate in a wide object reports the duplicate key's byte offset");
}

} // namespace

int main() {
    return test_wide_object_duplicate_scan() ? 0 : 1;
}
