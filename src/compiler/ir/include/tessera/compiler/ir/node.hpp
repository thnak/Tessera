// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/ir/expr.hpp"
#include "tessera/compiler/ir/source_span.hpp"
#include "tessera/compiler/ir/types.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::ir {

// docs/specs/ir-v1.md section 3 and 3.4: the closed list of node kinds.
enum class NodeKind : std::uint8_t {
    View,
    Text,
    Button,
    TextInput,
    TextArea,
    Image,
    Path,
    Scroll,
    Spacer,
    VirtualList,
    VirtualGrid,
    ErrorBoundary,
    // ADR-067 item 2: a static boundary node of the same shape as ErrorBoundary. It shows its
    // `fallback` subtree while a suspending read it covers has no data, and its one child subtree
    // otherwise; it owns no scene node and no layout box.
    Suspense,
    // ADR-081: the declarative overlay element. It owns no scene node where it is written: its one
    // child subtree is built into the host's overlay content root while the `open` prop is true.
    // The static options (layer, side, align, gap, focus, ...) are `props` literals, `anchor` is a
    // literal `ref::` id naming a component ref, and `events` may carry `onDismiss`.
    Overlay,
    CustomElement,
    Component,
    // A component's slot position (section 3.4): `{children}`, or a named or indexed slot when
    // `name` is set (ADR-131). Replaced by the caller's slot content.
    Slot,
    // ADR-126: a Stage is a box in the 2D tree that owns a retained 3D scene. Its `props` are the
    // catalog Stage props (alt, tiers, background) beside the usual box props, and its children are
    // `Stage3D` nodes only. It is additive: a module without one writes the bytes it wrote before.
    Stage,
    // ADR-126: one 3D element of the Stage catalog (src/stage/stage_elements.json). `element` names
    // the catalog id (`Mesh`, `BoxGeometry`, ...), `props` are its typed catalog props (a prop may
    // be a frame expression that reads the Stage clock), and its children are `Stage3D` nodes. It
    // is not a layout node and owns no 2D scene node.
    Stage3D,
    // ADR-133: the root of a multi-root component (`return <>...</>`). It is only ever a
    // component's root, owns no scene node and carries nothing but its children, the component's
    // roots, which an instance splices into the caller's parent where the instance is written. It
    // is additive: a module without one writes the bytes it wrote before.
    Fragment,
    // ADR-135: the declarative animated figure. It is a box root in the 2D tree (its size and
    // style are ordinary box props, like Stage) and its children are `FlowFigureItem` data nodes,
    // which the lowering compiles to the figure builder in `ui/figure/`. It is additive: a module
    // without one writes the bytes it wrote before.
    FlowFigure,
    // ADR-135: one data item of a `FlowFigure` (node, edge, task, cue or emphasis). `element`
    // names the item kind, `props` are its literals, and it owns no scene node, layout box or
    // paint of its own; the figure painter draws every item through the compiled figure.
    FlowFigureItem,
    // P18 (docs/design/canvas-seam.md section 5): a leaf box in the 2D tree whose painting is
    // owned by an embedding library through a registered canvas::CanvasSurface. It is a plain
    // View-shaped scene node for layout and input (the View event set), paints nothing by
    // itself, and takes exactly one prop (`label`, the accessible name). Declared last so the
    // existing enumerators keep their numeric values (the traits table and any persisted
    // ordinal are unaffected); a module without a Canvas writes the bytes it wrote before.
    Canvas,
    // Issue #1793 (docs/specs/media-components-v1.md): the media components. `media_sources`
    // carries the ordered source list lowered from `src`/`<source>`; `Video` draws a surface and
    // optional poster/chrome, `AudioPlayer` draws chrome only. Added last like Canvas so existing
    // enumerators keep their numeric values.
    Video,
    AudioPlayer,
    // Issue #1615 (docs/specs/components/Markdown.md): the runtime Markdown renderer. It is a leaf
    // box whose `source` prop is parsed once per distinct value and rendered into generated scene
    // children by the MarkdownBinding; added last like Canvas/Video so existing enumerators keep
    // their numeric values.
    Markdown,
    // ADR-140 section 3.1/3.2 (#1797): an expression child whose value is evaluated at run time
    // (`{render()}`): a JSX element value is built in place, a scalar becomes a Text node, and
    // null/false renders nothing. Added last like the other additive kinds; interpreted tier only.
    Dynamic,
    // Issue #1323 (docs/specs/components/Lottie.md): a Lottie animation, played by the
    // LottieBinding. A leaf box; added last like the other additive kinds.
    Lottie,
};

std::string_view node_kind_name(NodeKind kind);

// The loop is stored on the node it repeats (section 5); that node is the template.
struct Loop {
    std::string item;
    std::string index; // empty when the source has no index parameter
    ExprPtr source;
    // ADR-087 amendment 1: empty (realize every row), "auto" (window above the run-time threshold)
    // or "on" (window at any size). Decided by the compiler; codegen only follows it.
    std::string windowing = {};
};

// ADR-139 / element-transitions-v1 section 3.2: how a presence-controlled node (one that carries
// a `condition` or `loop`) enters and leaves. `layout` is what an exiting node does to layout
// (`keep` keeps its box, `pop` leaves the flow); `initial` suppresses `:entering` for nodes
// already present when the presence first mounts; `wait` is `mode="wait"` (visual wait, optional
// and written only when true so the sync form keeps the `{layout, initial}` shape).
enum class PresenceLayout : std::uint8_t { Keep, Pop };

struct Presence {
    PresenceLayout layout = PresenceLayout::Keep;
    bool initial = false;
    bool wait = false;
};

struct Node {
    // Out of line (ir.cpp, issue #1893): recursive destruction over children, previously emitted as
    // a weak definition in every unit that owns a Node. Move stays defaulted; copy is deleted.
    Node() = default;
    ~Node();
    Node(Node&&) = default;
    Node& operator=(Node&&) = default;

    NodeKind kind = NodeKind::View;
    std::string id;
    std::string ui_id;
    std::string automation_id; // empty when absent
    SourceSpan source;
    std::string element;   // CustomElement
    std::string component; // Component
    // ADR-140 section 3.2 (#1797): a dynamic component tag (`<C/>`). When set, `component` is empty
    // and `component_expr` evaluates to a component function value (a component reference,
    // closure or HOC result). Interpreted tier only.
    ExprPtr component_expr;
    // ADR-140 section 3.1/3.2 (#1797): a dynamic child expression (`{render()}`), evaluated to an
    // element, a scalar or nothing. Interpreted tier only.
    ExprPtr dynamic_expr;
    // ADR-140 section 3.2 (#1797): `{...props}` on a dynamic component, whose record fields are
    // merged into the callee's props at build time.
    std::vector<ExprPtr> spread_props;
    // Component with a `condition`: when its branch is built (ADR-087 slice 6). Empty is the
    // default, on its first show; "eager" builds it with its owner, "idle" builds it when the scene
    // is quiet.
    std::string mount;
    // Component: the tag names a `lazy(() => import(...))` binding (ADR-121). `lazy` is a
    // commitment to build late: codegen reports TESSERA_LAZY_INELIGIBLE when the instance cannot
    // be.
    bool lazy = false;
    ExprPtr key; // a literal, or an expression on a node with `loop`
    std::map<std::string, ExprPtr> props;
    std::map<std::string, ExprPtr> style;
    std::map<std::string, std::string> events; // event name -> bind:: or handler:: id
    ExprPtr text;
    // ADR-066 item 5 (issue #802): a `<Ctx.Provider value={...}>` element. The name is the
    // module-scope context const the tag spells (`ThemeContext`); the value is the provider's
    // expression, a pure function of its component's props and state, which the generated base
    // evaluates and pushes to every consumer instance below it. Both stay empty on every other
    // node.
    std::string provider;
    ExprPtr provider_value;
    // ADR-131 (docs/specs/ir-v1-slots.md). On a `Slot`: the `element` or `list<element>` prop it
    // places, empty for the `children` slot. On a child of a `Component` node: the named slot of
    // the callee it fills, empty for `children` content. `slot_index` is the entry an indexed
    // `Slot` shows (an `int` expression). All stay empty on every other node, so a module without
    // named slots writes the bytes it wrote before.
    std::string name;
    std::string slot;
    ExprPtr slot_index;
    std::vector<Node> children;
    ExprPtr condition;
    std::optional<Loop> loop;
    // ADR-139 (element-transitions-v1 section 3.2): present only on a child of `AnimatePresence`
    // that carries a `condition` or `loop`; additive, so `irVersion` stays `1`.
    std::optional<Presence> presence;
    std::unique_ptr<Node> fallback; // ErrorBoundary, Suspense
    // VirtualList/VirtualGrid: the static item template. It carries the `loop` (item/index names
    // and the item data source) and the item `key`, but is realized lazily, not repeated eagerly
    // (section 3.5).
    std::unique_ptr<Node> item_template;
    // A structured responsive source list (ADR-092, #1299): an `Image` whose `<picture>` rewrite
    // produced priority groups. Each group is the first-match priority (HTML `<source>` order, the
    // `<img>` last); the whole list lowers to one `paint::ResponseSources`. Absent (empty) for a
    // plain `src`/`srcSet` node, so a module without `<picture>` writes the bytes it wrote before.
    std::vector<ImageSourceGroup> image_sources;
    // Issue #1793: the declared media source list of a `Video`/`AudioPlayer` node (`sources` in
    // docs/specs/media-components-v1.md section 3). Absent (empty) for every other node.
    std::vector<MediaSourceDecl> media_sources;
    // Derived by `annotate_secrets` (secret_state.hpp), never serialized: the node shows a secret,
    // so a tree dump masks its text.
    mutable bool secret_text = false;
};

} // namespace tessera::compiler::ir
