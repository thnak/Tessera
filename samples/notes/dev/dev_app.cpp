// SPDX-License-Identifier: MIT
//
// The development binary of Notes (`notes_dev`, docs/guides/dev-tool.md): the composition root of
// the app (src/app_root.hpp) under the TSX interpreter, so ui/*.tsx and ui/*.css edits apply
// without a C++ rebuild. It shows the seeded demo library and writes nothing to disk. It is not
// part of the `notes` binary.

#include "tessera/dev/app.hpp"

#include "app_files.hpp"
#include "app_root.hpp"
#include "seed.hpp"

#include <utility>

namespace {

constexpr int kSeedNotes = 14;

class NotesDev final : public tessera::dev::App {
  public:
    explicit NotesDev(std::unique_ptr<notes::AppRoot> root) : root_(std::move(root)) {}

    tessera::appfw::ServiceContext& services() override { return root_->services(); }
    tessera::dev::AppStyle style() override {
        tessera::dev::AppStyle style;
        for (const std::string& sheet : notes::stylesheet_paths()) {
            style.stylesheets.emplace_back(sheet);
        }
        style.theme_asset = "packages/tessera-ui/themes/instrument.theme.json";
        return style;
    }
    // As main.cpp: the store's dark flag is the theme.
    std::string theme_id() override {
        return root_->ui().state().get().dark ? "instrument-dark" : "instrument-light";
    }
    void commit() override { (void)root_->nav().commit(); }
    // The members of the developer classes (src/NoteEditor.cpp, src/NotesNav.cpp, src/App.cpp).
    bool native(const tessera::dev::NativeEvent& event) override {
        notes::NotesService& service = root_->notes();
        const std::string value(event.value);
        if (event.binding == "title_changed") {
            service.edit_title(value);
        } else if (event.binding == "body_changed") {
            service.edit_body(value);
        } else if (event.binding == "tags_changed") {
            service.edit_tags(value);
        } else if (event.binding == "name_changed") {
            service.name_changed(value);
        } else if (event.binding == "search_changed") {
            service.search(value);
        } else {
            return false;
        }
        return true;
    }

  private:
    std::unique_ptr<notes::AppRoot> root_;
};

} // namespace

std::unique_ptr<tessera::dev::App> tessera::dev::make_app(const AppContext& context,
                                                          std::string& error) {
    notes::AppRootConfig config;
    config.now = notes::now_label;
    auto root = notes::AppRoot::create(context.scheduler, config);
    if (!root) {
        error = root.error();
        return nullptr;
    }
    (*root)->notes().load(notes::seed_library(kSeedNotes));
    (*root)->router().push("/notebook/0");
    return std::make_unique<NotesDev>(std::move(*root));
}
