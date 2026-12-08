// SPDX-License-Identifier: MIT

#include "tessera/ui/forms/form_session.hpp"

#include <utility>

namespace tessera::ui::forms {

bool FormSession::is_dirty() const {
    for (const FieldState& field : form_->fields()) {
        if (field.dirty) {
            return true;
        }
    }
    return false;
}

std::vector<std::string> FormSession::dirty_fields() const {
    std::vector<std::string> names;
    for (const FieldState& field : form_->fields()) {
        if (field.dirty) {
            names.push_back(field.name);
        }
    }
    return names;
}

SubmitTicket FormSession::begin_submit() {
    SubmitTicket ticket;
    if (submitting_) {
        ticket.epoch = epoch_;
        ticket.validation.status = SubmitStatus::Pending;
        return ticket;
    }
    ticket.validation = form_->submit();
    if (ticket.validation.status != SubmitStatus::Ok) {
        ticket.epoch = epoch_;
        return ticket;
    }
    submitting_ = true;
    submitted_ = true;
    submit_successful_ = false;
    ++submit_count_;
    ticket.epoch = ++epoch_;
    ticket.started = true;
    return ticket;
}

bool FormSession::finish_submit(std::uint64_t epoch, std::span<const ServerError> errors) {
    if (!submitting_ || epoch != epoch_) {
        return false;
    }
    submitting_ = false;
    submit_successful_ = errors.empty();
    apply_server_errors(errors);
    return true;
}

std::size_t FormSession::apply_server_errors(std::span<const ServerError> errors) {
    std::size_t mapped = 0;
    const FormConfig& config = form_->config();
    for (const ServerError& error : errors) {
        FormIssue issue;
        issue.code = error.code;
        issue.message = error.message;
        issue.severity = IssueSeverity::Error;
        const auto id = form_->find_field(error.path);
        FieldState* field = id.has_value() ? form_->mutable_field(*id) : nullptr;
        if (field == nullptr) {
            form_->add_form_issue(std::move(issue));
            continue;
        }
        if (issue.code.size() > config.max_issue_code_bytes) {
            issue.code.resize(config.max_issue_code_bytes);
        }
        if (issue.message.size() > config.max_issue_message_bytes) {
            issue.message.resize(config.max_issue_message_bytes);
        }
        issue.field = field->id;
        if (field->issues.size() < config.max_issues_per_field) {
            field->issues.push_back(std::move(issue));
        }
        ++field->issue_count;
        field->state = ValidationState::Invalid;
        field->touched = true; // a server error is shown, so the field must read as interacted
        ++mapped;
    }
    return mapped;
}

bool FormSession::reset(std::span<const std::pair<std::string, FormValue>> values) {
    for (const auto& [name, value] : values) {
        if (!form_->find_field(name).has_value() ||
            (value.kind == FormValueKind::String &&
             value.text.size() > form_->config().max_value_bytes)) {
            return false;
        }
    }
    for (const auto& [name, value] : values) {
        if (FieldState* field = form_->mutable_field(*form_->find_field(name))) {
            field->initial = value;
        }
    }
    form_->reset();
    submitting_ = false;
    submitted_ = false;
    submit_successful_ = false;
    submit_count_ = 0;
    ++epoch_; // an in-flight submission now reports a stale epoch
    return true;
}

} // namespace tessera::ui::forms
