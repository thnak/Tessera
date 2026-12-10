// SPDX-License-Identifier: MIT
//
// useForm formState facade (ADR-107): dirty, submit lifecycle with epoch dedup, server-error
// mapping, reset(values).

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/forms/form_session.hpp"
#include "tessera/ui/forms/schema_import.hpp"

#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace tessera::ui::forms;

int failures = 0;

void check(bool condition, std::string_view name) {
    if (!condition) {
        tessera::testing::err() << "forms_session: FAIL " << name << "\n";
        ++failures;
    }
}

struct Fixture {
    Form form;
    FormSession session;
    Fixture()
        : form(config()),
          session(form) {
        apply_schema(form, import_zod_schema(
                               "z.object({ email: z.string().email(), name: z.string().min(1) })"));
    }
    static FormConfig config() {
        FormConfig c;
        c.require_touched_for_submit = false;
        return c;
    }
    void set(std::string_view name, std::string_view value) {
        form.set_value(*form.find_field(name), FormValue::from_string(value));
    }
};

void test_dirty() {
    Fixture f;
    check(!f.session.is_dirty() && f.session.dirty_fields().empty(), "pristine form is not dirty");
    f.set("name", "Ada");
    check(f.session.is_dirty() && f.session.dirty_fields() == std::vector<std::string>{"name"},
          "dirty names the edited field");
}

void test_submit_lifecycle() {
    Fixture f;
    SubmitTicket invalid = f.session.begin_submit();
    check(!invalid.started && invalid.validation.status == SubmitStatus::Invalid &&
              !f.session.is_submitting() && f.session.submit_count() == 0,
          "an invalid form does not start a submission");
    f.set("email", "a@b.co");
    f.set("name", "Ada");
    SubmitTicket ticket = f.session.begin_submit();
    check(ticket.started && f.session.is_submitting() && f.session.submit_count() == 1,
          "a valid form starts a submission");
    SubmitTicket again = f.session.begin_submit();
    check(!again.started && again.epoch == ticket.epoch && f.session.submit_count() == 1,
          "a double submit is deduped to the in-flight epoch");
    check(f.session.finish_submit(ticket.epoch) && !f.session.is_submitting() &&
              f.session.is_submitted() && f.session.is_submit_successful(),
          "finish without errors is a success");
    check(!f.session.finish_submit(ticket.epoch), "finishing twice is ignored");
}

void test_server_errors() {
    Fixture f;
    f.set("email", "a@b.co");
    f.set("name", "Ada");
    SubmitTicket ticket = f.session.begin_submit();
    const std::vector<ServerError> errors = {{"email", "taken", "Already registered"},
                                             {"nope", "server", "Try later"}};
    check(f.session.finish_submit(ticket.epoch, errors) && !f.session.is_submit_successful(),
          "server errors finish the attempt unsuccessfully");
    const FieldState* email = f.form.field("email");
    check(email->state == ValidationState::Invalid && email->issues.size() == 1 &&
              email->issues[0].code == "taken" && email->issues[0].field == email->id,
          "a known path lands on the field");
    check(f.form.form_issues().size() == 1 && f.form.form_issues()[0].code == "server",
          "an unknown path becomes a form-level issue");
    f.set("email", "c@d.co");
    check(f.form.field("email")->state == ValidationState::Valid,
          "editing clears the server error");
    check(f.session.apply_server_errors(errors) == 1, "setError maps without a submit");
}

void test_reset_values_and_stale_epoch() {
    Fixture f;
    f.set("email", "a@b.co");
    f.set("name", "Ada");
    SubmitTicket ticket = f.session.begin_submit();
    const std::vector<std::pair<std::string, FormValue>> values = {
        {"name", FormValue::from_string("Grace")}};
    check(f.session.reset(values), "reset(values) succeeds");
    check(f.form.field("name")->value.text == "Grace" && !f.session.is_dirty() &&
              !f.session.is_submitting() && f.session.submit_count() == 0,
          "the values become the new baseline and submit state clears");
    check(f.form.field("email")->value.text.empty(), "unnamed fields return to their initial");
    check(!f.session.finish_submit(ticket.epoch), "a submission in flight at reset is stale");
    f.set("name", "Other");
    f.session.reset();
    check(f.form.field("name")->value.text == "Grace", "reset() keeps the new baseline");
    const std::vector<std::pair<std::string, FormValue>> bad = {
        {"missing", FormValue::from_string("x")}};
    check(!f.session.reset(bad), "an unknown field name rejects the whole reset");
}

} // namespace

int main() {
    test_dirty();
    test_submit_lifecycle();
    test_server_errors();
    test_reset_values_and_stale_epoch();
    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "forms_session: ok\n";
    return 0;
}
