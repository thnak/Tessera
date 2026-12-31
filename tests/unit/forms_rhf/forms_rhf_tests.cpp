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
constexpr std::uint64_t kRating = 2007;
constexpr std::uint64_t kTick = 2008; // names the checkbox for type_valid's `skip`
constexpr std::uint64_t kFill = 2012;
constexpr std::uint64_t kCheck = 2013;
constexpr std::uint64_t kLoad = 2014;
constexpr std::uint64_t kSummary = 2025;
constexpr std::uint64_t kPlan = 2026;
constexpr std::uint64_t kSave = 2010;
constexpr std::uint64_t kReset = 2011;
constexpr std::uint64_t kSaved = 2020;
constexpr std::uint64_t kTotal = 2021;
constexpr std::uint64_t kDirty = 2022;
constexpr std::uint64_t kSubmitted = 2023;
constexpr std::uint64_t kCount = 2024;

bool shows(const tessera::ui::Node& node, std::string_view text) {
    const auto& paint = node.paint_data();
    if (paint.has_value() && paint->text == text) {
        return true;
    }
    for (const auto& child : node.children()) {
        if (shows(*child, text)) {
            return true;
        }
    }
    return false;
}

class SignupApp final : public testing::TestApp {
public:
    void build_scene() override {
        mount(page_);
    }

private:
    formsrhf::SignupPage page_;
};

// Clicks the checkbox: the automation id is on the instance's wrapper, the control is its child.
// Without the library stylesheet the control has no height to tap, so the click is dispatched to
// it.
bool tick(SignupApp& app) {
    tessera::ui::Node* wrapper = app.find(2008);
    if (wrapper == nullptr || wrapper->children().empty()) {
        return false;
    }
    tessera::ui::Event event;
    event.type = tessera::ui::EventType::Click;
    const bool dispatched = tessera::ui::dispatch_event_to(*wrapper->children().front(), event);
    (void)app.settle();
    return dispatched;
}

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
    if (skip != kTick) {
        testing::expect(tick(app), "ticked the terms");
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
        {kRating, "0.25", "z.number().min(0.5) refuses 0.25"},
        {kRating, "5.5", "z.number().max(5) refuses 5.5"},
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

void test_the_checkbox_and_decimal_reach_the_handler_typed() {
    testing::note_case("the_checkbox_and_decimal_reach_the_handler_typed");
    SignupApp app;
    app.build();
    type_valid(app, kTick);
    testing::expect(app.tap(kSave), "tapped Save");
    app.expect_text(kSaved, "", "an unticked required checkbox refuses the submit");
    testing::expect(shows(app.root(), "Accept the terms"), "with its message");
    testing::expect(edit(app, kRating, "4.25"), "typed a fraction");
    testing::expect(tick(app), "ticked the terms");
    testing::expect(app.tap(kSave), "tapped Save");
    app.expect_text(kSummary, "4.25/yes/free", "data holds a number, a boolean and the select");
}

void test_set_value_writes_the_fields() {
    testing::note_case("set_value_writes_the_fields");
    SignupApp app;
    app.build();
    app.expect_text(kPlan, "free", "useWatch reads the default");
    testing::expect(app.tap(kFill), "tapped Fill");
    app.expect_text(kPlan, "pro", "useWatch follows setValue");
    app.expect_text(kDirty, "dirty", "setValue changed the controller");
    for (const std::uint64_t id : {kEmail, kPassword, kConfirm}) {
        testing::expect(edit(app, id, id == kEmail ? "g@h.io" : "correct horse"), "typed the rest");
    }
    testing::expect(app.tap(kSave), "tapped Save");
    app.expect_text(kSaved, "Grace", "the set name was submitted");
    app.expect_text(kTotal, "40", "and the set age");
    app.expect_text(kSummary, "1.5/yes/pro", "and the set checkbox and select");
    app.expect_text(kPlan, "free", "reset() in the handler restores the default");
}

void test_trigger_shows_the_errors() {
    testing::note_case("trigger_shows_the_errors");
    SignupApp app;
    app.build();
    testing::expect(!shows(app.root(), "Name is too short"), "a pristine form shows no error");
    testing::expect(app.tap(kCheck), "tapped Check");
    testing::expect(shows(app.root(), "Name is too short"), "trigger() validated every field");
    app.expect_text(kCount, "0", "without submitting");
}

void test_reset_with_values_makes_new_defaults() {
    testing::note_case("reset_with_values_makes_new_defaults");
    SignupApp app;
    app.build();
    testing::expect(edit(app, kName, "Ada"), "typed the name");
    testing::expect(app.tap(kLoad), "tapped Load");
    app.expect_text(kDirty, "clean", "the loaded values are the defaults");
    testing::expect(edit(app, kName, "Eve"), "edited");
    testing::expect(app.tap(kReset), "tapped Reset");
    app.expect_text(kDirty, "clean", "reset() returns to the loaded values");
    testing::expect(edit(app, kEmail, "g@h.io") && edit(app, kPassword, "correct horse") &&
                        edit(app, kConfirm, "correct horse") && tick(app) && app.tap(kSave),
                    "completed and saved");
    app.expect_text(kSaved, "Loaded", "the loaded name is submitted");
    app.expect_text(kTotal, "30", "and the loaded age");
}

} // namespace

int main() {
    test_the_checkbox_and_decimal_reach_the_handler_typed();
    test_set_value_writes_the_fields();
    test_trigger_shows_the_errors();
    test_reset_with_values_makes_new_defaults();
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
