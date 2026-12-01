// SPDX-License-Identifier: MIT

#include "transfer.hpp"

#include <algorithm>
#include <cstdint>
#include <map>
#include <memory>
#include <utility>
#include <vector>

namespace notes {
namespace {

// --- writer ----------------------------------------------------------------------------------

void put_string(std::string& out, std::string_view text) {
    out += '"';
    for (const char c : text) {
        switch (c) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (static_cast<unsigned char>(c) < 0x20U) {
                static constexpr char kHex[] = "0123456789abcdef";
                out += "\\u00";
                out += kHex[(static_cast<unsigned char>(c) >> 4U) & 0xFU];
                out += kHex[static_cast<unsigned char>(c) & 0xFU];
            } else {
                out += c;
            }
        }
    }
    out += '"';
}

// --- reader ----------------------------------------------------------------------------------

struct Value;
using Object = std::map<std::string, Value, std::less<>>;

struct Value {
    enum class Kind { Null, Bool, Number, String, Array, Object } kind = Kind::Null;
    bool boolean = false;
    long long number = 0;
    std::string string;
    std::vector<Value> array;
    std::shared_ptr<Object> object;
};

class Parser {
  public:
    explicit Parser(std::string_view text) : text_(text) {}

    std::expected<Value, std::string> parse() {
        auto value = parse_value(0);
        if (!value) {
            return value;
        }
        skip();
        if (pos_ != text_.size()) {
            return fail("trailing text");
        }
        return value;
    }

  private:
    std::unexpected<std::string> fail(const std::string& what) const {
        return std::unexpected(what + " at byte " + std::to_string(pos_));
    }

    void skip() {
        while (pos_ < text_.size() && (text_[pos_] == ' ' || text_[pos_] == '\n' ||
                                       text_[pos_] == '\r' || text_[pos_] == '\t')) {
            ++pos_;
        }
    }

    bool eat(char c) {
        skip();
        if (pos_ < text_.size() && text_[pos_] == c) {
            ++pos_;
            return true;
        }
        return false;
    }

    bool word(std::string_view w) {
        if (text_.substr(pos_, w.size()) == w) {
            pos_ += w.size();
            return true;
        }
        return false;
    }

    std::expected<Value, std::string> parse_value(int depth) {
        if (depth > 16) {
            return fail("nesting too deep");
        }
        skip();
        if (pos_ >= text_.size()) {
            return fail("unexpected end");
        }
        Value value;
        const char c = text_[pos_];
        if (c == '{') {
            ++pos_;
            value.kind = Value::Kind::Object;
            value.object = std::make_shared<Object>();
            if (eat('}')) {
                return value;
            }
            do {
                skip();
                auto key = parse_string();
                if (!key) {
                    return std::unexpected(key.error());
                }
                if (!eat(':')) {
                    return fail("expected ':'");
                }
                auto member = parse_value(depth + 1);
                if (!member) {
                    return member;
                }
                (*value.object)[*key] = std::move(*member);
            } while (eat(','));
            if (!eat('}')) {
                return fail("expected '}'");
            }
            return value;
        }
        if (c == '[') {
            ++pos_;
            value.kind = Value::Kind::Array;
            if (eat(']')) {
                return value;
            }
            do {
                auto element = parse_value(depth + 1);
                if (!element) {
                    return element;
                }
                value.array.push_back(std::move(*element));
            } while (eat(','));
            if (!eat(']')) {
                return fail("expected ']'");
            }
            return value;
        }
        if (c == '"') {
            auto text = parse_string();
            if (!text) {
                return std::unexpected(text.error());
            }
            value.kind = Value::Kind::String;
            value.string = std::move(*text);
            return value;
        }
        if (word("true") || word("false")) {
            value.kind = Value::Kind::Bool;
            value.boolean = text_[pos_ - 1] == 'e' && text_[pos_ - 2] == 'u';
            return value;
        }
        if (word("null")) {
            return value;
        }
        const std::size_t start = pos_;
        if (c == '-') {
            ++pos_;
        }
        while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') {
            ++pos_;
        }
        if (pos_ == start || (c == '-' && pos_ == start + 1) || pos_ - start > 15) {
            return fail("unexpected character");
        }
        value.kind = Value::Kind::Number;
        value.number = std::stoll(std::string(text_.substr(start, pos_ - start)));
        return value;
    }

    static void put_utf8(std::string& out, std::uint32_t cp) {
        if (cp < 0x80U) {
            out += static_cast<char>(cp);
        } else if (cp < 0x800U) {
            out += static_cast<char>(0xC0U | (cp >> 6U));
            out += static_cast<char>(0x80U | (cp & 0x3FU));
        } else if (cp < 0x10000U) {
            out += static_cast<char>(0xE0U | (cp >> 12U));
            out += static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU));
            out += static_cast<char>(0x80U | (cp & 0x3FU));
        } else {
            out += static_cast<char>(0xF0U | (cp >> 18U));
            out += static_cast<char>(0x80U | ((cp >> 12U) & 0x3FU));
            out += static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU));
            out += static_cast<char>(0x80U | (cp & 0x3FU));
        }
    }

    std::expected<std::uint32_t, std::string> hex4() {
        if (pos_ + 4 > text_.size()) {
            return fail("short \\u escape");
        }
        std::uint32_t value = 0;
        for (int i = 0; i < 4; ++i) {
            const char h = text_[pos_++];
            value <<= 4U;
            if (h >= '0' && h <= '9') {
                value |= static_cast<std::uint32_t>(h - '0');
            } else if (h >= 'a' && h <= 'f') {
                value |= static_cast<std::uint32_t>(h - 'a' + 10);
            } else if (h >= 'A' && h <= 'F') {
                value |= static_cast<std::uint32_t>(h - 'A' + 10);
            } else {
                return fail("bad \\u escape");
            }
        }
        return value;
    }

    std::expected<std::string, std::string> parse_string() {
        if (pos_ >= text_.size() || text_[pos_] != '"') {
            return fail("expected a string");
        }
        ++pos_;
        std::string out;
        while (pos_ < text_.size() && text_[pos_] != '"') {
            const char c = text_[pos_++];
            if (c != '\\') {
                out += c;
                continue;
            }
            if (pos_ >= text_.size()) {
                break;
            }
            const char e = text_[pos_++];
            switch (e) {
            case 'n':
                out += '\n';
                break;
            case 'r':
                out += '\r';
                break;
            case 't':
                out += '\t';
                break;
            case 'b':
                out += '\b';
                break;
            case 'f':
                out += '\f';
                break;
            case 'u': {
                auto cp = hex4();
                if (!cp) {
                    return std::unexpected(cp.error());
                }
                std::uint32_t code = *cp;
                if (code >= 0xD800U && code < 0xDC00U && text_.substr(pos_, 2) == "\\u") {
                    pos_ += 2;
                    auto low = hex4();
                    if (!low) {
                        return std::unexpected(low.error());
                    }
                    code = 0x10000U + ((code - 0xD800U) << 10U) + (*low - 0xDC00U);
                }
                put_utf8(out, code);
                break;
            }
            default:
                out += e; // \" \\ \/
            }
        }
        if (pos_ >= text_.size()) {
            return fail("unterminated string");
        }
        ++pos_;
        return out;
    }

    std::string_view text_;
    std::size_t pos_ = 0;
};

const Value* member(const Value& object, std::string_view key) {
    if (object.kind != Value::Kind::Object) {
        return nullptr;
    }
    const auto found = object.object->find(key);
    return found == object.object->end() ? nullptr : &found->second;
}

std::string string_of(const Value& object, std::string_view key) {
    const Value* value = member(object, key);
    return value != nullptr && value->kind == Value::Kind::String ? value->string : std::string();
}

int int_of(const Value& object, std::string_view key, int fallback) {
    const Value* value = member(object, key);
    return value != nullptr && value->kind == Value::Kind::Number ? static_cast<int>(value->number)
                                                                  : fallback;
}

bool bool_of(const Value& object, std::string_view key) {
    const Value* value = member(object, key);
    return value != nullptr && value->kind == Value::Kind::Bool && value->boolean;
}

} // namespace

std::string library_to_json(const Library& library) {
    std::string out = "{\"format\":\"tessera-notes\",\"version\":2,\"notebooks\":[";
    for (std::size_t i = 0; i < library.notebooks.size(); ++i) {
        const Notebook& nb = library.notebooks[i];
        out += (i == 0 ? "" : ",") + std::string("{\"id\":") + std::to_string(nb.id) + ",\"name\":";
        put_string(out, nb.name);
        out += ",\"parent\":" + std::to_string(nb.parent) + "}";
    }
    out += "],\"notes\":[";
    for (std::size_t i = 0; i < library.entries.size(); ++i) {
        const Entry& entry = library.entries[i];
        out += (i == 0 ? "" : ",") + std::string("{\"id\":") + std::to_string(entry.id) +
               ",\"title\":";
        put_string(out, entry.title);
        out += ",\"body\":";
        put_string(out, entry.body);
        out += ",\"notebook\":" + std::to_string(entry.notebook) + ",\"tags\":[";
        const std::vector<std::string> tags = split_tags(entry.tags);
        for (std::size_t t = 0; t < tags.size(); ++t) {
            out += t == 0 ? "" : ",";
            put_string(out, tags[t]);
        }
        out += std::string("],\"pinned\":") + (entry.pinned ? "true" : "false") +
               ",\"trashed\":" + (entry.trashed ? "true" : "false") + ",\"created\":";
        put_string(out, entry.created);
        out += ",\"updated\":";
        put_string(out, entry.updated);
        out += "}";
    }
    out += "]}";
    return out;
}

std::expected<Library, std::string> library_from_json(std::string_view text) {
    auto root = Parser(text).parse();
    if (!root) {
        return std::unexpected("not JSON: " + root.error());
    }
    if (string_of(*root, "format") != "tessera-notes") {
        return std::unexpected("not a Tessera notes export");
    }
    if (int_of(*root, "version", 0) > 2) {
        return std::unexpected("written by a newer version");
    }
    Library library;
    library.notebooks.clear();
    if (const Value* notebooks = member(*root, "notebooks");
        notebooks != nullptr && notebooks->kind == Value::Kind::Array) {
        for (const Value& item : notebooks->array) {
            Notebook nb;
            nb.id = int_of(item, "id", 0);
            nb.name = string_of(item, "name");
            nb.parent = int_of(item, "parent", 0);
            if (nb.id <= 0 || nb.name.empty()) {
                return std::unexpected("a notebook needs an id and a name");
            }
            library.notebooks.push_back(std::move(nb));
        }
    }
    if (find_notebook(library, kInbox) == nullptr) {
        library.notebooks.insert(library.notebooks.begin(), Notebook{kInbox, "Inbox", 0});
    }
    const Value* entries = member(*root, "notes");
    if (entries == nullptr || entries->kind != Value::Kind::Array) {
        return std::unexpected("the document has no notes list");
    }
    for (const Value& item : entries->array) {
        Entry entry;
        entry.id = int_of(item, "id", 0);
        entry.title = string_of(item, "title");
        entry.body = string_of(item, "body");
        entry.notebook = int_of(item, "notebook", kInbox);
        if (find_notebook(library, entry.notebook) == nullptr) {
            entry.notebook = kInbox;
        }
        std::string tags;
        if (const Value* list = member(item, "tags");
            list != nullptr && list->kind == Value::Kind::Array) {
            for (const Value& tag : list->array) {
                tags += (tags.empty() ? "" : ",") + tag.string;
            }
        }
        entry.tags = normalize_tags(tags);
        entry.pinned = bool_of(item, "pinned");
        entry.trashed = bool_of(item, "trashed");
        entry.created = string_of(item, "created");
        entry.updated = string_of(item, "updated");
        if (entry.id <= 0 || entry.title.empty()) {
            return std::unexpected("a note needs an id and a title");
        }
        library.entries.push_back(std::move(entry));
    }
    return library;
}

ImportReport merge_library(Library& into, const Library& incoming) {
    ImportReport report;
    std::map<int, int> remap;
    for (const Notebook& nb : incoming.notebooks) {
        const auto same =
            std::find_if(into.notebooks.begin(), into.notebooks.end(),
                         [&nb](const Notebook& mine) { return mine.name == nb.name; });
        if (same != into.notebooks.end()) {
            remap[nb.id] = same->id;
            continue;
        }
        const int id = next_notebook_id(into);
        into.notebooks.push_back(Notebook{id, nb.name, 0});
        remap[nb.id] = id;
        ++report.notebooks;
    }
    for (const Notebook& nb : incoming.notebooks) { // parents once every notebook has its new id
        if (nb.parent != 0 && remap.contains(nb.parent) && remap[nb.id] != remap[nb.parent]) {
            for (Notebook& mine : into.notebooks) {
                if (mine.id == remap[nb.id] && mine.parent == 0 && mine.id != kInbox) {
                    mine.parent = remap[nb.parent];
                }
            }
        }
    }
    for (const Entry& entry : incoming.entries) {
        Entry copy = entry;
        copy.id = next_entry_id(into);
        copy.notebook = remap.contains(entry.notebook) ? remap[entry.notebook] : kInbox;
        into.entries.push_back(std::move(copy));
        ++report.notes;
    }
    return report;
}

} // namespace notes
