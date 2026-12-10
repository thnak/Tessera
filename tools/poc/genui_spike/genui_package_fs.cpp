// SPDX-License-Identifier: MIT

#include "genui_compile.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace tessera::genui_spike {

PackageSources PackageSources::from_directory(const std::string& directory) {
    namespace fs = std::filesystem;
    PackageSources out;
    std::error_code ec;
    if (!fs::is_directory(directory, ec)) {
        return out;
    }
    std::vector<fs::path> files;
    for (auto it = fs::recursive_directory_iterator(directory, ec);
         !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (it->is_regular_file() && it->path().extension() == ".tsx") {
            files.push_back(it->path());
        }
    }
    std::ranges::sort(files);
    for (const fs::path& file : files) {
        std::ifstream in(file, std::ios::binary);
        std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const std::string relative = fs::relative(file, directory).generic_string();
        out.add(std::string(kRoot) + "/" + relative, std::move(text));
    }
    return out;
}

} // namespace tessera::genui_spike
