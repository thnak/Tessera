// SPDX-License-Identifier: MIT
//
// `useFileDialog` at the behavior level (behavior-hooks-v1.md section 12.1): the rising edge of
// `open`, the callbacks a closed dialog reports, and a dialog that outlives its behavior.

#include "tessera/testing/expect.hpp"
#include "tessera/testing/fake_file_dialogs.hpp"
#include "tessera/ui/behavior/file_dialog.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace {

using namespace tessera::ui::behavior;
using tessera::testing::expect;
using tessera::testing::FakeFileDialogs;

constexpr std::uint32_t kOnFile = 7;
constexpr std::uint32_t kOnClose = 8;

// One mounted behavior and what its component would see.
struct Fixture {
    FakeFileDialogs host;
    std::unique_ptr<Behavior> behavior = create_file_dialog();
    std::vector<std::string> calls;
    bool unmount_on_file = false;
    int refreshes = 0;

    static std::array<ArgValue, 8> args(bool open, const char* mode = "open") {
        return {
            make_arg(open), make_arg(mode), make_arg("Pick"),          make_arg("png,.jpg"),
            make_arg(true), make_arg(""),   make_handler_arg(kOnFile), make_handler_arg(kOnClose)};
    }

    static void run(void* user, std::span<const std::uint32_t> fired) {
        auto& self = *static_cast<Fixture*>(user);
        ++self.refreshes;
        for (const std::uint32_t id : fired) {
            if (self.behavior == nullptr) {
                return;
            }
            const std::uint32_t handler = self.behavior->handler_for_binding(id);
            const CallbackPayload payload = self.behavior->payload_for_binding(id);
            if (handler == kOnFile) {
                self.calls.push_back(std::string(payload.values[1].text) + " " +
                                     std::to_string(static_cast<int>(payload.values[2].number)) +
                                     "/" +
                                     std::to_string(static_cast<int>(payload.values[3].number)));
                if (self.unmount_on_file) {
                    self.behavior.reset();
                }
            } else if (handler == kOnClose) {
                self.calls.push_back("close " +
                                     std::to_string(static_cast<int>(payload.values[0].number)));
            }
        }
    }

    void mount(bool open, const char* mode = "open", bool with_host = true) {
        Services services;
        services.file_dialogs = with_host ? &host : nullptr;
        services.dispatch = {&Fixture::run, this};
        const auto values = args(open, mode);
        behavior->attach(Targets{}, services, ArgsView{values});
    }

    void set_open(bool open) {
        const auto values = args(open);
        behavior->update(ArgsView{values});
    }

    [[nodiscard]] bool pending() const {
        return behavior->outputs()[0].boolean;
    }
    [[nodiscard]] bool failed() const {
        return behavior->outputs()[1].boolean;
    }
};

bool test_open_and_answer() {
    Fixture fixture;
    fixture.mount(false);
    bool ok = expect(fixture.host.requests.empty(), "a closed hook shows nothing");
    fixture.set_open(true);
    fixture.set_open(true);
    ok = expect(fixture.host.requests.size() == 1, "one dialog per rising edge") && ok;
    ok = expect(fixture.pending() && !fixture.failed(), "the dialog is pending") && ok;
    const FileDialogRequest& request = fixture.host.requests.front();
    ok = expect(request.mode == FileDialogRequest::Mode::Open && request.title == "Pick" &&
                    request.accept == "png,.jpg" && request.multiple,
                "the options reach the host") &&
         ok;
    ok = expect(fixture.host.choose({"/a/one.png", "/b/two.jpg"}), "answer") && ok;
    ok = expect(fixture.calls == std::vector<std::string>{"one.png 0/2", "two.jpg 1/2", "close 2"},
                "one callback per file, then close") &&
         ok;
    ok = expect(!fixture.pending() && fixture.refreshes == 1, "one refresh, nothing pending") && ok;

    // Still `open`: the next dialog needs a new rising edge.
    fixture.set_open(true);
    ok = expect(fixture.host.requests.size() == 1, "no second dialog while open stays true") && ok;
    fixture.set_open(false);
    fixture.set_open(true);
    ok = expect(fixture.host.requests.size() == 2, "a new edge opens again") && ok;
    fixture.calls.clear();
    ok = expect(fixture.host.choose({}), "cancel") && ok;
    return expect(fixture.calls == std::vector<std::string>{"close 0"} && !fixture.failed(),
                  "a cancel only closes") &&
           ok;
}

bool test_failures() {
    Fixture none;
    none.mount(true, "open", false);
    bool ok = expect(none.failed() && !none.pending(), "no host: failed");

    Fixture busy;
    busy.host.available = false;
    busy.mount(true, "folder");
    ok = expect(busy.failed() && !busy.pending(), "a refused dialog: failed") && ok;

    Fixture broken;
    broken.mount(true, "save");
    ok = expect(broken.host.requests.front().mode == FileDialogRequest::Mode::Save, "save mode") &&
         ok;
    ok = expect(broken.host.choose({}, true), "answer") && ok;
    return expect(broken.failed() && broken.calls == std::vector<std::string>{"close 0"},
                  "a dialog that could not report: failed and closed") &&
           ok;
}

bool test_lifetime() {
    Fixture detached;
    detached.mount(true);
    detached.behavior->detach();
    bool ok = expect(detached.host.choose({"/a/one.png"}), "answer after detach");
    ok =
        expect(detached.calls.empty() && detached.refreshes == 0, "a late answer is dropped") && ok;

    Fixture destroyed;
    destroyed.mount(true);
    destroyed.behavior.reset();
    ok = expect(destroyed.host.choose({"/a/one.png"}) && destroyed.calls.empty(),
                "an answer for a destroyed behavior is dropped") &&
         ok;

    Fixture unmounting;
    unmounting.unmount_on_file = true;
    unmounting.mount(true);
    ok = expect(unmounting.host.choose({"/a/one.png", "/a/two.png"}), "answer") && ok;
    return expect(unmounting.calls == std::vector<std::string>{"one.png 0/2"},
                  "a callback may destroy the behavior") &&
           ok;
}

} // namespace

int main() {
    bool ok = test_open_and_answer();
    ok = test_failures() && ok;
    ok = test_lifetime() && ok;
    return ok ? 0 : 1;
}
