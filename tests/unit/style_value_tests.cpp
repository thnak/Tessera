// SPDX-License-Identifier: MIT

// `StyleValue` is what `ComputedStyle::find` returns: a nullable view that reads like the pointer
// it replaced. These pin the one distinction callers rely on (absent is not empty) and the
// pointer-like surface the call sites use.

#include "tessera/foundation/value/style_value.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"

#include <string>
#include <string_view>

namespace {

namespace style = tessera::ui::style;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "style_value: " << message << "\n";
        ++failures;
    }
}

} // namespace

int main() {
    const style::StyleValue none;
    check(none == nullptr && !none && !none.has_value(), "a default value is absent");
    check(none.value_or("fallback") == "fallback", "an absent value takes the fallback");

    const std::string empty;
    const style::StyleValue present_empty(&empty);
    check(present_empty != nullptr && present_empty && present_empty->empty(),
          "an empty stored value is present, not absent");
    check(present_empty.value_or("fallback").empty(), "a present empty value keeps its emptiness");

    const std::string stored = "10px";
    const style::StyleValue value(&stored);
    check(value && *value == "10px" && value->size() == 4, "reads through * and ->");
    check(std::string(*value) == "10px", "converts to an owning string when asked");
    check(value->data() == stored.data(), "views the stored bytes, no copy");

    const style::StyleValue from_null(static_cast<const std::string*>(nullptr));
    check(from_null == nullptr, "a null pointer is absent");

    style::ComputedStyle computed;
    computed.set("width", "7px");
    computed.set("--gap", "");
    check(computed.find("width") && *computed.find("width") == "7px",
          "find returns a present value");
    check(computed.find("height") == nullptr, "find returns absent for an unset property");
    check(computed.find("--gap") != nullptr && computed.find("--gap")->empty(),
          "an empty custom property is present");
    return failures == 0 ? 0 : 1;
}
