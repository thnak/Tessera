// SPDX-License-Identifier: MIT
//
// The application under test as a child process, and the X11 input a user would give its window:
// keys, a resize and the close button. Plain Xlib requests (no window manager, no XTEST), so it
// runs on a bare Xvfb. Every wait is event-driven and bounded (ADR-127).

#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <string_view>
#include <sys/types.h>
#include <vector>

struct _XDisplay;

namespace atspi_test {

inline constexpr std::chrono::seconds kProcessTimeout{30};

class App {
public:
    App() = default;
    App(const App&) = delete;
    App& operator=(const App&) = delete;
    ~App(); // kills a child that is still running

    // Starts `argv` with stdout and stderr captured, and waits until a window titled `title` is
    // mapped.
    [[nodiscard]] bool start(const std::vector<std::string>& argv, const std::string& title);

    // Waits until the captured output contains `text`.
    [[nodiscard]] bool wait_output(std::string_view text);
    // Waits for the exit and returns its status; std::nullopt on a timeout or a signal.
    [[nodiscard]] std::optional<int> wait_exit();
    [[nodiscard]] const std::string& output() const {
        return output_;
    }
    // The names of the child's threads (`/proc/<pid>/task/*/comm`).
    [[nodiscard]] std::vector<std::string> thread_names() const;

    void press_tab();
    void resize(unsigned width, unsigned height);
    void close_window();

private:
    [[nodiscard]] bool wait_window(const std::string& title);
    // Appends what the child wrote; false at end of stream or when nothing came in `wait_ms`.
    [[nodiscard]] bool read_output(int wait_ms);

    _XDisplay* display_ = nullptr;
    unsigned long window_ = 0;
    pid_t pid_ = -1;
    int pipe_ = -1;
    std::string output_;
};

} // namespace atspi_test
