// SPDX-License-Identifier: MIT
//
// The Windows balloon back end with a recording shell (issue #1036): no icon is added to the real
// notification area and no balloon is shown.

#include "tessera/appfw/notification_win32.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string>
#include <utility>
#include <vector>

int main() {
    using namespace tessera::appfw;
    int failures = 0;
    auto check = [&](bool ok, const char* what) {
        if (!ok) {
            tessera::testing::err() << "appfw_notification_win32: " << what << "\n";
            ++failures;
        }
    };

    std::vector<TrayCommand> sent;
    int refuse_shows = 0;
    int wakes = 0;
    {
        Win32NotificationConfig config;
        config.app_name = "Demo";
        config.channels = {{"quiet", "Quiet", true}};
        config.wake = [&] { ++wakes; };
        config.shell = [&](const TrayCommand& command) {
            if (command.operation == TrayOperation::Show && refuse_shows > 0) {
                --refuse_shows;
                return false;
            }
            sent.push_back(command);
            return true;
        };
        Win32NotificationBackend backend(std::move(config));

        NotificationRequest request;
        request.id = "a";
        request.channel = "quiet";
        request.title = "Only a title";
        request.link = "app://a";
        check(backend.post(request), "post");
        check(sent.size() == 2 && sent[0].operation == TrayOperation::Add &&
                  sent[1].title == "Demo" && sent[1].body == "Only a title" && sent[1].silent,
              "icon then balloon");

        backend.on_tray_event(TrayEvent::TimedOut);
        backend.on_tray_event(TrayEvent::Clicked);
        backend.on_tray_event(TrayEvent::Clicked);
        std::vector<NotificationActivation> taps;
        (void)backend.drain([&](NotificationActivation a) { taps.push_back(std::move(a)); });
        check(wakes == 1 && taps.size() == 1 && taps[0].notification_id == "a" &&
                  taps[0].link == "app://a" && taps[0].action_id.empty(),
              "one tap per balloon");

        request.title = "T";
        request.body.assign(400, 'b');
        check(backend.post(request), "long body");
        check(sent.back().title == "T" && sent.back().body.size() == 255, "cut to the field");
        check(!backend.cancel("other"), "cancel an unknown id");
        check(backend.cancel("a") && sent.back().operation == TrayOperation::Hide, "cancel");

        refuse_shows = 1;
        const std::size_t before = sent.size();
        check(backend.post(request) && sent.size() == before + 2, "re-adds a lost icon");

        request.actions = {{"x", "X"}};
        check(!backend.post(request), "no actions");
        request.actions.clear();
        request.deliver_at_ms = 1;
        check(!backend.post(request), "no scheduling");
        check(!backend.set_badge(1), "no badge");
    }
    check(!sent.empty() && sent.back().operation == TrayOperation::Remove, "icon removed");
    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "appfw_notification_win32: ok\n";
    return 0;
}
