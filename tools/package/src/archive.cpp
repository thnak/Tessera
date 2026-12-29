// SPDX-License-Identifier: MIT

#include "archive.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <limits>
#include <set>

// stb_image_write's zlib encoder (third_party/stb, already vendored); it has no public declaration.
extern "C" unsigned char* stbi_zlib_compress(unsigned char* data, int data_len, int* out_len,
                                             int quality);

namespace tessera::packaging {
namespace {

constexpr std::size_t kBlock = 512;

void put_le(std::string& out, std::uint64_t value, int bytes) {
    for (int i = 0; i < bytes; ++i) {
        out += static_cast<char>((value >> (8 * i)) & 0xFFU);
    }
}

// The raw deflate stream: the zlib encoder's output without its 2-byte header and 4-byte Adler-32.
Result<std::string> deflate(std::string_view bytes) {
    if (bytes.size() > static_cast<std::size_t>(std::numeric_limits<int>::max() / 2)) {
        return std::unexpected("a file over 1 GiB cannot be compressed");
    }
    std::string copy(bytes);
    int length = 0;
    unsigned char* packed = stbi_zlib_compress(reinterpret_cast<unsigned char*>(copy.data()),
                                               static_cast<int>(copy.size()), &length, 8);
    if (packed == nullptr || length < 6) {
        std::free(packed);
        return std::unexpected("compression failed");
    }
    std::string out(reinterpret_cast<const char*>(packed) + 2,
                    static_cast<std::size_t>(length - 6));
    std::free(packed);
    return out;
}

void sort_tree(Tree& tree) {
    std::sort(tree.begin(), tree.end(),
              [](const Entry& a, const Entry& b) { return a.path < b.path; });
}

void octal(std::array<char, kBlock>& header, std::size_t offset, std::size_t width,
           std::uint64_t value) {
    for (std::size_t i = width - 1; i-- > 0;) {
        header[offset + i] = static_cast<char>('0' + (value & 7U));
        value >>= 3;
    }
}

Result<void> tar_header(std::string& out, std::string_view path, std::uint64_t size,
                        std::uint32_t mode, std::int64_t mtime, char type) {
    std::array<char, kBlock> header{};
    std::string_view name = path;
    std::string_view prefix;
    if (name.size() > 100) {
        // ustar splits a long path at a separator into a 155-byte prefix and a 100-byte name.
        const std::size_t slash = path.find('/', path.size() - 101);
        if (slash == std::string_view::npos || slash > 155) {
            return std::unexpected("path too long for tar: " + std::string(path));
        }
        prefix = path.substr(0, slash);
        name = path.substr(slash + 1);
    }
    std::memcpy(header.data(), name.data(), name.size());
    octal(header, 100, 8, mode);
    octal(header, 108, 8, 0);
    octal(header, 116, 8, 0);
    octal(header, 124, 12, size);
    octal(header, 136, 12, static_cast<std::uint64_t>(mtime));
    std::memset(header.data() + 148, ' ', 8);
    header[156] = type;
    std::memcpy(header.data() + 257, "ustar", 5);
    header[263] = '0';
    header[264] = '0';
    std::memcpy(header.data() + 345, prefix.data(), prefix.size());
    std::uint32_t sum = 0;
    for (const char c : header) {
        sum += static_cast<unsigned char>(c);
    }
    octal(header, 148, 7, sum);
    out.append(header.data(), header.size());
    return {};
}

// DOS date and time in UTC, so the archive does not depend on the machine's zone.
std::uint32_t dos_time(std::int64_t mtime) {
    const std::int64_t days = mtime / 86400;
    const std::int64_t seconds = mtime % 86400;
    std::int64_t year = 1970;
    std::int64_t left = days;
    const auto leap = [](std::int64_t y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; };
    while (left >= (leap(year) ? 366 : 365)) {
        left -= leap(year) ? 366 : 365;
        ++year;
    }
    constexpr std::array<int, 12> kDays{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int month = 0;
    for (;; ++month) {
        const int length =
            kDays[static_cast<std::size_t>(month)] + ((month == 1 && leap(year)) ? 1 : 0);
        if (left < length) {
            break;
        }
        left -= length;
    }
    if (year < 1980) {
        return (1U << 21) | (1U << 16); // 1980-01-01, the format's minimum
    }
    const auto date =
        static_cast<std::uint32_t>(((year - 1980) << 9) | ((month + 1) << 5) | (left + 1));
    const auto time = static_cast<std::uint32_t>(
        ((seconds / 3600) << 11) | (((seconds / 60) % 60) << 5) | ((seconds % 60) / 2));
    return (date << 16) | time;
}

} // namespace

std::uint32_t crc32(std::string_view bytes) noexcept {
    static const std::array<std::uint32_t, 256> kTable = [] {
        std::array<std::uint32_t, 256> table{};
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t c = i;
            for (int k = 0; k < 8; ++k) {
                c = (c & 1U) != 0U ? 0xEDB88320U ^ (c >> 1) : c >> 1;
            }
            table[i] = c;
        }
        return table;
    }();
    std::uint32_t crc = 0xFFFFFFFFU;
    for (const char c : bytes) {
        crc = kTable[(crc ^ static_cast<unsigned char>(c)) & 0xFFU] ^ (crc >> 8);
    }
    return crc ^ 0xFFFFFFFFU;
}

std::string base64(std::string_view bytes) {
    constexpr std::string_view kAlphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (std::size_t i = 0; i < bytes.size(); i += 3) {
        const std::size_t count = std::min<std::size_t>(3, bytes.size() - i);
        std::uint32_t group = 0;
        for (std::size_t k = 0; k < 3; ++k) {
            group = (group << 8) | (k < count ? static_cast<unsigned char>(bytes[i + k]) : 0U);
        }
        for (std::size_t k = 0; k < 4; ++k) {
            out += k <= count ? kAlphabet[(group >> (18 - 6 * k)) & 0x3FU] : '=';
        }
    }
    return out;
}

Result<std::string> write_tar(Tree tree, std::int64_t mtime) {
    sort_tree(tree);
    std::string out;
    std::set<std::string> directories;
    for (const Entry& entry : tree) {
        for (std::size_t slash = entry.path.find('/'); slash != std::string::npos;
             slash = entry.path.find('/', slash + 1)) {
            const std::string directory = entry.path.substr(0, slash + 1);
            if (directories.insert(directory).second) {
                if (auto done = tar_header(out, directory, 0, kModeExecutable, mtime, '5'); !done) {
                    return std::unexpected(done.error());
                }
            }
        }
        if (auto done = tar_header(out, entry.path, entry.data.size(), entry.mode, mtime, '0');
            !done) {
            return std::unexpected(done.error());
        }
        out += entry.data;
        out.append((kBlock - entry.data.size() % kBlock) % kBlock, '\0');
    }
    out.append(2 * kBlock, '\0');
    return out;
}

Result<std::string> gzip(std::string_view bytes) {
    Result<std::string> packed = deflate(bytes);
    if (!packed) {
        return packed;
    }
    // No name and no time in the header: the output depends on the input only.
    std::string out{'\x1f', '\x8b', '\x08', '\0', '\0', '\0', '\0', '\0', '\0', '\x03'};
    out += *packed;
    put_le(out, crc32(bytes), 4);
    put_le(out, bytes.size() & 0xFFFFFFFFU, 4);
    return out;
}

Result<std::string> write_zip(Tree tree, std::int64_t mtime, Compression compression,
                              bool zip64_end) {
    sort_tree(tree);
    if (tree.size() > 0xFFFFU) {
        return std::unexpected("too many files for a ZIP");
    }
    std::string out;
    std::string central;
    const std::uint32_t stamp = dos_time(mtime);
    for (const Entry& entry : tree) {
        std::string packed;
        std::uint32_t method = 0;
        if (compression == Compression::Deflate && !entry.data.empty()) {
            Result<std::string> result = deflate(entry.data);
            if (!result) {
                return result;
            }
            if (result->size() < entry.data.size()) {
                packed = std::move(*result);
                method = 8;
            }
        }
        const std::string_view body = method == 0 ? std::string_view(entry.data) : packed;
        const std::uint64_t offset = out.size();
        if (offset + body.size() > 0xFFFF0000ULL || entry.data.size() > 0xFFFF0000ULL) {
            return std::unexpected("the ZIP would pass 4 GiB");
        }
        std::string common;
        put_le(common, 0x0800, 2); // UTF-8 names
        put_le(common, method, 2);
        put_le(common, stamp, 4);
        put_le(common, crc32(entry.data), 4);
        put_le(common, body.size(), 4);
        put_le(common, entry.data.size(), 4);
        put_le(common, entry.path.size(), 2);
        put_le(common, 0, 2); // extra

        put_le(out, 0x04034B50, 4);
        put_le(out, 20, 2);
        out += common;
        out += entry.path;
        out += body;

        put_le(central, 0x02014B50, 4);
        put_le(central, (3U << 8) | 20U, 2); // made on Unix, so the mode below is read
        put_le(central, 20, 2);
        central += common;
        put_le(central, 0, 2); // comment
        put_le(central, 0, 2); // disk
        put_le(central, 0, 2); // internal attributes
        put_le(central, static_cast<std::uint64_t>(0100000U | entry.mode) << 16, 4);
        put_le(central, offset, 4);
        central += entry.path;
    }
    const std::uint64_t central_offset = out.size();
    out += central;
    if (zip64_end) {
        const std::uint64_t record = out.size();
        put_le(out, 0x06064B50, 4);
        put_le(out, 44, 8);
        put_le(out, 45, 2);
        put_le(out, 45, 2);
        put_le(out, 0, 8);
        put_le(out, tree.size(), 8);
        put_le(out, tree.size(), 8);
        put_le(out, central.size(), 8);
        put_le(out, central_offset, 8);
        put_le(out, 0x07064B50, 4);
        put_le(out, 0, 4);
        put_le(out, record, 8);
        put_le(out, 1, 4);
    }
    put_le(out, 0x06054B50, 4);
    put_le(out, 0, 4);
    put_le(out, tree.size(), 2);
    put_le(out, tree.size(), 2);
    put_le(out, central.size(), 4);
    put_le(out, central_offset, 4);
    put_le(out, 0, 2);
    return out;
}

} // namespace tessera::packaging
