// SPDX-License-Identifier: MIT
//
// The role types of a yoga::Node (third_party/yoga/yoga/node/role, style/role; patch 16): every
// role fits one cache line (the repo gate), and every field of every role round-trips through the
// node's public accessors, so the placement of a role (inline members, or the hot/cold groups of
// the arena) can change without changing what a node answers. A reset forgets the results but not
// the scratch.

#include "tessera/testing/err_stream.hpp"

#include <tessera/detail/cache_line.hpp>

#include <cstdint>

#include <yoga/Yoga.h>
#include <yoga/node/Node.h>

namespace {

using namespace facebook::yoga;

TESSERA_CACHE_LINE_GROUP(NodeTreeLinks);
TESSERA_CACHE_LINE_GROUP(NodeDirtyState);
TESSERA_CACHE_LINE_GROUP(NodeContext);
TESSERA_CACHE_LINE_GROUP(NodeCallbacks);
TESSERA_CACHE_LINE_GROUP(NodeResolvedSize);
TESSERA_CACHE_LINE_GROUP(NodeFlexState);
TESSERA_CACHE_LINE_GROUP(NodeLayoutResult);
TESSERA_CACHE_LINE_GROUP(NodeLayoutBox);
TESSERA_CACHE_LINE_GROUP(NodeMeasureCache);
TESSERA_CACHE_LINE_GROUP(NodeMeasureStamp);
TESSERA_CACHE_LINE_GROUP(NodeMeasureOverflow);
TESSERA_CACHE_LINE_GROUP(NodeStyleFlex);
TESSERA_CACHE_LINE_GROUP(NodeStyleSize);
TESSERA_CACHE_LINE_GROUP(NodeStyleBox);
TESSERA_CACHE_LINE_GROUP(NodeStyleInsets);
TESSERA_CACHE_LINE_GROUP(StyleValuePool);

bool g_ok = true;

void expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "yoga_node_roles: " << message << "\n";
        g_ok = false;
    }
}

YGSize measure_stub(YGNodeConstRef, float, YGMeasureMode, float, YGMeasureMode) {
    return {1.0f, 2.0f};
}
float baseline_stub(YGNodeConstRef, float, float) {
    return 3.0f;
}
int g_dirtied = 0;
void dirtied_stub(YGNodeConstRef) {
    ++g_dirtied;
}

void tree_links_and_context() {
    Node* parent = resolveRef(YGNodeNew());
    Node* a = resolveRef(YGNodeNew());
    Node* b = resolveRef(YGNodeNew());
    YGNodeInsertChild(parent, a, 0);
    YGNodeInsertChild(parent, b, 1);
    expect(a->getOwner() == parent && b->getOwner() == parent, "links: owner");
    expect(parent->getChildCount() == 2 && parent->getChild(1) == b, "links: children");
    YGNodeRemoveChild(parent, a);
    expect(parent->getChildCount() == 1 && parent->getChild(0) == b, "links: remove");

    int token = 0;
    parent->setContext(&token);
    expect(parent->getContext() == &token, "context: pointer");
    parent->setNodeType(NodeType::Text);
    expect(parent->getNodeType() == NodeType::Text, "context: node type");
    expect(parent->getConfig() == &Config::getDefault(), "context: config");
    YGNodeStyleSetDisplay(b, YGDisplayContents);
    YGNodeStyleSetDisplay(a, YGDisplayContents);
    YGNodeInsertChild(parent, a, 0);
    expect(parent->getContentsChildrenCount() == 2, "context: display:contents count");
    YGNodeRemoveChild(parent, a);
    expect(parent->getContentsChildrenCount() == 1, "context: count follows remove");
    YGNodeRemoveChild(parent, b);
    YGNodeFree(a);
    YGNodeFree(b);
    YGNodeFree(parent);
}

void callbacks() {
    Node* node = resolveRef(YGNodeNew());
    expect(!node->hasMeasureFunc() && !node->hasBaselineFunc() && node->getDirtiedFunc() == nullptr,
           "callbacks: none by default");
    node->setMeasureFunc(measure_stub);
    node->setBaselineFunc(baseline_stub);
    node->setDirtiedFunc(dirtied_stub);
    expect(node->hasMeasureFunc() && node->hasBaselineFunc(), "callbacks: set");
    expect(node->getDirtiedFunc() == dirtied_stub, "callbacks: dirtied");
    expect(node->baseline(1.0f, 1.0f) == 3.0f, "callbacks: baseline called");
    node->setDirty(false);
    g_dirtied = 0;
    node->setDirty(true);
    expect(g_dirtied == 1, "callbacks: dirtied fires on the false to true edge only");
    node->setDirty(true);
    expect(g_dirtied == 1, "callbacks: no second dirtied");
    YGNodeFree(node);
}

void dirty_state() {
    Node* node = resolveRef(YGNodeNew());
    expect(node->isDirty() && node->getHasNewLayout() && node->descendantTouched() &&
               node->styleChanged() && node->childListChanged() && !node->sawInexactCall() &&
               !node->noAbsoluteBelow() && !node->alwaysFormsContainingBlock() &&
               !node->isReferenceBaseline(),
           "dirty: defaults");
    node->setDirty(false);
    expect(!node->isDirty() && !node->styleChanged() && !node->childListChanged(),
           "dirty: clean clears the reasons");
    node->setNoAbsoluteBelow(true);
    node->setSawInexactCall(true);
    node->setAlwaysFormsContainingBlock(true);
    node->setIsReferenceBaseline(true);
    node->setHasNewLayout(false);
    node->clearDescendantTouched();
    expect(node->noAbsoluteBelow() && node->sawInexactCall() &&
               node->alwaysFormsContainingBlock() && node->isReferenceBaseline() &&
               !node->getHasNewLayout() && !node->descendantTouched(),
           "dirty: every flag round-trips and none disturbs another");
    node->markChildListChangedAndPropagate();
    expect(node->isDirty() && node->childListChanged() && !node->styleChanged() &&
               !node->noAbsoluteBelow(),
           "dirty: a child-list mark sets only its own reason and drops noAbsoluteBelow");
    node->setDirty(false);
    node->markDirtyAndPropagate();
    expect(node->styleChanged() && !node->childListChanged(), "dirty: a style mark");
    YGNodeFree(node);
}

void layout_roles() {
    Node* node = resolveRef(YGNodeNew());
    auto layout = node->getLayout();
    node->setLayoutDimension(11.0f, Dimension::Width);
    node->setLayoutDimension(12.0f, Dimension::Height);
    node->setLayoutPosition(1.0f, PhysicalEdge::Left);
    node->setLayoutPosition(2.0f, PhysicalEdge::Top);
    node->setLayoutPosition(3.0f, PhysicalEdge::Right);
    node->setLayoutPosition(4.0f, PhysicalEdge::Bottom);
    node->setLayoutMeasuredDimension(21.0f, Dimension::Width);
    node->setLayoutMeasuredDimension(22.0f, Dimension::Height);
    for (int e = 0; e < 4; ++e) {
        const auto edge = static_cast<PhysicalEdge>(e);
        node->setLayoutMargin(30.0f + static_cast<float>(e), edge);
        node->setLayoutBorder(40.0f + static_cast<float>(e), edge);
        node->setLayoutPadding(50.0f + static_cast<float>(e), edge);
    }
    node->setLayoutDirection(Direction::RTL);
    node->setLayoutHadOverflow(true);
    node->setLayoutComputedFlexBasis(FloatOptional{7.0f});
    node->setLayoutComputedFlexBasisGeneration(9);
    node->setLineIndex(5);
    layout.setGenerationCount(13);
    layout.setConfigVersion(14);
    layout.setLastOwnerDirection(Direction::LTR);
    layout.setNextCachedMeasurementsIndex(3);
    bool ok = layout.dimension(Dimension::Width) == 11.0f &&
              layout.dimension(Dimension::Height) == 12.0f &&
              layout.position(PhysicalEdge::Left) == 1.0f &&
              layout.position(PhysicalEdge::Top) == 2.0f &&
              layout.position(PhysicalEdge::Right) == 3.0f &&
              layout.position(PhysicalEdge::Bottom) == 4.0f;
    expect(ok, "layout result: dimensions and position");
    ok = layout.measuredDimension(Dimension::Width) == 21.0f &&
         layout.measuredDimension(Dimension::Height) == 22.0f &&
         layout.direction() == Direction::RTL && layout.hadOverflow();
    for (int e = 0; e < 4; ++e) {
        const auto edge = static_cast<PhysicalEdge>(e);
        ok = ok && layout.margin(edge) == 30.0f + static_cast<float>(e) &&
             layout.border(edge) == 40.0f + static_cast<float>(e) &&
             layout.padding(edge) == 50.0f + static_cast<float>(e);
    }
    expect(ok, "layout box: measured size, margin, border, padding, direction, overflow");
    expect(layout.computedFlexBasis() == FloatOptional{7.0f} &&
               layout.computedFlexBasisGeneration() == 9 && node->getLineIndex() == 5,
           "flex state");
    expect(layout.generationCount() == 13 && layout.configVersion() == 14 &&
               layout.lastOwnerDirection() == Direction::LTR &&
               layout.nextCachedMeasurementsIndex() == 3,
           "cache stamp");

    // Every slot of the cache: the inline ones, the lazy block, and the layout entry.
    for (uint32_t i = 0; i < LayoutResults::MaxCachedMeasurements; ++i) {
        auto& entry = layout.cachedMeasurementForWrite(i);
        entry.availableWidth = 100.0f + static_cast<float>(i);
        entry.computedHeight = 200.0f + static_cast<float>(i);
    }
    layout.cachedLayout().computedWidth = 77.0f;
    bool cache_ok = true;
    for (uint32_t i = 0; i < LayoutResults::MaxCachedMeasurements; ++i) {
        cache_ok = cache_ok &&
                   layout.cachedMeasurement(i).availableWidth == 100.0f + static_cast<float>(i) &&
                   layout.cachedMeasurement(i).computedHeight == 200.0f + static_cast<float>(i);
    }
    expect(cache_ok && layout.cachedLayout().computedWidth == 77.0f, "measure cache: every slot");

    // A clone carries every role (the arena compaction relies on it) and does not share the block.
    Node* clone = resolveRef(YGNodeClone(node));
    cache_ok = clone->getLayout().cachedMeasurement(15).availableWidth == 115.0f &&
               clone->getLayout().generationCount() == 13 && clone->getLineIndex() == 5 &&
               clone->getLayout().margin(PhysicalEdge::Bottom) == 33.0f;
    clone->getLayout().cachedMeasurementForWrite(15).availableWidth = 1.0f;
    expect(cache_ok && layout.cachedMeasurement(15).availableWidth == 115.0f,
           "clone: copies roles deeply");
    YGNodeFree(clone);

    node->setSawInexactCall(true);
    node->resetLayout();
    expect(layout.dimension(Dimension::Width) != 11.0f && layout.generationCount() == 0 &&
               layout.configVersion() == 0 && layout.nextCachedMeasurementsIndex() == 0 &&
               layout.computedFlexBasis().isUndefined() &&
               layout.cachedMeasurement(15).availableWidth != 115.0f && !node->sawInexactCall(),
           "reset: results, caches and the inexact mark are forgotten");
    expect(node->getLineIndex() == 5, "reset: the flex line index is scratch and stays");
    YGNodeFree(node);
}

void style_roles() {
    Node* node = resolveRef(YGNodeNew());
    YGNodeRef n = node;
    YGNodeStyleSetFlexDirection(n, YGFlexDirectionRow);
    YGNodeStyleSetJustifyContent(n, YGJustifyCenter);
    YGNodeStyleSetAlignItems(n, YGAlignCenter);
    YGNodeStyleSetAlignSelf(n, YGAlignFlexEnd);
    YGNodeStyleSetAlignContent(n, YGAlignSpaceBetween);
    YGNodeStyleSetFlexWrap(n, YGWrapWrap);
    YGNodeStyleSetPositionType(n, YGPositionTypeAbsolute);
    YGNodeStyleSetOverflow(n, YGOverflowScroll);
    YGNodeStyleSetDisplay(n, YGDisplayNone);
    YGNodeStyleSetBoxSizing(n, YGBoxSizingContentBox);
    YGNodeStyleSetFlex(n, 2.0f);
    YGNodeStyleSetFlexGrow(n, 3.0f);
    YGNodeStyleSetFlexShrink(n, 4.0f);
    YGNodeStyleSetFlexBasis(n, 5.0f);
    const Style& s = node->style();
    expect(s.flexDirection() == FlexDirection::Row && s.justifyContent() == Justify::Center &&
               s.alignItems() == Align::Center && s.alignSelf() == Align::FlexEnd &&
               s.alignContent() == Align::SpaceBetween && s.flexWrap() == Wrap::Wrap &&
               s.positionType() == PositionType::Absolute && s.overflow() == Overflow::Scroll &&
               s.display() == Display::None && s.boxSizing() == BoxSizing::ContentBox,
           "style flex: enums");
    expect(s.flex().unwrap() == 2.0f && s.flexGrow().unwrap() == 3.0f &&
               s.flexShrink().unwrap() == 4.0f && s.flexBasis().value().unwrap() == 5.0f,
           "style flex: handles");

    YGNodeStyleSetWidth(n, 10.0f);
    YGNodeStyleSetHeight(n, 20.5f); // a fractional value goes to the pool
    YGNodeStyleSetMinWidth(n, 1.0f);
    YGNodeStyleSetMinHeight(n, 2.0f);
    YGNodeStyleSetMaxWidth(n, 1.0f); // equal to min: the resolved size folds to it
    YGNodeStyleSetMaxHeight(n, 300.0f);
    YGNodeStyleSetAspectRatio(n, 1.5f);
    node->processDimensions();
    expect(s.dimension(Dimension::Width).value().unwrap() == 10.0f &&
               s.dimension(Dimension::Height).value().unwrap() == 20.5f &&
               s.minDimension(Dimension::Width).value().unwrap() == 1.0f &&
               s.maxDimension(Dimension::Height).value().unwrap() == 300.0f &&
               s.aspectRatio().unwrap() == 1.5f,
           "style size");
    expect(node->getProcessedDimension(Dimension::Width).value().unwrap() == 1.0f &&
               node->getProcessedDimension(Dimension::Height).value().unwrap() == 20.5f,
           "resolved size: min==max folds, otherwise the style");

    YGNodeStyleSetMargin(n, YGEdgeLeft, 1.0f);
    YGNodeStyleSetPadding(n, YGEdgeTop, 2.0f);
    YGNodeStyleSetBorder(n, YGEdgeRight, 3.0f);
    YGNodeStyleSetPosition(n, YGEdgeBottom, 4.0f);
    YGNodeStyleSetGap(n, YGGutterColumn, 5.0f);
    YGNodeStyleSetGap(n, YGGutterRow, 6.0f);
    expect(s.margin(Edge::Left).value().unwrap() == 1.0f &&
               s.padding(Edge::Top).value().unwrap() == 2.0f &&
               s.border(Edge::Right).value().unwrap() == 3.0f &&
               s.position(Edge::Bottom).value().unwrap() == 4.0f &&
               s.gap(Gutter::Column).value().unwrap() == 5.0f &&
               s.gap(Gutter::Row).value().unwrap() == 6.0f,
           "style box and insets");

    Node* copy = resolveRef(YGNodeNew());
    YGNodeCopyStyle(copy, n);
    expect(copy->style() == node->style(), "a copied style equals the original in every role");
    YGNodeStyleSetMargin(copy, YGEdgeLeft, 9.0f);
    expect(!(copy->style() == node->style()), "and a change in one role is seen by the comparison");
    YGNodeFree(copy);
    YGNodeFree(node);
}

} // namespace

int main() {
    tree_links_and_context();
    callbacks();
    dirty_state();
    layout_roles();
    style_roles();
    return g_ok ? 0 : 1;
}
