// SPDX-License-Identifier: MIT

// The live window of a dev session. The app window host owns the window, swapchain and frame loop;
// the running tree is painted by its overlay hook over an empty root, and the root's input events
// are handed to the session. Nothing here waits for the GPU while the window is up, and a reload
// compiles on a worker (dev_reloader.hpp): the old tree stays live until the new one is ready.

#include "dev_commands.hpp"
#include "dev_reloader.hpp"
#include "dev_window.hpp"
#include "scene_frame_painter.hpp"
#include "scene_session.hpp"
#include "tessera/app/frame_layer_hook.hpp"
#include "tessera/app/lifecycle_sink.hpp"
#include "tessera/app/window.hpp"
#include "tessera/app/window_device.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/focus.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"
#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"

#include <algorithm>
#include <chrono>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace tessera::dev {
namespace {

namespace app = tessera::app;
namespace harness = tessera::harness;
namespace ui = tessera::ui;
using Kind = cli::PreviewInput::Kind;
using Clock = std::chrono::steady_clock;

constexpr std::chrono::milliseconds kFileCheck{250};
constexpr double kBusyWait = 0.008; // a transition or a timer is running
constexpr double kIdleWait = 0.05;  // how late a protocol line may be read

std::string utf8(std::uint32_t code) {
    std::string out;
    if (code < 0x80U) {
        out += static_cast<char>(code);
    } else if (code < 0x800U) {
        out += static_cast<char>(0xC0U | (code >> 6U));
        out += static_cast<char>(0x80U | (code & 0x3FU));
    } else if (code < 0x10000U) {
        out += static_cast<char>(0xE0U | (code >> 12U));
        out += static_cast<char>(0x80U | ((code >> 6U) & 0x3FU));
        out += static_cast<char>(0x80U | (code & 0x3FU));
    } else {
        out += static_cast<char>(0xF0U | (code >> 18U));
        out += static_cast<char>(0x80U | ((code >> 12U) & 0x3FU));
        out += static_cast<char>(0x80U | ((code >> 6U) & 0x3FU));
        out += static_cast<char>(0x80U | (code & 0x3FU));
    }
    return out;
}

struct Shell final : app::LifecycleSink {
    DevSession* session = nullptr;
    cli::SceneFramePainter* painter = nullptr;
    std::string paint_error;
    bool stale = true; // a frame is owed for a reason the tree's dirty bits do not carry
    bool closed = false;

    void on_window_lifecycle(const hal::WindowEvent& event) override {
        closed = closed || event.type == hal::WindowEventType::Close;
    }

    static bool wants_frame(void* user) {
        const Shell& shell = *static_cast<Shell*>(user);
        return shell.stale || shell.session->needs_frame();
    }

    static void record(void* user, const app::FrameLayerContext& frame) {
        Shell& shell = *static_cast<Shell*>(user);
        // A recovered device is a new object; the session's resources belong to the old one.
        if (&frame.device != &shell.session->device()) {
            shell.paint_error = "the GPU device was lost";
            shell.closed = true;
            return;
        }
        // Under load the host's adaptive quality hands the hook a smaller target and resamples it
        // up to the window, so the tree is painted at that ratio. A larger target (an oversized
        // swapchain) is shown 1:1 from its corner and keeps 1.
        const float shrink = frame.presented.width > 0
                                 ? std::min(1.0F, static_cast<float>(frame.target.extent().width) /
                                                      static_cast<float>(frame.presented.width))
                                 : 1.0F;
        const std::string failure =
            shell.session->record(*shell.painter, frame.commands, frame.target, shrink);
        if (!failure.empty() && failure != shell.paint_error && shell.session->running()) {
            std::cerr << "tessera_dev: " << failure << "\n";
        }
        shell.paint_error = failure;
        shell.stale = false;
    }

    static void on_pointer(void* user, const ui::Event& event) {
        DevSession& session = *static_cast<Shell*>(user)->session;
        const Kind kind = event.type == ui::EventType::PointerDown ? Kind::PointerDown
                          : event.type == ui::EventType::PointerUp ? Kind::PointerUp
                                                                   : Kind::PointerMove;
        // The session wires the primary button only.
        const bool primary = kind == Kind::PointerMove || event.button == ui::PointerButton::Left;
        session.pointer_input(kind, event.x, event.y, primary ? 0U : 1U,
                              (static_cast<std::uint32_t>(event.modifiers) &
                               static_cast<std::uint32_t>(ui::Modifier::Shift)) != 0U);
    }

    static void on_wheel(void* user, const ui::Event& event) {
        static_cast<Shell*>(user)->session->wheel_input(event.x, event.y, event.scroll_x,
                                                        event.scroll_y);
        static_cast<Shell*>(user)->stale = true;
    }

    static void on_key(void* user, const ui::Event& event) {
        // Tab moves the focus of the running tree, not of this window. Other keys are left alone:
        // a prevented key down would also drop the text it types.
        if (event.key == ui::key::kTab) {
            event.prevent_default = true;
        }
        static_cast<Shell*>(user)->session->key_input(
            event.type == ui::EventType::KeyDown ? Kind::KeyDown : Kind::KeyUp, event.key,
            static_cast<std::uint32_t>(event.modifiers), event.repeat);
    }

    static void on_text(void* user, const ui::Event& event) {
        DevSession& session = *static_cast<Shell*>(user)->session;
        const std::string_view text(event.text != nullptr ? event.text : "",
                                    event.text != nullptr ? event.text_size : 0U);
        switch (event.type) {
        case ui::EventType::Text:
            if (event.text_codepoint >= 0x20U) {
                session.text_input(Kind::Text, utf8(event.text_codepoint));
            }
            break;
        case ui::EventType::CompositionStart:
            session.text_input(Kind::CompositionStart, text);
            break;
        case ui::EventType::CompositionUpdate:
            session.text_input(Kind::CompositionUpdate, text);
            break;
        case ui::EventType::CompositionEnd:
            session.text_input(Kind::CompositionEnd, text);
            break;
        default:
            session.text_input(Kind::Text, text);
            break;
        }
    }

    void bind(ui::Node& root) {
        root.set_focusable(true);
        for (const ui::EventType type :
             {ui::EventType::PointerDown, ui::EventType::PointerUp, ui::EventType::PointerMove}) {
            (void)root.bind_event(type, &Shell::on_pointer, this);
        }
        (void)root.bind_event(ui::EventType::Wheel, &Shell::on_wheel, this);
        (void)root.bind_event(ui::EventType::KeyDown, &Shell::on_key, this);
        (void)root.bind_event(ui::EventType::KeyUp, &Shell::on_key, this);
        for (const ui::EventType type :
             {ui::EventType::Text, ui::EventType::EditText, ui::EventType::CompositionStart,
              ui::EventType::CompositionUpdate, ui::EventType::CompositionEnd}) {
            (void)root.bind_event(type, &Shell::on_text, this);
        }
    }
};

// The protocol over stdin and stdout without ever waiting on either.
class Protocol {
public:
    Protocol()
        : transport_(harness::make_process_stdio_stream()) {}

    void send(std::string_view line) {
        broken_ = broken_ || !transport_.write_line(line);
    }

    // Handles at most one request. False when the session should end.
    bool step(DevSession& session, DevReloader& reloader, bool& changed) {
        if (transport_.pending_write_bytes() > 0) {
            (void)transport_.flush_pending();
        }
        if (broken_) {
            return false;
        }
        if (!held_.empty()) { // a screenshot's reply waits for its pixels
            const auto outcome = session.poll_screenshot();
            if (!outcome) {
                return true;
            }
            send(outcome->empty() ? held_ : failed_reply(held_request_, *outcome));
            held_.clear();
        }
        if (reloader.holding()) { // a reload's reply waits for its build
            const auto reply = reloader.finish();
            if (!reply) {
                return true;
            }
            changed = true;
            send(reply->line);
            return true;
        }
        if (closed_) {
            return true;
        }
        const auto line = transport_.read_line();
        if (!line) {
            const harness::TransportErrorCode code = line.error().code;
            // End of input leaves the window up: a developer may have no protocol client.
            closed_ = code == harness::TransportErrorCode::Closed ||
                      code == harness::TransportErrorCode::IoError;
            if (!closed_ && code != harness::TransportErrorCode::WouldBlock) {
                send(R"({"event":"error","message":"unreadable request line"})");
            }
            return true;
        }
        auto reply = reloader.submit(*line);
        if (!reply) {
            return true;
        }
        changed = true;
        if (session.screenshot_pending()) {
            held_ = std::move(reply->line);
            held_request_ = *line;
            return true;
        }
        send(reply->line);
        return !reply->close;
    }

private:
    harness::StdioTransport transport_;
    std::string held_;
    std::string held_request_;
    bool closed_ = false;
    bool broken_ = false;
};

} // namespace

int serve_window(DevOptions options, bool watch, const std::string& state_name) {
    if (options.backend != "vulkan") {
        std::cerr << "tessera_dev: --window needs the vulkan backend\n";
        return 2;
    }
    const std::string font =
        (options.fonts.empty() ? options.default_font : options.fonts.front()).string();
    const auto [manifest_width, manifest_height] = window_size(options.project);
    app::WindowOptions window;
    window.title = "tessera dev: " + options.project.filename().string();
    window.width = static_cast<std::uint32_t>(
        options.width > 0.0F ? options.width : (manifest_width > 0.0F ? manifest_width : 800.0F));
    window.height = static_cast<std::uint32_t>(
        options.height > 0.0F ? options.height
                              : (manifest_height > 0.0F ? manifest_height : 600.0F));
    window.font_path = font;

    // Destroyed last: the session and the painter hold resources of this device.
    app::WindowDeviceOptions device_options;
    device_options.font_path = font;
    app::WindowDevice device(device_options);
    if (!device.available()) {
        std::cerr << "tessera_dev: no Vulkan device for a window\n";
        return 2;
    }
    Shell shell;
    std::unique_ptr<DevSession> session;
    std::unique_ptr<cli::SceneFramePainter> painter;
    ui::Node root{1};
    ui::UpdateScheduler scheduler;
    auto host = std::make_unique<app::WindowHost>(root, ui::style::prepare_stylesheet(""), window,
                                                  device, &scheduler);
    if (!host->available()) {
        std::cerr << "tessera_dev: cannot open a window (is there a display?)\n";
        return 2;
    }

    options.device = &device.device();
    options.live = true;
    const hal::WindowMetrics first = host->window()->metrics();
    options.width = static_cast<float>(first.logical_width);
    options.height = static_cast<float>(first.logical_height);
    options.scale = first.dpi_scale;
    auto opened = DevSession::open(std::move(options));
    if (!opened) {
        std::cerr << "tessera_dev: " << opened.error() << "\n";
        return 2;
    }
    session = std::move(*opened);
    if (!state_name.empty() && !load_start_state(*session, state_name)) {
        return 2;
    }
    std::optional<DevReloader> reloader(std::in_place, *session);
    painter = std::make_unique<cli::SceneFramePainter>(device.device(),
                                                       device.renderer_frames_in_flight());
    shell.session = session.get();
    shell.painter = painter.get();
    shell.bind(root);
    host->set_lifecycle_sink(&shell);
    host->set_overlay_hook(
        {app::FrameLayerUsage::ColorAttachment, &Shell::record, &Shell::wants_frame, &shell});

    Protocol protocol;
    protocol.send(reload_event(*session, "ready", session->running()));
    auto last = Clock::now();
    auto next_check = last + kFileCheck;
    bool focused = false;
    hal::WindowMetrics sized = first;
    bool secret_focused = false;
    while (!shell.closed) {
        const bool active = session->busy() || session->needs_frame() ||
                            session->screenshot_pending() || reloader->holding() || shell.stale;
        (void)host->run_once(active ? kBusyWait : kIdleWait);
        if (!focused) { // after the first layout, so the keys have a target
            focused = host->focus_manager().request_focus(&root);
        }
        const hal::WindowMetrics metrics = host->window()->metrics();
        if (metrics.logical_width > 0 && metrics.logical_height > 0 &&
            (metrics.logical_width != sized.logical_width ||
             metrics.logical_height != sized.logical_height ||
             metrics.dpi_scale != sized.dpi_scale)) {
            sized = metrics;
            (void)session->resize(static_cast<float>(metrics.logical_width),
                                  static_cast<float>(metrics.logical_height), metrics.dpi_scale);
        }
        const auto now = Clock::now();
        // A stall (a debugger, a suspended laptop) is not replayed into the timers.
        session->tick(std::min(std::chrono::duration<double>(now - last).count(), 1.0));
        last = now;
        // The host publishes the purpose of its own focused field, and this window has none: the
        // field is inside the previewed tree. A password there must still reach the input method.
        const auto* preview = session->canvas().preview();
        const bool secret = preview != nullptr && preview->focused_text_field().secure;
        if (secret != secret_focused) {
            secret_focused = secret;
            host->window()->set_text_input_purpose(secret ? hal::TextInputPurpose::Password
                                                          : hal::TextInputPurpose::Normal);
        }
        if (watch && now >= next_check) {
            next_check = now + kFileCheck;
            reloader->check_files();
        }
        if (const auto ok = reloader->poll()) {
            protocol.send(reload_event(*session, "reload", *ok));
            shell.stale = true;
        }
        if (!protocol.step(*session, *reloader, shell.stale)) {
            break;
        }
    }
    // Teardown only: nothing is on screen to keep answering.
    host->set_overlay_hook({});
    device.device().wait_idle();
    host->set_lifecycle_sink(nullptr);
    painter.reset();
    reloader.reset(); // cancels a build that is out and joins its thread
    session.reset();
    host.reset();
    return 0;
}

} // namespace tessera::dev
