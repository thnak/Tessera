// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/forms/form_model.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::forms {

// useForm formState facade over a Form (ADR-107): isDirty, isSubmitting, isSubmitted, submitCount,
// reset(values) and server-error mapping. It owns only the submit bookkeeping of spec section 1
// (FormState); values, rules and issues stay in the Form. No I/O, no waiting: the caller performs
// the request and reports back with the ticket's epoch.
//
// react-hook-form validates every field on submit regardless of touch; construct the Form with
// FormConfig::require_touched_for_submit = false to get that policy.
struct ServerError {
    std::string path; // field name; unknown names become form-level issues
    std::string code; // stable machine code ("server", "taken", ...)
    std::string message;
};

struct SubmitTicket {
    SubmitResult validation; // result of the synchronous gate
    std::uint64_t epoch = 0; // identifies this attempt for finish_submit
    bool started = false;    // true when the caller should now perform the request
};

class FormSession {
public:
    explicit FormSession(Form& form)
        : form_(&form) {}

    [[nodiscard]] bool is_dirty() const;
    [[nodiscard]] std::vector<std::string> dirty_fields() const;
    [[nodiscard]] bool is_submitting() const {
        return submitting_;
    }
    [[nodiscard]] bool is_submitted() const {
        return submitted_;
    }
    [[nodiscard]] bool is_submit_successful() const {
        return submit_successful_;
    }
    [[nodiscard]] std::size_t submit_count() const {
        return submit_count_;
    }
    [[nodiscard]] std::uint64_t submit_epoch() const {
        return epoch_;
    }

    // Validates through Form::submit(). Ok starts a submission (is_submitting, new epoch); a second
    // call while one is in flight is deduped: started=false and the in-flight epoch is returned.
    SubmitTicket begin_submit();
    // Completes the attempt named by `epoch`. Returns false (and changes nothing) for a stale epoch
    // (reset, or a newer submission). Server errors map to fields by path (unknown paths become
    // form-level issues); an empty list marks the submission successful.
    bool finish_submit(std::uint64_t epoch, std::span<const ServerError> errors = {});

    // Maps server errors without a submit (RHF setError). Returns the number mapped to fields.
    std::size_t apply_server_errors(std::span<const ServerError> errors);

    // reset(values): each named field's value becomes its new initial value; unnamed fields return
    // to their current initial. Clears dirty/touched/issues and submit state, cancels async work
    // and invalidates any in-flight submission. Returns false (nothing changed) on an unknown name
    // or an oversized value.
    bool reset(std::span<const std::pair<std::string, FormValue>> values = {});

private:
    Form* form_;
    bool submitting_ = false;
    bool submitted_ = false;
    bool submit_successful_ = false;
    std::size_t submit_count_ = 0;
    std::uint64_t epoch_ = 0;
};

} // namespace tessera::ui::forms
