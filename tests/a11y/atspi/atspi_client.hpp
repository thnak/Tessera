// SPDX-License-Identifier: MIT
//
// The test's assistive-technology client: a small AT-SPI2 client over the in-tree D-Bus primitives
// (no libatspi/glib, ADR-012). It decodes what a real client decodes (role and state numbers from
// at-spi2-core), so it deliberately shares nothing with the provider's mapping headers. Every wait
// is bounded by a named timeout (ADR-127) and returns on the event it waits for; nothing sleeps.

#pragma once

#include "tessera/dbus/transport.hpp"
#include "tessera/dbus/wire.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace atspi_test {

inline constexpr std::chrono::seconds kCallTimeout{20};
inline constexpr std::chrono::seconds kEventTimeout{30};

struct Ref {
    std::string bus;
    std::string path;

    [[nodiscard]] bool operator==(const Ref&) const = default;
};

struct Rect {
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t width = 0;
    std::int32_t height = 0;
};

// One `org.a11y.atspi.Event.Object` signal.
struct Event {
    Ref source;
    std::string member;
    std::string detail;
    std::int32_t detail1 = 0;
    std::string text; // the `any_data` string, when it is one
    Ref object;       // the `any_data` reference, when it is one
};

struct Message {
    std::vector<std::uint8_t> bytes;
    tessera::dbus::ParsedMessage parsed; // views into `bytes`
};

using Body = std::function<void(tessera::dbus::MessageWriter&)>;

class Client {
public:
    // Connects to the session bus of the environment, asks it for the accessibility bus, connects
    // there and subscribes to the object events. The reason is in `error()` on failure.
    [[nodiscard]] bool connect();
    [[nodiscard]] const std::string& error() const {
        return error_;
    }

    // The next queued or incoming object event that `match` accepts; earlier ones are dropped.
    [[nodiscard]] std::optional<Event> wait_event(const std::function<bool(const Event&)>& match,
                                                  std::string_view what);

    // A method call to completion; std::nullopt (with `error()`) on an error reply or timeout.
    [[nodiscard]] std::optional<Message> call(const Ref& target, std::string_view interface,
                                              std::string_view member,
                                              std::string_view signature = {},
                                              const Body& body = {});

    [[nodiscard]] std::optional<std::string>
    string_property(const Ref& target, std::string_view interface, std::string_view name);
    [[nodiscard]] std::optional<std::int32_t>
    int_property(const Ref& target, std::string_view interface, std::string_view name);
    [[nodiscard]] std::optional<Ref> parent(const Ref& target);
    [[nodiscard]] std::optional<std::uint32_t> role(const Ref& target);
    [[nodiscard]] std::optional<std::uint64_t> states(const Ref& target);
    [[nodiscard]] std::optional<std::vector<Ref>> children(const Ref& target);
    [[nodiscard]] std::optional<std::vector<std::string>> interfaces(const Ref& target);
    [[nodiscard]] std::optional<std::vector<std::string>> action_names(const Ref& target);
    [[nodiscard]] std::optional<bool> do_action(const Ref& target, std::int32_t index);
    // Window coordinates (`ATSPI_COORD_TYPE_WINDOW`).
    [[nodiscard]] std::optional<Rect> extents(const Ref& target);

private:
    using Deadline = std::chrono::steady_clock::time_point;

    [[nodiscard]] bool open(const std::string& address);
    [[nodiscard]] bool read_more(Deadline deadline);
    [[nodiscard]] bool authenticate(Deadline deadline);
    [[nodiscard]] std::optional<Message> next_message(Deadline deadline);
    [[nodiscard]] bool fail(std::string_view what);
    void queue_signal(const Message& message);

    std::unique_ptr<tessera::dbus::Transport> transport_;
    std::vector<std::uint8_t> input_;
    std::deque<Event> events_;
    std::uint32_t serial_ = 0;
    std::string error_;
};

} // namespace atspi_test
