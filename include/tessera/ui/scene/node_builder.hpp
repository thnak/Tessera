// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/node.hpp"

#include <initializer_list>
#include <memory>
#include <string_view>
#include <utility>

// PROTOTYPE for ADR-094 (Proposed): a fluent, move-only builder that assembles a retained
// `ui::Node` subtree by calling the same public setters generated code calls. It owns no state of
// its own beyond the node under construction, so there is no second render path and no hidden
// allocation beyond the `Node` allocations a hand-written tree already makes.
//
//   auto root = build::el("View", 1)
//                   .class_name("card")
//                   .child(build::el("Button", 2).role("button").focusable())
//                   .build();
//
// Every method is rvalue-qualified so a half-built element cannot be reused after it is moved into
// its parent.
namespace tessera::ui::build {

class El {
public:
    El(std::string_view kind, NodeId id)
        : node_(std::make_unique<Node>(id)) {
        node_->set_element_kind(kind);
    }

    El&& id(std::string_view element_id) && {
        node_->set_element_id(element_id);
        return std::move(*this);
    }
    El&& class_name(std::string_view names) && {
        node_->set_class_name(names);
        return std::move(*this);
    }
    El&& class_name(style::ClassList list) && {
        node_->set_class_name(list);
        return std::move(*this);
    }
    El&& part(std::string_view name) && {
        node_->set_part(name);
        return std::move(*this);
    }
    El&& role(std::string_view value) && {
        node_->set_role(value);
        return std::move(*this);
    }
    El&& aria(std::string_view name, std::string_view value) && {
        node_->set_aria(name, value);
        return std::move(*this);
    }
    // Text-as-input inline style: the name and value are CSS text, stored borrowed on the node.
    El&& style(std::string_view name, std::string_view value) && {
        node_->set_inline_style_text(name, value);
        return std::move(*this);
    }
    El&& focusable(bool value = true) && {
        node_->set_focusable(value);
        return std::move(*this);
    }
    El&& tab_index(int value) && {
        node_->set_tab_index(value);
        return std::move(*this);
    }
    El&& child(El&& c) && {
        node_->add_child(std::move(c).build());
        return std::move(*this);
    }
    El&& children(std::initializer_list<El*> list) && {
        for (El* c : list) {
            node_->add_child(std::move(*c).build());
        }
        return std::move(*this);
    }

    [[nodiscard]] std::unique_ptr<Node> build() && {
        return std::move(node_);
    }

private:
    std::unique_ptr<Node> node_;
};

[[nodiscard]] inline El el(std::string_view kind, NodeId id) {
    return El(kind, id);
}

} // namespace tessera::ui::build
