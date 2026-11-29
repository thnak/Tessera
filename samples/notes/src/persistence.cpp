// SPDX-License-Identifier: MIT

#include "persistence.hpp"

#include <charconv>
#include <utility>

namespace notes {
namespace {

constexpr std::string_view kNotesHeader = "notes-v1";
constexpr std::string_view kPrefsHeader = "prefs-v1";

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

std::string format_prefs(const gen::NotesUi& state) {
    std::string out(kPrefsHeader);
    out += "\nquery\t";
    escape_into(out, state.query);
    out += std::string("\ndark\t") + (state.dark ? "1" : "0") + "\nlang\t";
    escape_into(out, state.lang);
    out += '\n';
    return out;
}

std::expected<gen::NotesUi, std::string> parse_prefs(std::string_view text) {
    const auto lines = split(text, '\n');
    if (lines.empty() || lines.front() != kPrefsHeader) {
        return std::unexpected("not a prefs-v1 entry");
    }
    gen::NotesUi prefs;
    for (std::size_t i = 1; i < lines.size(); ++i) {
        const auto fields = split(lines[i], '\t');
        if (fields.size() != 2) {
            continue;
        }
        if (fields[0] == "query") {
            prefs.query = unescape(fields[1]);
        } else if (fields[0] == "dark") {
            prefs.dark = fields[1] == "1";
        } else if (fields[0] == "lang") {
            prefs.lang = unescape(fields[1]);
        }
    }
    return prefs;
}

Persistence::Persistence(tessera::appfw::Storage& storage, NotesService& notes,
                         tessera::store::NotesUiStore& ui)
    : storage_(&storage), notes_(&notes), ui_(&ui), saved_prefs_(ui.state().get()) {
    notes.set_on_change([this] { save_notes(); });
    ui_subscription_ = ui.state().subscribe(&Persistence::on_ui_changed, this);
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
    (void)storage_->load("prefs", {}, [this, on_prefs, user](auto value) {
        prefs_loaded_ = true;
        if (!value) {
            return;
        }
        if (auto parsed = parse_prefs(value->data)) {
            saved_prefs_ = *parsed;
            ui_->setQuery(parsed->query);
            ui_->setDark(parsed->dark);
            ui_->setLang(parsed->lang);
            if (on_prefs != nullptr) {
                on_prefs(user, *parsed);
            }
        }
    });
}

void Persistence::save_notes() {
    (void)storage_->save("notes", format_notes(notes_->all()), {},
                         [this](auto) { ++saves_completed_; });
}

void Persistence::save_prefs() {
    (void)storage_->save("prefs", format_prefs(ui_->state().get()), {},
                         [this](auto) { ++saves_completed_; });
}

void Persistence::on_ui_changed(void* self, const gen::NotesUi& state) {
    auto& me = *static_cast<Persistence*>(self);
    if (!me.prefs_loaded_ || state == me.saved_prefs_) {
        return;
    }
    me.saved_prefs_ = state;
    me.save_prefs();
}

} // namespace notes
