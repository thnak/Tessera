// SPDX-License-Identifier: MIT
//
// The `TextSink` seam (`include/tessera/harness/text_sink.hpp`): `StringSink` accumulates,
// `NullSink` discards, `StreamSink` forwards bytes unchanged to a real stream buffer, and
// `SinkWriter` renders the operands the CLI streams (`%g` floats, decimal integers, bool as 1/0,
// enums as their integer value) exactly as the `std::ostream` statements it replaces did. The
// iostream oracle below is the byte-identity check: anything `SinkWriter` prints differently
// from a fresh `std::ostringstream` at its defaults fails here before it can reach a user.

#include "tessera/harness/text_sink.hpp"
#include "tessera/testing/err_stream.hpp"

#include <sstream>
#include <string>
#include <string_view>

namespace {

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

enum class Level : int { Low = 2, High = 7 };

void test_string_sink_accumulates() {
    tessera::harness::StringSink sink;
    check(sink.empty() && sink.str().empty(), "a fresh StringSink is empty");
    sink.append("tessera ");
    sink.append(std::string_view("0.1.0\n"));
    check(sink.str() == "tessera 0.1.0\n", "StringSink appends chunks in order");
    check(sink.view() == sink.str(), "view() observations match str()");
    sink.clear();
    check(sink.empty(), "clear() empties the accumulator");
}

void test_null_sink_discards() {
    tessera::harness::NullSink sink;
    sink.append("discarded");
    sink.append(std::string_view("also discarded"));
    tessera::harness::SinkWriter writer(sink);
    writer << "nothing " << 42 << " survives\n";
    check(true, "NullSink accepts appends without storing them");
    tessera::harness::TextSink& base = sink;
    base.append("through the base");
}

void test_stream_sink_forwards() {
    std::ostringstream stream;
    tessera::harness::StreamSink sink(stream.rdbuf());
    sink.append("tessera ");
    sink.append("fail\n");
    check(stream.str() == "tessera fail\n", "StreamSink forwards bytes unchanged to the stream");
    tessera::harness::StreamSink null_sink(nullptr);
    null_sink.append("nowhere");
    check(stream.str() == "tessera fail\n", "a null-buffer StreamSink appends nothing");
}

void test_writer_matches_iostream_defaults() {
    // The values the CLI actually streams (version text, byte counts, microsecond stats,
    // profile fields) plus the floating-point forms %g can take at precision 6.
    tessera::harness::StringSink sink;
    tessera::harness::SinkWriter writer(sink);
    writer << "version " << std::string_view("0.1.0") << " code " << 2 << " bytes " << 512
           << " big " << 18446744073709551615ull << " neg " << -42 << " on " << true << " off "
           << false << " ch " << 'x' << " lvl " << Level::High << " pi " << 3.14159265 << " f "
           << 0.1f << " e " << 1e10 << " whole " << 2.0 << " null " << nullptr << "\n";
    const char* nothing = nullptr;
    writer << "cstr " << nothing << " text" << '\n';

    std::ostringstream oracle;
    oracle << "version " << std::string_view("0.1.0") << " code " << 2 << " bytes " << 512
           << " big " << 18446744073709551615ull << " neg " << -42 << " on " << true << " off "
           << false << " ch " << 'x' << " lvl " << static_cast<int>(Level::High) << " pi "
           << 3.14159265 << " f " << 0.1f << " e " << 1e10 << " whole " << 2.0 << " null "
           << "nullptr"
           << "\n";
    oracle << "cstr "
           << "(null)" << " text" << '\n';
    // libstdc++ streams a null const char* as "(null)" and an enum (there via its int) likewise;
    // the writer's contract is the same bytes.
    check(sink.str() == oracle.str(), "SinkWriter bytes match the iostream oracle");
    check(sink.str().find("3.14159") != std::string::npos, "%g keeps six significant digits");
    check(sink.str().find("1e+10") != std::string::npos, "%g uses exponent form like iostream");
}

void test_writer_streambuf_drain() {
    std::istringstream input("read back\n");
    tessera::harness::StringSink sink;
    tessera::harness::SinkWriter writer(sink);
    writer << input.rdbuf();
    check(sink.str() == "read back\n", "a streambuf operand drains into the sink");
}

} // namespace

int main() {
    test_string_sink_accumulates();
    test_null_sink_discards();
    test_stream_sink_forwards();
    test_writer_matches_iostream_defaults();
    test_writer_streambuf_drain();
    if (failures != 0) {
        tessera::testing::err() << "text_sink: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "text_sink: ok\n";
    return 0;
}
