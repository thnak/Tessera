// SPDX-License-Identifier: MIT
//
// The pure parts of the Notes app: the model, markdown-lite, the JSON transfer format, the undo
// history, the prefs text format and the seed. No window, no UI, no files.

#include "history.hpp"
#include "markdown.hpp"
#include "model.hpp"
#include "persistence.hpp"
#include "seed.hpp"
#include "transfer.hpp"

#include "tessera/testing/expect.hpp"

#include <algorithm>
#include <set>
#include <string>

namespace {

namespace testing = tessera::testing;
using namespace notes;

Entry entry(int id, std::string title, int notebook, std::string tags, std::string updated,
            bool pinned = false, bool trashed = false) {
    Entry e;
    e.id = id;
    e.title = std::move(title);
    e.notebook = notebook;
    e.tags = std::move(tags);
    e.updated = updated;
    e.created = updated;
    e.pinned = pinned;
    e.trashed = trashed;
    return e;
}

Library sample() {
    Library library;
    library.notebooks = {{1, "Inbox", 0}, {2, "Work", 0}, {3, "Plans", 2}, {4, "Personal", 0}};
    library.entries = {
        entry(1, "Alpha", 1, "idea", "2026-11-01 10:00"),
        entry(2, "beta", 2, "work,todo", "2026-11-03 10:00"),
        entry(3, "Gamma", 3, "work", "2026-11-02 10:00", true),
        entry(4, "Delta", 4, "home", "2026-11-04 10:00"),
        entry(5, "Epsilon", 2, "work", "2026-11-05 10:00", false, true),
    };
    return library;
}

std::vector<int> pick(const Library& library, const Filter& filter) {
    return select_entries(library, filter);
}

void test_text_helpers() {
    testing::expect(count_words("  one two\nthree\t four ") == 4, "words are whitespace separated");
    testing::expect(count_words("") == 0, "no words in nothing");
    testing::expect(normalize_tags(" Work, work ,Ideas,, ") == "work,ideas",
                    "tags are folded and unique");
    testing::expect(split_tags("").empty(), "no tags in nothing");
    testing::expect(snippet("\n\n  first   line \nsecond", 40) == "first line",
                    "the first non-empty line");
    // A cut never lands inside a UTF-8 sequence: each of these is two bytes.
    const std::string cut = snippet("\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9", 3);
    testing::expect(cut == "\xC3\xA9...", "snippet cuts on a character boundary: " + cut);

    const Match hit = find_match("The quick brown fox jumps", "BROWN", 4);
    testing::expect(
        hit.found && hit.hit == "brown" && hit.pre == "...ick " && hit.post == " fox...",
        "a match keeps its text and some context: " + hit.pre + "|" + hit.hit + "|" + hit.post);
    testing::expect(!find_match("abc", "z", 4).found && !find_match("abc", "", 4).found,
                    "no match, no hit");
    const Match start = find_match("brown fox", "brown", 20);
    testing::expect(start.pre.empty() && start.post == " fox", "no ellipsis when nothing was cut");
}

void test_views() {
    const Library library = sample();
    Filter all;
    testing::expect(pick(library, all) == std::vector<int>({3, 4, 2, 1}),
                    "pinned first, then newest; the trash is not listed");
    Filter work;
    work.notebook = 2;
    testing::expect(pick(library, work) == std::vector<int>({3, 2}),
                    "a notebook includes its children");
    Filter plans;
    plans.notebook = 3;
    testing::expect(pick(library, plans) == std::vector<int>({3}),
                    "a child notebook is its own view");
    Filter tag;
    tag.tag = "work";
    testing::expect(pick(library, tag) == std::vector<int>({3, 2}), "a tag filters");
    Filter pinned;
    pinned.pinned_only = true;
    testing::expect(pick(library, pinned) == std::vector<int>({3}), "pinned only");
    Filter trash;
    trash.trashed = true;
    testing::expect(pick(library, trash) == std::vector<int>({5}), "the trash view");
    Filter title;
    title.sort = Sort::Title;
    testing::expect(pick(library, title) == std::vector<int>({3, 1, 2, 4}),
                    "sort by title ignores case, pinned stays first");
    Filter created;
    created.sort = Sort::Created;
    testing::expect(pick(library, created).front() == 3, "pinned first in every sort");

    testing::expect(notebook_path(library, 3) == "Work / Plans" &&
                        notebook_path(library, 99).empty(),
                    "a nested notebook has a path");
    testing::expect(depth_of(library, 3) == 1 && depth_of(library, 2) == 0, "depth in the tree");
    testing::expect(next_entry_id(library) == 6 && next_notebook_id(library) == 5, "ids count up");
    testing::expect(parse_sort("title") == Sort::Title && parse_sort("x") == Sort::Updated &&
                        sort_name(Sort::Created) == "created",
                    "sort names round trip");
}

void test_search_order() {
    Library library = sample();
    library.entries[3].body = "the Alpha of the body";
    // Delta has the word in its body only; Alpha has it in its title, so Alpha comes first.
    testing::expect(search_entries(library, "alpha") == std::vector<int>({1, 4}),
                    "title matches first");
    testing::expect(search_entries(library, "WORK") == std::vector<int>({2, 3}),
                    "tags are searched too, newest first");
    testing::expect(search_entries(library, "epsilon").empty(), "the trash is not searched");
    testing::expect(search_entries(library, "").empty(), "an empty query matches nothing");
}

void test_markdown() {
    const auto runs = parse_markdown("# Title\n- one **bold** two\nplain **open");
    const std::vector<Run> expected{{1, "Title"}, {6, ""},     {4, ""}, {0, "one "},
                                    {5, "bold"},  {0, " two"}, {6, ""}, {0, "plain **open"}};
    testing::expect(runs == expected, "headings, bullets, bold and an unmatched ** stay literal");
    testing::expect(parse_markdown("## H2\r\n### H3").size() == 3, "CRLF and ### headings");
    testing::expect(parse_markdown("").empty() || parse_markdown("").front().text.empty(),
                    "empty text is fine");
    const auto two = parse_markdown("**a****b**");
    testing::expect(two.size() == 2 && two[0].kind == 5 && two[1].kind == 5, "adjacent bold runs");
}

void test_history() {
    History history;
    Snapshot s0{"", "", ""};
    Snapshot s1{"", "h", ""};
    Snapshot s2{"", "he", ""};
    history.record(s0, Field::Body, "h");
    history.record(s1, Field::Body, "he");
    testing::expect(history.can_undo() && !history.can_redo(), "edits are undoable");
    // Two keystrokes of one word are one undo step: undo goes back to the start of the run.
    const auto back = history.undo(s2);
    testing::expect(back && *back == s0 && history.can_redo(), "a typing run is one undo step");
    const auto forward = history.redo(s0);
    testing::expect(forward && *forward == s2, "redo returns to the end of the run");

    // A space ends the word; the next word is a step of its own.
    History words;
    words.record(Snapshot{"", "", ""}, Field::Body, "hi ");
    words.record(Snapshot{"", "hi ", ""}, Field::Body, "hi t");
    testing::expect(words.undo(Snapshot{"", "hi t", ""})->body == "hi ",
                    "a new word is a new step");
    // Another field is a new step too; a new edit clears the redo stack.
    History fields;
    fields.record(Snapshot{"a", "", ""}, Field::Title, "ab");
    fields.record(Snapshot{"ab", "", ""}, Field::Body, "x");
    (void)fields.undo(Snapshot{"ab", "x", ""});
    fields.record(Snapshot{"ab", "", ""}, Field::Tags, "t");
    testing::expect(!fields.can_redo(), "a new edit clears redo");
    History empty;
    testing::expect(!empty.undo({}) && !empty.redo({}), "nothing to undo on a fresh history");
    History bounded;
    for (std::size_t i = 0; i < History::kLimit + 50; ++i) {
        bounded.record(Snapshot{std::to_string(i), "", ""}, i % 2 == 0 ? Field::Title : Field::Body,
                       "x ");
    }
    std::size_t steps = 0;
    while (bounded.undo({})) {
        ++steps;
    }
    testing::expect(steps == History::kLimit, "the history is bounded");
}

void test_transfer() {
    Library library = sample();
    library.entries[0].title = "Quote \" back\\slash\ttab";
    library.entries[0].body = "line one\nline two \xE2\x9C\x93 \xF0\x9F\x98\x80 \x01";
    const std::string json = library_to_json(library);
    const auto parsed = library_from_json(json);
    testing::expect(parsed.has_value() && *parsed == library, "a library survives its JSON form");
    testing::expect(library_to_json(*parsed) == json, "writing is deterministic");

    testing::expect(!library_from_json("not json").has_value(), "garbage is refused");
    testing::expect(!library_from_json("{\"format\":\"other\"}").has_value(),
                    "a foreign document is refused");
    testing::expect(
        !library_from_json("{\"format\":\"tessera-notes\",\"version\":3,\"notes\":[]}").has_value(),
        "a newer version is refused");
    testing::expect(
        !library_from_json("{\"format\":\"tessera-notes\",\"version\":2,\"notes\":[{\"id\":1}]}")
             .has_value(),
        "a note needs a title");
    testing::expect(!library_from_json(json.substr(0, json.size() / 2)).has_value(),
                    "a truncated document is refused");
    const auto escapes = library_from_json(
        "{\"format\":\"tessera-notes\",\"version\":2,\"future\":{\"x\":[1,2,{}]},\"notebooks\":[],"
        "\"notes\":[{\"id\":7,\"title\":\"\\u00e9\\ud83d\\ude00\",\"notebook\":99,\"tags\":[\"A\","
        "\"a\"]}]}");
    testing::expect(
        escapes.has_value() && escapes->entries[0].title == "\xC3\xA9\xF0\x9F\x98\x80" &&
            escapes->entries[0].notebook == kInbox && escapes->entries[0].tags == "a" &&
            escapes->notebooks.size() == 1,
        "escapes decode, unknown keys are ignored, a missing notebook falls back to the inbox");

    Library target;
    target.notebooks = {{1, "Inbox", 0}, {2, "Work", 0}};
    target.entries = {entry(1, "Mine", 2, "", "2026-11-01 10:00")};
    const ImportReport report =
        merge_library(target, *library_from_json(library_to_json(sample())));
    testing::expect(report.notes == 5 && report.notebooks == 2,
                    "an import adds notes and the missing notebooks");
    testing::expect(target.entries.size() == 6 && target.entries[1].id == 2,
                    "imported notes get new ids");
    testing::expect(target.notebooks.size() == 4, "notebooks are matched by name");
    const auto plans = std::find_if(target.notebooks.begin(), target.notebooks.end(),
                                    [](const Notebook& nb) { return nb.name == "Plans"; });
    testing::expect(plans != target.notebooks.end() && plans->parent == 2,
                    "a nested notebook keeps its parent");
    const ImportReport again = merge_library(target, sample());
    testing::expect(again.notebooks == 0 && again.notes == 5,
                    "importing twice duplicates notes, not notebooks");
}

void test_settings_format() {
    ServicePrefs settings;
    settings.default_notebook = 4;
    settings.sort = "title";
    settings.pinned_only = true;
    const auto parsed = parse_settings(format_settings(settings));
    testing::expect(parsed.has_value() && *parsed == settings, "settings survive the text format");
    testing::expect(!parse_settings("prefs-v2\nsort\tx\n").has_value(),
                    "a foreign header is rejected");
    const auto partial = parse_settings("settings-v1\nunknown\t1\n");
    testing::expect(partial.has_value() && partial->sort == "updated",
                    "missing keys keep their defaults, unknown keys are skipped");
    using Store = tessera::store::NotesUiStore;
    const gen::NotesUi ui{true, "vi", "l"};
    testing::expect(Store::persist_decode(Store::persist_encode(ui)) == ui,
                    "the store survives the generated persist codec");
}

void test_seed() {
    const Library small = seed_library(14);
    testing::expect(small.entries.size() == 14 && small.notebooks.size() == 6,
                    "the default seed size");
    testing::expect(small.entries.front().id == 14 && small.entries.back().id == 1,
                    "newest first, ids count down");
    std::set<int> ids;
    int pinned = 0;
    int trashed = 0;
    for (const Entry& e : small.entries) {
        ids.insert(e.id);
        pinned += e.pinned ? 1 : 0;
        trashed += e.trashed ? 1 : 0;
        testing::expect(find_notebook(small, e.notebook) != nullptr, "every note has a notebook");
    }
    testing::expect(ids.size() == 14 && pinned >= 2 && trashed == 1,
                    "ids are unique, some pinned, one in the trash");
    testing::expect(small.entries[0].updated > small.entries[1].updated, "dates descend");
    testing::expect(seed_library(14) == small, "the seed is deterministic");
    const Library big = seed_library(5000);
    testing::expect(big.entries.size() == 5000 && big.entries.front().id == 5000, "a large seed");
    testing::expect(big.entries.back().created != "" &&
                        big.entries[4999].updated < big.entries[0].updated,
                    "a large seed has dates all the way down");
    testing::expect(seed_library(0).entries.empty(), "a zero seed is empty");
    testing::expect(library_from_json(library_to_json(big)).has_value(),
                    "a large library round trips");
}

} // namespace

int main() {
    test_text_helpers();
    test_views();
    test_search_order();
    test_markdown();
    test_history();
    test_transfer();
    test_settings_format();
    test_seed();
    return testing::failures();
}
