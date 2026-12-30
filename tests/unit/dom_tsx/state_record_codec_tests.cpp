// SPDX-License-Identifier: MIT
//
// The rules of `state_record_codec.hpp` (ADR-154) on the types a component cannot show easily:
// numeric limits, non-finite floats, nullable nesting and unwritable text.

#include "tessera/appfw/state_record_codec.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/expect.hpp"

#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <vector>

namespace {

namespace appfw = tessera::appfw;
namespace testing = tessera::testing;

template<typename T> std::string encode(const T& value) {
    std::string out;
    appfw::tessera_state_encode(out, value);
    return out;
}

template<typename T> void round_trip(const T& value, const std::string& text, const char* what) {
    testing::expect_eq(encode(value), text, what);
    T read{};
    testing::expect(appfw::state_read(text, read) == appfw::StateRead::Ok, what);
    testing::expect(read == value, what);
}

void test_round_trips() {
    testing::note_case("round_trips");
    round_trip(std::vector<bool>{true, false}, "[true,false]", "bools");
    round_trip(std::vector<std::int8_t>{-128, 127}, "[-128,127]", "int8");
    round_trip(std::numeric_limits<std::int64_t>::min(), "-9223372036854775808", "int64");
    round_trip(std::vector<double>{2.0, 0.1, 1e300}, "[2.0,0.1,1e+300]", "doubles");
    round_trip(9223372036854775808.0, encode(9223372036854775808.0), "a double above int64");
    round_trip(std::vector<std::optional<std::string>>{std::nullopt, "a\n\"\x01"},
               R"([null,"a\n\"\u0001"])", "nullable strings");
    round_trip(std::optional<std::vector<int>>{}, "null", "a null list");
}

void test_non_finite_floats_become_nan() {
    testing::note_case("non_finite_floats_become_nan");
    const std::vector<float> value{std::numeric_limits<float>::infinity()};
    testing::expect_eq(encode(value), std::string("[null]"), "written as null");
    std::vector<float> read;
    testing::expect(appfw::state_read("[null]", read) == appfw::StateRead::Ok, "reads");
    testing::expect(read.size() == 1 && std::isnan(read[0]), "as NaN");
}

template<typename T> void rejects(const std::string& text, T value) {
    const T before = value;
    testing::expect(appfw::state_read(text, value) == appfw::StateRead::Rejected, text);
    testing::expect(value == before, "and nothing changes");
}

void test_rejections() {
    testing::note_case("rejections");
    rejects("200", std::int8_t{1});
    rejects("-1", std::uint32_t{1});
    rejects("1.5", 1);
    rejects("1e300", 1.0F);
    rejects("\"1\"", 1);
    rejects("[1,2,\"3\"]", std::vector<int>{9});
    rejects("[1", std::vector<int>{9});
    rejects("\"\xff\"", std::string("kept"));
    rejects("18446744073709551615", std::uint32_t{1});
    rejects('"' + std::string(appfw::kStateJsonMaxBytes, 'a') + '"', std::string("kept"));
    rejects(std::string(65, '[') + std::string(65, ']'), std::vector<int>{9});
}

} // namespace

int main() {
    test_round_trips();
    test_non_finite_floats_become_nan();
    test_rejections();
    if (testing::failures() != 0) {
        return 1;
    }
    tessera::testing::out() << "state record codec tests passed\n";
    return 0;
}
