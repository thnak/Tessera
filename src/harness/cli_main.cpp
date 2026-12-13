// SPDX-License-Identifier: MIT

#include "tessera/harness/cli.hpp"
#include "tessera/harness/text_sink.hpp"

#include <cstddef>
#include <iostream>
#include <string_view>
#include <vector>

int main(int argc, char** argv) {
    std::vector<std::string_view> args;
    if (argc > 1) {
        args.reserve(static_cast<std::size_t>(argc - 1));
        for (int index = 1; index < argc; ++index) {
            args.emplace_back(argv[index]);
        }
    }
    // The one place the process streams meet the CLI: adapt std::cout/std::cerr to text sinks so
    // the implementation never touches <iostream> state. The bytes are unchanged (text_sink.hpp).
    tessera::harness::StreamSink out_sink(std::cout.rdbuf());
    tessera::harness::StreamSink err_sink(std::cerr.rdbuf());
    return tessera::harness::run_cli(args, out_sink, err_sink);
}
