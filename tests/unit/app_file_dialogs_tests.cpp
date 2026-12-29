// SPDX-License-Identifier: MIT
//
// The window driver's file dialogs over the shell module, with `FakeShell` as the platform: what
// reaches the back end, and what comes back for a choice, a cancel and a refused path.

#include "shell_file_dialogs.hpp"
#include "tessera/appfw/shell_fake.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/expect.hpp"

#include <string>
#include <utility>
#include <vector>

namespace {

using tessera::app::detail::ShellFileDialogs;
using tessera::testing::expect;
using tessera::ui::behavior::FileDialogRequest;

struct Fixture {
    tessera::runtime::CompletionQueue completions;
    tessera::runtime::ManualClock clock;
    tessera::appfw::FakeShell shell{completions, clock};
    int wakes = 0;
    ShellFileDialogs dialogs{shell, completions, [](void* user) { ++*static_cast<int*>(user); },
                             &wakes};
    std::vector<std::string> paths;
    int answers = 0;
    bool failed = false;

    bool open(FileDialogRequest::Mode mode) {
        FileDialogRequest request;
        request.mode = mode;
        request.title = "Pick";
        request.accept = " png, .jpg,image/*";
        request.multiple = true;
        return dialogs.open(std::move(request), [this](tessera::ui::FileList files, bool error) {
            ++answers;
            paths = std::move(files.paths);
            failed = error;
        });
    }

    void deliver() {
        (void)shell.deliver_due();
        (void)completions.run(8);
    }
};

bool test_answers() {
    Fixture fixture;
    fixture.shell.push_dialog_paths({"/home/a/one.png", "/home/a/two.jpg"});
    bool ok = expect(fixture.open(FileDialogRequest::Mode::Open), "the dialog starts");
    ok = expect(!fixture.open(FileDialogRequest::Mode::Open), "one dialog at a time") && ok;
    fixture.deliver();
    ok = expect(fixture.answers == 1 && fixture.paths.size() == 2 && !fixture.failed &&
                    fixture.wakes == 1,
                "the chosen paths come back and the window wakes") &&
         ok;

    fixture.shell.push_dialog_cancel();
    ok = expect(fixture.open(FileDialogRequest::Mode::Folder), "a folder dialog") && ok;
    fixture.deliver();
    ok = expect(fixture.answers == 2 && fixture.paths.empty() && !fixture.failed,
                "a cancel is not a failure") &&
         ok;

    fixture.shell.push_dialog_paths({"/home/a/../secret"});
    ok = expect(fixture.open(FileDialogRequest::Mode::Save), "a save dialog") && ok;
    fixture.deliver();
    return expect(fixture.answers == 3 && fixture.paths.empty() && fixture.failed,
                  "a refused path is a failure") &&
           ok;
}

} // namespace

int main() {
    return test_answers() ? 0 : 1;
}
