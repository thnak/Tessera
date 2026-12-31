// SPDX-License-Identifier: MIT

#include "atspi_app.hpp"

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <array>
#include <csignal>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <system_error>
#include <unistd.h>

extern char** environ;

namespace atspi_test {
namespace {

using Clock = std::chrono::steady_clock;

int remaining_ms(Clock::time_point deadline) {
    const auto left =
        std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now());
    return left.count() > 0 ? static_cast<int>(left.count()) : 0;
}

bool titled(Display* display, Window window, const std::string& title) {
    char* name = nullptr;
    const bool found = XFetchName(display, window, &name) != 0 && name != nullptr && title == name;
    if (name != nullptr) {
        XFree(name);
    }
    return found;
}

} // namespace

App::~App() {
    if (pid_ > 0) {
        (void)kill(pid_, SIGKILL);
        (void)waitpid(pid_, nullptr, 0);
    }
    if (pipe_ >= 0) {
        (void)close(pipe_);
    }
    if (display_ != nullptr) {
        XCloseDisplay(display_);
    }
}

bool App::start(const std::vector<std::string>& argv, const std::string& title) {
    display_ = XOpenDisplay(nullptr);
    if (display_ == nullptr) {
        return false;
    }
    // Selected before the child exists, so its MapNotify cannot be missed.
    XSelectInput(display_, DefaultRootWindow(display_), SubstructureNotifyMask);
    XSync(display_, False);

    std::array<int, 2> ends{};
    if (pipe(ends.data()) != 0) {
        return false;
    }
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, ends[1], STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&actions, ends[1], STDERR_FILENO);
    posix_spawn_file_actions_addclose(&actions, ends[0]);
    posix_spawn_file_actions_addclose(&actions, ends[1]);
    std::vector<char*> arguments;
    for (const std::string& argument : argv) {
        arguments.push_back(const_cast<char*>(argument.c_str()));
    }
    arguments.push_back(nullptr);
    const int status =
        posix_spawn(&pid_, arguments[0], &actions, nullptr, arguments.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    (void)close(ends[1]);
    pipe_ = ends[0];
    if (status != 0) {
        pid_ = -1;
        return false;
    }
    return wait_window(title);
}

bool App::wait_window(const std::string& title) {
    const Clock::time_point deadline = Clock::now() + kProcessTimeout;
    for (;;) {
        while (XPending(display_) > 0) {
            XEvent event{};
            XNextEvent(display_, &event);
            if (event.type == MapNotify && titled(display_, event.xmap.window, title)) {
                window_ = event.xmap.window;
                return true;
            }
        }
        std::array<pollfd, 2> waits{{{ConnectionNumber(display_), POLLIN, 0}, {pipe_, POLLIN, 0}}};
        if (poll(waits.data(), waits.size(), remaining_ms(deadline)) <= 0) {
            return false;
        }
        if (waits[1].revents != 0 && !read_output(0)) {
            return false; // the child ended without a window
        }
    }
}

bool App::read_output(int wait_ms) {
    pollfd wait{pipe_, POLLIN, 0};
    if (poll(&wait, 1, wait_ms) <= 0) {
        return false;
    }
    std::array<char, 1024> buffer{};
    const ssize_t got = read(pipe_, buffer.data(), buffer.size());
    if (got <= 0) {
        return false;
    }
    output_.append(buffer.data(), static_cast<std::size_t>(got));
    return true;
}

bool App::wait_output(std::string_view text) {
    const Clock::time_point deadline = Clock::now() + kProcessTimeout;
    while (output_.find(text) == std::string::npos) {
        if (!read_output(remaining_ms(deadline))) {
            return false;
        }
    }
    return true;
}

std::optional<int> App::wait_exit() {
    const Clock::time_point deadline = Clock::now() + kProcessTimeout;
    // End of stream is the exit: the pipe closes when the process (and its threads) are gone.
    while (read_output(remaining_ms(deadline))) {
    }
    if (remaining_ms(deadline) == 0) {
        return std::nullopt;
    }
    int status = 0;
    if (pid_ <= 0 || waitpid(pid_, &status, 0) != pid_) {
        return std::nullopt;
    }
    pid_ = -1;
    if (!WIFEXITED(status)) {
        return std::nullopt;
    }
    return WEXITSTATUS(status);
}

std::vector<std::string> App::thread_names() const {
    std::vector<std::string> names;
    std::error_code error;
    const std::filesystem::path tasks = "/proc/" + std::to_string(pid_) + "/task";
    for (const auto& task : std::filesystem::directory_iterator(tasks, error)) {
        std::ifstream comm(task.path() / "comm");
        std::string name;
        std::getline(comm, name);
        names.push_back(std::move(name));
    }
    return names;
}

void App::press_tab() {
    XEvent event{};
    event.xkey.type = KeyPress;
    event.xkey.display = display_;
    event.xkey.window = window_;
    event.xkey.root = DefaultRootWindow(display_);
    event.xkey.same_screen = True;
    event.xkey.time = CurrentTime;
    event.xkey.keycode = XKeysymToKeycode(display_, XK_Tab);
    XSendEvent(display_, window_, False, KeyPressMask, &event);
    event.xkey.type = KeyRelease;
    XSendEvent(display_, window_, False, KeyReleaseMask, &event);
    XFlush(display_);
}

void App::resize(unsigned width, unsigned height) {
    XResizeWindow(display_, window_, width, height);
    XFlush(display_);
}

void App::close_window() {
    // The message a window manager sends for its close button.
    XEvent event{};
    event.xclient.type = ClientMessage;
    event.xclient.display = display_;
    event.xclient.window = window_;
    event.xclient.message_type = XInternAtom(display_, "WM_PROTOCOLS", False);
    event.xclient.format = 32;
    event.xclient.data.l[0] = static_cast<long>(XInternAtom(display_, "WM_DELETE_WINDOW", False));
    event.xclient.data.l[1] = CurrentTime;
    XSendEvent(display_, window_, False, NoEventMask, &event);
    XFlush(display_);
}

} // namespace atspi_test
