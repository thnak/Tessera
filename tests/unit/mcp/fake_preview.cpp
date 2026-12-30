// SPDX-License-Identifier: MIT

// A stand-in for `tessera_preview` in the `screenshot` suite: it records its arguments beside the
// picture it is asked for and then behaves as `TESSERA_FAKE_PREVIEW` says, so each failure path of
// the tool is exercised without a GPU.

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>

namespace {

std::string mode() {
#if defined(_MSC_VER)
    char* value = nullptr;
    std::size_t length = 0;
    const bool read = _dupenv_s(&value, &length, "TESSERA_FAKE_PREVIEW") == 0 && value != nullptr;
    std::string result = read ? value : "";
    std::free(value);
    return result;
#else
    const char* value = std::getenv("TESSERA_FAKE_PREVIEW");
    return value == nullptr ? std::string() : std::string(value);
#endif
}

// A PNG signature and IHDR of 4 x 3, then `padding` bytes: enough for the tool, which reads only
// the header.
std::string picture(std::size_t padding) {
    std::string bytes("\x89PNG\r\n\x1a\n\0\0\0\x0dIHDR\0\0\0\x04\0\0\0\x03", 24);
    bytes.append(padding, 'x');
    return bytes;
}

} // namespace

int main(int argc, char** argv) {
    std::filesystem::path directory;
    std::string name;
    std::string arguments;
    for (int i = 1; i < argc; ++i) {
        const std::string argument(argv[i]);
        arguments += argument + "\n";
        if (i + 1 < argc && argument == "--png-dir") {
            directory = argv[i + 1];
        }
        if (i + 1 < argc && argument == "--png") {
            name = argv[i + 1];
        }
    }
    const std::string how = mode();
    if (how == "hang") {
        std::this_thread::sleep_for(std::chrono::seconds(60));
        return 0;
    }
    if (how == "fail") {
        std::cerr << "fake_preview: no scene in " << arguments << "\x01\xff\n";
        return 1;
    }
    if (how == "nothing") {
        return 0;
    }
    if (how == "chatty") {
        // More than a pipe holds, so a server that does not drain while waiting deadlocks.
        const std::string block(1024, '.');
        for (int i = 0; i < 512; ++i) {
            std::cout << block;
        }
        std::cout << "last words\n";
        return 3;
    }
    std::ofstream(directory / "arguments.txt", std::ios::binary) << arguments;
    const std::size_t dot = name.find_last_of('.');
    const std::string png = picture(how == "large" ? 900U * 1024U : 8U);
    std::ofstream(directory / (name.substr(0, dot) + "1.png"), std::ios::binary) << png;
    return 0;
}
