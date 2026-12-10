// SPDX-License-Identifier: MIT

// Duplicate-key detection in the schema-local JSON reader (security review finding S13, issue
// #1488). Duplicate detection used to scan every prior member, so a wide object was quadratic: a
// 1 MiB manifest of ~87 000 short distinct keys cost ~1e9 string comparisons, a repeatable CPU
// denial of service on untrusted add-on input. The cases below are the structural pin: a duplicate
// at the end of a 50 000-member object must still be found at its exact byte offset, and the same
// wide object without the duplicate must parse. The case is sized so a quadratic regression shows
// up as CI wall time (and a very long unit-test run), not as a wrong answer. No wall clock is
// asserted: tests in this lane stay deterministic.

#include "json.hpp" // private: the schema-local reader is not part of the public API
#include "tessera/schema/manifest.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstddef>
#include <string>
#include <string_view>

namespace {

using tessera::schema::internal::JsonErrorCode;
using tessera::schema::internal::JsonParseError;
using tessera::schema::internal::parse_json;

constexpr std::size_t kMaxDepth = tessera::schema::kMaxManifestDepth;
constexpr int kWideMemberCount = 50000;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "manifest_json_scan: " << message << "\n";
        ++failures;
    }
}

std::string wide_object(int member_count, std::string_view last_member) {
    std::string text = "{";
    for (int i = 0; i < member_count; ++i) {
        text += "\"k";
        text += std::to_string(i);
        text += "\":0,";
    }
    text += last_member;
    text.push_back('}');
    return text;
}

// S13: a wide object with distinct keys parses in one pass.
void test_wide_object_parses() {
    const std::string clean = wide_object(kWideMemberCount, R"("last":0)");
    const auto parsed = parse_json(clean, kMaxDepth);
    check(parsed.has_value(), "a 50000-member object with distinct keys parses");
    if (!parsed) {
        return;
    }
    const auto* members = parsed->as_object();
    check(members != nullptr, "a wide object decodes as an object");
    if (members == nullptr) {
        return;
    }
    check(members->size() == static_cast<std::size_t>(kWideMemberCount) + 1,
          "every wide-object member is kept");
    // Document order is part of the model, so the side set must not have reordered anything.
    check(members->front().first == "k0", "the first member keeps document order");
    check(members->back().first == "last", "the last member keeps document order");
}

// S13: a duplicate at the end of the wide object is still found, at the right byte offset.
void test_wide_object_duplicate_key() {
    const std::string wide = wide_object(kWideMemberCount, R"("k0":0)");
    const auto duplicate_offset = wide.rfind(R"("k0":0})");
    check(duplicate_offset != std::string::npos, "the duplicate key is present in the fixture");

    const auto parsed = parse_json(wide, kMaxDepth);
    check(!parsed.has_value(), "a duplicate in a 50000-member object is rejected");
    if (parsed) {
        return;
    }
    check(parsed.error().code == JsonErrorCode::DuplicateKey,
          "a duplicate in a wide object reports DuplicateKey");
    check(parsed.error().offset == duplicate_offset,
          "a duplicate in a wide object reports the duplicate key's byte offset");
}

void test_duplicate_rules() {
    // Duplicate detection stays per object: the same key may appear in sibling objects.
    const auto siblings = parse_json(R"({"a":{"a":1},"b":{"a":2}})", kMaxDepth);
    check(siblings.has_value(), "duplicate keys in sibling objects are allowed");

    // Keys compare after unescaping, as the old scan did: an escape spelling of a key already
    // present is a duplicate, not a second member. The backslash is built explicitly so the
    // fixture survives editors and tooling that would decode the escape in the source text.
    const std::string backslash(1, static_cast<char>(0x5C));
    const std::string escaped_text = std::string(R"({"a":1,")") + backslash + "u0061" + R"(":2})";
    const auto escaped = parse_json(escaped_text, kMaxDepth);
    check(!escaped.has_value() && escaped.error().code == JsonErrorCode::DuplicateKey,
          "an escaped spelling of a present key is a duplicate");
    const auto escaped_offset = escaped_text.rfind(std::string(R"(")") + backslash + "u0061");
    check(!escaped.has_value() && escaped.error().offset == escaped_offset,
          "the escaped duplicate reports its own byte offset");

    // A duplicate inside a nested object is still reported against the nested object.
    const auto nested = parse_json(R"({"outer":{"x":1,"x":2}})", kMaxDepth);
    check(!nested.has_value() && nested.error().code == JsonErrorCode::DuplicateKey,
          "a duplicate in a nested object is rejected");
}

} // namespace

int main() {
    test_wide_object_parses();
    test_wide_object_duplicate_key();
    test_duplicate_rules();
    if (failures != 0) {
        tessera::testing::err() << "manifest_json_scan: " << failures << " failure(s)\n";
        return 1;
    }
    return 0;
}
