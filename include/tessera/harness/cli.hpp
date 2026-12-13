// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/harness/line_transport.hpp"
#include "tessera/harness/text_sink.hpp"

#include <span>
#include <string_view>

namespace tessera::harness {

class SessionClock;

// Version reported by `tessera --version`. The harness slice ships ahead of the project version
// so a script can pin the protocol it was written against.
inline constexpr std::string_view kHarnessCliVersion = "0.1.0";

[[nodiscard]] std::string_view cli_usage() noexcept;

// Runs one `tessera` invocation. `args` excludes argv[0]. Returns the documented section 3 exit
// codes: 0 pass/help/version, 1 assertion or audit failure, 2 invalid script/config. The skeleton
// parses the documented flags and rejects `--script` with a diagnostic until the script runner
// lands; it never touches a runtime. `out`/`err` are text sinks (`text_sink.hpp`): the process
// streams in `cli_main.cpp`, a `StringSink` in tests - the bytes are the same either way.
[[nodiscard]] int run_cli(std::span<const std::string_view> args, TextSink& out, TextSink& err);

// Same, but `tessera headless` without --script serves the stdio protocol on `serve_transport`
// instead of the process's stdin/stdout. Tests inject an in-process transport here; the overload
// above uses a StdioTransport over the real handles. `--script` runs ignore the transport.
[[nodiscard]] int run_cli(std::span<const std::string_view> args, TextSink& out, TextSink& err,
                          LineTransport* serve_transport);

// Same as run_cli, with the clock `--mode audit` measures latency on. nullptr selects the real
// monotonic clock; tests inject a fake so threshold pass/fail never depends on the wall clock.
[[nodiscard]] int run_cli_with_audit_clock(std::span<const std::string_view> args, TextSink& out,
                                           TextSink& err, SessionClock* audit_clock);

} // namespace tessera::harness
