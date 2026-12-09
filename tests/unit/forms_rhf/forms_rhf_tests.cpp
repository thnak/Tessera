// SPDX-License-Identifier: MIT
//
// A real react-hook-form + zod project, compiled and run (ADR-107 follow-up, forms spec section
// 10.4). `samples/forms-rhf/ui/SignupPage.tsx` is the unmodified source of a form written with
// `useForm`, `register`, `handleSubmit`, `formState`, `reset` and a zod schema; the build runs it
// through the real front end and `tessera_codegen_cli`, and this test drives the generated C++ with
// `tessera_testing`'s TestApp: typing goes through the focus and IME path, a tap through the
// pointer path, and nothing here reaches into the controller. An edit is the `TextChange` event a
// field widget raises (the form binding owns the widget's value, so it has no text runtime of its
// own under TestApp, whose EditText path serves controlled inputs). The schema's rules are the ones
// the forms library evaluates; a case per rule family proves the zod subset survived the lowering.

#include "SignupPage.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/expect.hpp"
#include "tessera/testing/test_app.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace {

namespace testing = tessera::testing;

constexpr std::uint64_t kName = 2001;
constexpr std::uint64_t kEmail = 2002;
constexpr std::uint64_t kAge = 2003;
constexpr std::uint64_t kRole = 2004;
constexpr std::uint64_t kPassword = 2005;
constexpr std::uint64_t kConfirm = 2006;
constexpr std::uint64_t kSave = 2010;
constexpr std::uint64_t kReset = 2011;
constexpr std::uint64_t kSaved = 2020;
constexpr std::uint64_t kTotal = 2021;
constexpr std::uint64_t kDirty = 2022;
constexpr std::uint64_t kSubmitted = 2023;
constexpr std::uint64_t kCount = 2024;

class SignupApp final : public testing::TestApp {
public:
    void build_scene() override {
        mount(page_);
    }

private:
    formsrhf::SignupPage page_;
};

// One edit of a field: the `TextChange` event with the whole new value, then a settled frame.
bool edit(SignupApp& app, std::uint64_t id, const std::string& value) {
    tessera::ui::Node* node = app.find(id);
    if (node == nullptr) {
        return false;
    }
    tessera::ui::Event event;
    event.type = tessera::ui::EventType::TextChange;
    event.text_view = value.data();
    event.text_view_size = static_cast<std::uint32_t>(value.size());
    const bool dispatched = tessera::ui::dispatch_event_to(*node, event);
    (void)app.settle();
    return dispatched;
}

// Types a valid value into every field but `skip` (0: none), so a case can put its own bad value
// there instead of appending to a good one.
void type_valid(SignupApp& app, std::uint64_t skip = 0) {
    const struct {
        std::uint64_t id;
        const char* text;
    } values[] = {{kName, "Ada"},   {kEmail, "ada@analytical.engine"}, {kAge, "21"},
                  {kRole, "admin"}, {kPassword, "correct horse"},      {kConfirm, "correct horse"}};
    for (const auto& value : values) {
        if (value.id != skip) {
            testing::expect(edit(app, value.id, value.text), "typed a valid value");
        }
    }
}

void test_the_form_starts_pristine() {
    testing::note_case("the_form_starts_pristine");
    SignupApp app;
    app.build();
    app.expect_text(kSaved, "", "nothing is saved yet");
    app.expect_text(kDirty, "clean", "formState.isDirty starts false");
    app.expect_text(kSubmitted, "pristine", "formState.isSubmitted starts false");
    app.expect_text(kCount, "0", "formState.submitCount starts at zero");
}

void test_typing_marks_the_form_dirty() {
    testing::note_case("typing_marks_the_form_dirty");
    SignupApp app;
    app.build();
    testing::expect(edit(app, kName, "A"), "typed into the name");
    app.expect_text(kDirty, "dirty", "an edit flips formState.isDirty");
}

void test_an_empty_submit_is_refused_and_counted() {
    testing::note_case("an_empty_submit_is_refused_and_counted");
    SignupApp app;
    app.build();
    testing::expect(app.tap(kSave), "tapped Save");
    app.expect_text(kSaved, "",
                    "handleSubmit never ran the handler: the schema rejected the values");
    app.expect_text(kSubmitted, "submitted", "the attempt still counts as submitted");
    app.expect_text(kCount, "1", "submitCount counted the attempt");
}

void test_a_valid_submit_runs_the_handler_with_typed_data() {
    testing::note_case("a_valid_submit_runs_the_handler_with_typed_data");
    SignupApp app;
    app.build();
    type_valid(app);
    testing::expect(app.tap(kSave), "tapped Save");
    app.expect_text(kSaved, "Ada", "data.name reached the handler");
    app.expect_text(kTotal, "21", "data.age reached the handler as a number");
    // The handler called reset(): the form is pristine again, the count restarts.
    app.expect_text(kDirty, "clean", "reset() cleared isDirty");
    app.expect_text(kSubmitted, "pristine", "reset() cleared isSubmitted");
    app.expect_text(kCount, "0", "reset() cleared submitCount");
}

void test_each_schema_rule_family_refuses() {
    testing::note_case("each_schema_rule_family_refuses");
    struct Mutation {
        std::uint64_t id;
        const char* text;
        const char* what;
    };
    const Mutation mutations[] = {
        {kName, "A", "z.string().min(2) refuses a one-letter name"},
        {kEmail, "nobody", "z.string().email() refuses a bare word"},
        {kAge, "17", "z.number().int().min(18) refuses 17"},
        {kAge, "abc", "z.number() refuses a non-number"},
        {kRole, "guest", "z.enum refuses a value outside the set"},
        {kPassword, "short", "z.string().min(8) refuses a short password"},
        {kConfirm, "other", ".refine(a === b) refuses a mismatch"},
    };
    for (const Mutation& mutation : mutations) {
        SignupApp app;
        app.build();
        type_valid(app, mutation.id);
        testing::expect(edit(app, mutation.id, mutation.text), "typed the bad value");
        testing::expect(app.tap(kSave), "tapped Save");
        app.expect_text(kSaved, "", mutation.what);
    }
}

void test_the_reset_button_restores_the_defaults() {
    testing::note_case("the_reset_button_restores_the_defaults");
    SignupApp app;
    app.build();
    testing::expect(edit(app, kName, "Ada"), "typed the name");
    app.expect_text(kDirty, "dirty", "dirty before the reset");
    testing::expect(app.tap(kReset), "tapped Reset");
    app.expect_text(kDirty, "clean", "reset() restored the defaults");
}

} // namespace

int main() {
    test_the_form_starts_pristine();
    test_typing_marks_the_form_dirty();
    test_an_empty_submit_is_refused_and_counted();
    test_a_valid_submit_runs_the_handler_with_typed_data();
    test_each_schema_rule_family_refuses();
    test_the_reset_button_restores_the_defaults();
    if (testing::failures() != 0) {
        tessera::testing::err() << testing::failures() << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "forms_rhf: ok\n";
    return 0;
}
