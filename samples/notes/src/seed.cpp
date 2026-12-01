// SPDX-License-Identifier: MIT

#include "seed.hpp"

#include <array>
#include <cstdio>
#include <string>

namespace notes {
namespace {

// 2026-11-29 09:12 minus `minutes`, as the "YYYY-MM-DD HH:MM" label a saved note carries.
std::string stamp(long minutes_back) {
    constexpr std::array<int, 12> kDays{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    long total = 9 * 60 + 12 - minutes_back;
    long days = 0;
    while (total < 0) {
        total += 24 * 60;
        ++days;
    }
    int year = 2026;
    int month = 11;
    int day = 29;
    for (; days > 0; --days) {
        if (--day == 0) {
            if (--month == 0) {
                month = 12;
                --year;
            }
            day = kDays[static_cast<std::size_t>(month - 1)];
        }
    }
    char text[64];
    std::snprintf(text, sizeof text, "%04d-%02d-%02d %02d:%02d", year, month, day,
                  static_cast<int>(total / 60), static_cast<int>(total % 60));
    return text;
}

constexpr std::array<const char*, 12> kTopics{"Budget",  "Roadmap", "Garden",  "Trip",
                                              "Recipe",  "Reading", "Meeting", "Workout",
                                              "Project", "Review",  "Plan",    "Draft"};
constexpr std::array<const char*, 8> kKinds{"notes", "ideas",   "checklist", "summary",
                                            "list",  "outline", "log",       "questions"};
constexpr std::array<const char*, 7> kTags{"work",    "home",   "idea",  "todo",
                                           "reading", "travel", "recipe"};

} // namespace

Library seed_library(int count) {
    Library library;
    library.notebooks = {{1, "Inbox", 0},    {2, "Work", 0},    {3, "Plans", 2},
                         {4, "Personal", 0}, {5, "Recipes", 4}, {6, "Ideas", 0}};
    struct Hand {
        const char* title;
        const char* body;
        int notebook;
        const char* tags;
        bool pinned;
    };
    static constexpr Hand kHand[] = {
        {"Groceries", "# Shopping\n- Oranges\n- Rice\n- **Green tea**\nCheck the pantry first.", 4,
         "home,todo", true},
        {"Release checklist",
         "## Before the tag\n- Update the changelog\n- Run the **full** test suite\n- Announce it",
         3, "work,todo", true},
        {"Ideas", "A notes app that opens instantly.\nIt should work **offline** and sync later.",
         6, "idea", false},
        {"Pasta night", "### Sauce\n- Tomatoes\n- Basil\n- Garlic\nSimmer for **20 minutes**.", 5,
         "recipe,home", false},
        {"Reading list", "- The Pragmatic Programmer\n- Designing Data-Intensive Applications", 1,
         "reading", false},
    };
    for (int i = 0; i < count; ++i) {
        Entry entry;
        entry.id = count - i;
        const long back = static_cast<long>(i) * 97;
        entry.updated = stamp(back);
        entry.created = stamp(back + 180 + (i % 7) * 60);
        if (i < static_cast<int>(std::size(kHand))) {
            const Hand& hand = kHand[i];
            entry.title = hand.title;
            entry.body = hand.body;
            entry.notebook = hand.notebook;
            entry.tags = hand.tags;
            entry.pinned = hand.pinned;
        } else {
            const std::string topic = kTopics[static_cast<std::size_t>(i) % kTopics.size()];
            const std::string kind = kKinds[static_cast<std::size_t>(i / 3) % kKinds.size()];
            entry.title = topic + " " + kind + " " + std::to_string(i);
            entry.body = "# " + topic + "\n- first point of note " + std::to_string(i) +
                         "\n- a **second** point\nTrailing words " +
                         kTags[static_cast<std::size_t>(i) % kTags.size()];
            entry.notebook = 1 + i % 6;
            entry.tags = std::string(kTags[static_cast<std::size_t>(i) % kTags.size()]) + "," +
                         kTags[static_cast<std::size_t>(i * 3 + 1) % kTags.size()];
            entry.pinned = i % 9 == 0;
        }
        entry.tags = normalize_tags(entry.tags);
        entry.trashed = i >= 8 && i % 13 == 0;
        library.entries.push_back(std::move(entry));
    }
    return library;
}

} // namespace notes
