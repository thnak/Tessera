// SPDX-License-Identifier: MIT

#include "persistence.hpp"

#include <charconv>
#include <utility>

namespace notes {
namespace {

constexpr std::string_view kNotesHeader = "notes-v1";

void escape_into(std::string& out, std::string_view text) {
    for (const char c : text) {
        switch (c) {
        case '\\':
            out += "\\\\";
            break;
        case '\t':
            out += "\\t";
            break;
        case '\n':
            out += "\\n";
            break;
        default:
            out += c;
        }
    }
}

std::string unescape(std::string_view text) {
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\\' && i + 1 < text.size()) {
            ++i;
            out += text[i] == 't' ? '\t' : text[i] == 'n' ? '\n' : text[i];
        } else {
            out += text[i];
        }
    }
    return out;
}

std::vector<std::string_view> split(std::string_view text, char separator) {
    std::vector<std::string_view> parts;
    std::size_t start = 0;
    while (true) {
        const std::size_t at = text.find(separator, start);
        if (at == std::string_view::npos) {
            parts.push_back(text.substr(start));
            return parts;
        }
        parts.push_back(text.substr(start, at - start));
        start = at + 1;
    }
}

} // namespace

std::string format_notes(const std::vector<Note>& notes) {
    std::string out(kNotesHeader);
    out += '\n';
    for (const Note& note : notes) {
        out += std::to_string(note.id) + '\t';
        escape_into(out, note.updated);
        out += '\t';
        escape_into(out, note.title);
        out += '\t';
        escape_into(out, note.body);
        out += '\n';
    }
    return out;
}

std::expected<std::vector<Note>, std::string> parse_notes(std::string_view text) {
    const auto lines = split(text, '\n');
    if (lines.empty() || lines.front() != kNotesHeader) {
        return std::unexpected("not a notes-v1 entry");
    }
    std::vector<Note> notes;
    for (std::size_t i = 1; i < lines.size(); ++i) {
        if (lines[i].empty()) {
            continue;
        }
        const auto fields = split(lines[i], '\t');
        Note note;
        if (fields.size() != 4 ||
            std::from_chars(fields[0].data(), fields[0].data() + fields[0].size(), note.id).ec !=
                std::errc{}) {
            return std::unexpected("bad note record on line " + std::to_string(i + 1));
        }
        note.updated = unescape(fields[1]);
        note.title = unescape(fields[2]);
        note.body = unescape(fields[3]);
        notes.push_back(std::move(note));
    }
    return notes;
}

Persistence::Persistence(tessera::appfw::Storage& storage, NotesService& notes,
                         tessera::store::NotesUiStore& ui)
    : storage_(&storage), notes_(&notes), ui_(&ui), prefs_(storage, ui, {.name = "prefs"}) {
    notes.set_on_change([this] { save_notes(); });
}

Persistence::~Persistence() { notes_->set_on_change({}); }

void Persistence::load(void (*on_prefs)(void* user, const gen::NotesUi& prefs), void* user) {
    (void)storage_->load("notes", {}, [this](auto value) {
        if (!value) {
            return; // not found on a first launch, or corrupt: Storage recorded it; keep defaults
        }
        if (auto parsed = parse_notes(value->data)) {
            notes_->load(std::move(*parsed));
        }
    });
    // A missing or corrupt prefs entry keeps the defaults; `on_prefs` runs once the saved state
    // was applied so the caller can set the theme and the language.
    (void)prefs_.load([this, on_prefs, user](tessera::appfw::PersistStatus status) {
        if (status == tessera::appfw::PersistStatus::Loaded && on_prefs != nullptr) {
            on_prefs(user, ui_->state().get());
        }
    });
}

void Persistence::save_notes() {
    (void)storage_->save("notes", format_notes(notes_->all()), {},
                         [this](auto) { ++saves_completed_; });
}

} // namespace notes
