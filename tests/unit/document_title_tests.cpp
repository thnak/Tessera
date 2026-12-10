// SPDX-License-Identifier: MIT
//
// `document_title` (ADR-110, issue #1527): set the window title while mounted, restore at unmount.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/behavior/document_title.hpp"
#include "tessera/ui/behavior/window_title.hpp"

#include <array>
#include <string>

namespace {

using tessera::ui::behavior::ArgsView;
using tessera::ui::behavior::ArgValue;
using tessera::ui::behavior::DocumentTitle;
using tessera::ui::behavior::Services;
using tessera::ui::behavior::Targets;
using tessera::ui::behavior::WindowTitleSink;

int failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "document_title: " << message << "\n";
        ++failures;
    }
}

class FakeSink final : public WindowTitleSink {
public:
    std::string current = "Tessera";
    int writes = 0;

    [[nodiscard]] std::string title() const override {
        return current;
    }
    void set_title(std::string_view title) override {
        current.assign(title);
        ++writes;
    }
};

std::array<ArgValue, 1> title_arg(std::string_view text) {
    ArgValue arg;
    arg.kind = ArgValue::Kind::String;
    arg.text = text;
    return {arg};
}

void test_attach_sets_and_detach_restores() {
    FakeSink sink;
    DocumentTitle behavior;
    auto args = title_arg("Inbox");
    behavior.attach(Targets{}, Services{.window_title = &sink}, ArgsView{args});
    expect(sink.current == "Inbox", "attach sets the title");
    behavior.detach();
    expect(sink.current == "Tessera", "detach restores the previous title");
    behavior.detach();
    expect(sink.writes == 2, "detach is idempotent");
}

void test_update_writes_only_on_change() {
    FakeSink sink;
    DocumentTitle behavior;
    auto first = title_arg("A");
    behavior.attach(Targets{}, Services{.window_title = &sink}, ArgsView{first});
    behavior.update(ArgsView{first});
    expect(sink.writes == 1, "an unchanged title does not call the host");
    auto second = title_arg("B");
    behavior.update(ArgsView{second});
    expect(sink.current == "B" && sink.writes == 2, "a changed title is written");
    behavior.detach();
    expect(sink.current == "Tessera", "the original title, not the intermediate one, is restored");
}

void test_no_sink_is_a_no_op() {
    DocumentTitle behavior;
    auto args = title_arg("X");
    behavior.attach(Targets{}, Services{}, ArgsView{args});
    behavior.update(ArgsView{args});
    behavior.detach();
    expect(behavior.outputs().empty(), "no outputs");
}

void test_destructor_restores() {
    FakeSink sink;
    {
        DocumentTitle behavior;
        auto args = title_arg("Temp");
        behavior.attach(Targets{}, Services{.window_title = &sink}, ArgsView{args});
    }
    expect(sink.current == "Tessera", "unmount by destruction restores the title");
}

} // namespace

int main() {
    test_attach_sets_and_detach_restores();
    test_update_writes_only_on_change();
    test_no_sink_is_a_no_op();
    test_destructor_restores();
    if (failures != 0) {
        tessera::testing::err() << "document_title: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "document_title: ok\n";
    return 0;
}
