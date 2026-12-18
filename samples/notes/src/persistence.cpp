// SPDX-License-Identifier: MIT

#include "persistence.hpp"

#include "transfer.hpp"

#include <charconv>
#include <utility>
#include <vector>

namespace notes {
namespace {

constexpr std::string_view kSettingsHeader = "settings-v1";
constexpr const char* kExportTitle = "Export notes";
constexpr const char* kImportTitle = "Import notes";
constexpr const char* kExportFileName = "notes.json";
constexpr const char* kJsonFilter = "JSON";
constexpr const char* kJsonExtension = ".json";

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

void put(std::string& out, std::string_view key, std::string_view value) {
    out += key;
    out += '\t';
    escape_into(out, value);
    out += '\n';
}

} // namespace

std::string format_settings(const ServicePrefs& settings) {
    std::string out(kSettingsHeader);
    out += '\n';
    put(out, "default_notebook", std::to_string(settings.default_notebook));
    put(out, "sort", settings.sort);
    put(out, "pinned_only", settings.pinned_only ? "1" : "0");
    return out;
}

std::expected<ServicePrefs, std::string> parse_settings(std::string_view text) {
    const auto lines = split(text, '\n');
    if (lines.empty() || lines.front() != kSettingsHeader) {
        return std::unexpected("not a settings-v1 entry");
    }
    ServicePrefs settings;
    for (std::size_t i = 1; i < lines.size(); ++i) {
        const auto fields = split(lines[i], '\t');
        if (fields.size() != 2) {
            continue;
        }
        const std::string value = unescape(fields[1]);
        if (fields[0] == "default_notebook") {
            std::from_chars(value.data(), value.data() + value.size(), settings.default_notebook);
        } else if (fields[0] == "sort") {
            settings.sort = value;
        } else if (fields[0] == "pinned_only") {
            settings.pinned_only = value == "1";
        }
    }
    return settings;
}

Persistence::Persistence(tessera::appfw::Storage& storage, tessera::appfw::ShellService& shell,
                         NotesService& notes, tessera::store::NotesUiStore& ui)
    : storage_(&storage), shell_(&shell), notes_(&notes), ui_(&ui),
      prefs_(storage, ui, {.name = "prefs"}), saved_settings_(notes.prefs()) {
    notes.set_on_change([this] { save_notes(); });
    notes.set_on_prefs([this] { save_settings(); });
    notes.set_transfer([this](std::string json) { export_notes(std::move(json)); },
                       [this] { import_notes(); });
}

Persistence::~Persistence() {
    notes_->set_on_change({});
    notes_->set_on_prefs({});
    notes_->set_transfer({}, {});
}

void Persistence::load(void (*on_prefs)(void* user, const gen::NotesUi& prefs), void* user) {
    (void)storage_->load("notes", {}, [this](auto value) {
        if (!value) {
            return; // not found on a first launch, or corrupt: Storage recorded it; keep defaults
        }
        if (auto parsed = library_from_json(value->data)) {
            notes_->load(std::move(*parsed));
        }
    });
    // A missing or corrupt entry keeps the defaults; `on_prefs` runs once the saved store was
    // applied so the caller can set the theme and the language.
    (void)prefs_.load([this, on_prefs, user](tessera::appfw::PersistStatus status) {
        if (status == tessera::appfw::PersistStatus::Loaded && on_prefs != nullptr) {
            on_prefs(user, ui_->state().get());
        }
    });
    (void)storage_->load("settings", {}, [this](auto value) {
        if (!value) {
            return;
        }
        if (auto parsed = parse_settings(value->data)) {
            saved_settings_ = *parsed;
            notes_->apply_prefs(*parsed);
        }
    });
}

// One write: the service shows "saving" while any is in flight, "error" when the last one failed.
void Persistence::write(const char* name, std::string data) {
    ++pending_;
    const bool started = storage_->save(name, std::move(data), {}, [this](auto result) {
        ++saves_completed_;
        --pending_;
        failed_ = !result;
        if (pending_ == 0) {
            notes_->set_save_phase(failed_ ? "error" : "saved");
        }
    });
    if (!started) {
        --pending_;
        notes_->set_save_phase("error");
    }
}

void Persistence::save_notes() { write("notes", library_to_json(notes_->library())); }

void Persistence::save_settings() {
    saved_settings_ = notes_->prefs();
    write("settings", format_settings(saved_settings_));
}

void Persistence::export_notes(std::string json) {
    tessera::appfw::SaveDialogSpec spec;
    spec.title = kExportTitle;
    spec.suggested_name = kExportFileName;
    spec.filters.push_back(tessera::appfw::DialogFilter{kJsonFilter, {kJsonExtension}});
    const auto submitted = shell_->submit_save_dialog(
        std::move(spec),
        [this, json = std::move(json)](
            std::expected<std::vector<tessera::appfw::FileHandle>, tessera::appfw::ShellError>
                result) mutable {
            if (!result || result->empty()) {
                notes_->report_export(false);
                return;
            }
            const tessera::appfw::FileHandle handle = result->front();
            (void)shell_->revoke(handle);
            const bool started =
                storage_->write_file(handle.path, std::move(json), {}, [this](auto status) {
                    notes_->report_export(status.has_value());
                });
            if (!started) {
                notes_->report_export(false);
            }
        });
    if (!submitted) {
        notes_->report_export(false);
    }
}

void Persistence::import_notes() {
    tessera::appfw::OpenDialogSpec spec;
    spec.title = kImportTitle;
    spec.filters.push_back(tessera::appfw::DialogFilter{kJsonFilter, {kJsonExtension}});
    const auto submitted = shell_->submit_open_dialog(
        std::move(spec),
        [this](std::expected<std::vector<tessera::appfw::FileHandle>, tessera::appfw::ShellError>
                   result) {
            if (!result || result->empty()) {
                notes_->report_import({}, false);
                return;
            }
            const tessera::appfw::FileHandle handle = result->front();
            const std::string path = handle.path;
            (void)shell_->revoke(handle);
            const bool started = storage_->read_file(
                path, {}, [this](std::expected<std::string, tessera::appfw::StorageError> value) {
                    notes_->report_import(value ? *value : std::string(), value.has_value());
                });
            if (!started) {
                notes_->report_import({}, false);
            }
        });
    if (!submitted) {
        notes_->report_import({}, false);
    }
}

} // namespace notes
