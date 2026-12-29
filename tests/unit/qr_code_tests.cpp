// SPDX-License-Identifier: MIT
//
// The QR encoder behind `qrPath` (docs/specs/components/QRCode.md). The reference matrix below was
// decoded back to its text by ZXing (zxing-cpp) before it was recorded; the other checks are
// structural: the finder patterns, the capacity limits and the path against the matrix.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/qr/qr_code.hpp"

#include <array>
#include <charconv>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace ui = tessera::ui;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

// "HELLO WORLD" at level M: alphanumeric, version 1, the level raised to Q for free.
constexpr std::array<std::string_view, 21> kHello = {
    "#######.##....#######", "#.....#.#..#..#.....#", "#.###.#.#..##.#.###.#",
    "#.###.#.#.....#.###.#", "#.###.#.#.#...#.###.#", "#.....#...#...#.....#",
    "#######.#.#.#.#######", "........#............", ".##.#.##....#.#.#####",
    ".#......####....#...#", "..##.###.##...#.##...", ".##.##.#..##.#.#.###.",
    "#...#.#.#.###.###.#.#", "........##.#..#...#.#", "#######.#.#....#.##..",
    "#.....#..#.##.##.#...", "#.###.#.#.#...#######", "#.###.#..#.#.#.#...#.",
    "#.###.#.#..#.###.#..#", "#.....#.#.####...#.##", "#######....#.###....#",
};

void test_reference_matrix() {
    const auto matrix = ui::qr_encode("HELLO WORLD", ui::QrLevel::Medium);
    check(matrix.has_value() && matrix->size == 21, "HELLO WORLD is a version 1 symbol");
    if (!matrix || matrix->size != 21) {
        return;
    }
    for (int y = 0; y < 21; ++y) {
        std::string row;
        for (int x = 0; x < 21; ++x) {
            row += matrix->dark(x, y) ? '#' : '.';
        }
        check(row == kHello[static_cast<std::size_t>(y)], "reference row " + std::to_string(y));
    }
}

[[nodiscard]] bool finder(const ui::QrMatrix& m, int left, int top) {
    for (int y = 0; y < 7; ++y) {
        for (int x = 0; x < 7; ++x) {
            const bool ring = x == 0 || y == 0 || x == 6 || y == 6;
            const bool core = x >= 2 && x <= 4 && y >= 2 && y <= 4;
            if (m.dark(left + x, top + y) != (ring || core)) {
                return false;
            }
        }
    }
    return true;
}

void test_shapes_and_limits() {
    for (const ui::QrLevel level :
         {ui::QrLevel::Low, ui::QrLevel::Medium, ui::QrLevel::Quartile, ui::QrLevel::High}) {
        const auto m = ui::qr_encode("https://example.com/", level);
        check(m && (m->size - 21) % 4 == 0, "a URL encodes to a valid size");
        check(m && finder(*m, 0, 0) && finder(*m, m->size - 7, 0) && finder(*m, 0, m->size - 7),
              "three finder patterns");
    }
    // Version 40 capacities, byte, numeric and alphanumeric, and one past them.
    const auto largest = ui::qr_encode(std::string(2953, 'a'), ui::QrLevel::Low);
    check(largest && largest->size == 177, "2953 bytes fill version 40");
    check(!ui::qr_encode(std::string(2954, 'a'), ui::QrLevel::Low), "2954 bytes do not fit");
    check(ui::qr_encode(std::string(7089, '7'), ui::QrLevel::Low).has_value(), "7089 digits fit");
    check(!ui::qr_encode(std::string(7090, '7'), ui::QrLevel::Low), "7090 digits do not fit");
    check(ui::qr_encode(std::string(1852, 'A'), ui::QrLevel::High).has_value(), "alphanumeric H");
    check(!ui::qr_encode(std::string(1853, 'A'), ui::QrLevel::High), "one past alphanumeric H");
    check(!ui::qr_encode(std::string(1274, 'a'), ui::QrLevel::High), "one past byte H");
    check(!ui::qr_encode("", ui::QrLevel::Medium), "an empty value has no symbol");
    check(ui::qr_encode(std::string_view("a\0b", 3), ui::QrLevel::Medium).has_value(),
          "a value holding NUL is encoded as bytes");
}

// Fills the modules each "M x y H x2 V y2 H x Z" rectangle of the path covers.
void test_path() {
    const std::string path = ui::qr_path("HELLO WORLD", "M");
    const auto matrix = ui::qr_encode("HELLO WORLD", ui::QrLevel::Medium);
    check(!path.empty() && matrix.has_value(), "a path for a value that fits");
    if (!matrix) {
        return;
    }
    const int side = matrix->size + 2 * ui::kQrQuietZone;
    const double unit = static_cast<double>(ui::kQrViewBox) / side;
    std::vector<int> drawn(static_cast<std::size_t>(matrix->size * matrix->size), 0);
    const char* at = path.data();
    const char* const end = at + path.size();
    const auto number = [&at, end]() {
        double value = 0.0;
        while (at < end && (*at < '0' || *at > '9')) {
            ++at;
        }
        at = std::from_chars(at, end, value).ptr;
        return value;
    };
    const auto module = [unit](double v) {
        return static_cast<int>(std::lround(v / unit)) - ui::kQrQuietZone;
    };
    while (at < end) {
        const int x = module(number());
        const int y = module(number());
        const int x2 = module(number());
        const int y2 = module(number());
        (void)number();
        ++at; // Z
        check(y2 == y + 1, "a run is one module tall");
        for (int i = x; i < x2; ++i) {
            ++drawn[static_cast<std::size_t>(y * matrix->size + i)];
        }
    }
    bool same = true;
    for (int y = 0; y < matrix->size; ++y) {
        for (int x = 0; x < matrix->size; ++x) {
            same = same && drawn[static_cast<std::size_t>(y * matrix->size + x)] ==
                               (matrix->dark(x, y) ? 1 : 0);
        }
    }
    check(same, "the path covers the dark modules once and nothing else");
    check(ui::qr_path("", "M").empty(), "no path for an empty value");
    check(ui::qr_path("HELLO WORLD", "x") == path, "an unknown level reads as M");
    check(ui::qr_path("HELLO WORLD", "H") != path, "the level changes the symbol");
}

} // namespace

int main() {
    test_reference_matrix();
    test_shapes_and_limits();
    test_path();
    return failures == 0 ? 0 : 1;
}
