// SPDX-License-Identifier: MIT

// The layout gallery page: AppBar, Layout, TwoPane, Grid, Center, Resizable, ScrollableArea, OverflowList,
// the joined ButtonGroup, the Item rows and the selection marks (Indicator, CircleCheckIndicator). TwoPane
// stacks its panes here and splits them on a separating hinge (`--device fold`).

import { useState } from "tessera";
import { AppBar } from "./AppBar";
import { Badge } from "./Badge";
import { Button } from "./Button";
import { ButtonGroup } from "./ButtonGroup";
import { Center } from "./Center";
import { CircleCheckIndicator } from "./CircleCheckIndicator";
import { Grid } from "./Grid";
import { IconButton } from "./IconButton";
import { Indicator } from "./Indicator";
import { Item } from "./Item";
import { Layout } from "./Layout";
import { OverflowList } from "./OverflowList";
import { Resizable } from "./Resizable";
import { ScrollableArea } from "./ScrollableArea";
import { ToggleButton } from "./ToggleButton";
import { TwoPane } from "./TwoPane";

export function LayoutPage() {
  const [item, setItem] = useState<int>(1);
  const [presses, setPresses] = useState<int>(0);
  const [backs, setBacks] = useState<int>(0);
  const [width, setWidth] = useState<int>(160);
  return (
    <View className="g-page">
      <Text className="g-title">AppBar, Layout</Text>
      <AppBar label="Project" title="Project" showBack={true} onBack={() => setBacks(backs + 1)}>
        <IconButton label="Search" icon="tabler:search" onPress={() => setPresses(presses + 1)} />
        <IconButton label="Delete" icon="tabler:trash" onPress={() => setPresses(presses + 1)} />
      </AppBar>
      <View className="g-frame g-frame-tall">
        <Layout
          headerLabel="Report"
          panelLabel="Outline"
          contentLabel="Report body"
          footerLabel="Status"
          panelSize={120}
          header={<Text>Header</Text>}
          panel={<Text>Panel</Text>}
          footer={<Text>Footer</Text>}
        >
          <Text>The content area grows and scrolls on its own.</Text>
        </Layout>
      </View>
      <Text className="g-title">Grid, Center, TwoPane</Text>
      <Grid columns={3} gap="sm">
        <View className="g-cell"><Text>1</Text></View>
        <View className="g-cell"><Text>2</Text></View>
        <View className="g-cell"><Text>3</Text></View>
        <View className="g-cell"><Text>4</Text></View>
      </Grid>
      <View className="g-columns">
        <View className="g-frame"><Center><Text>Both axes</Text></Center></View>
        <View className="g-frame"><Center axis="horizontal"><Text>Horizontal</Text></Center></View>
        <View className="g-frame"><Center axis="vertical"><Text>Vertical</Text></Center></View>
      </View>
      <View className="g-frame g-bleed">
        <TwoPane first={<Text>First pane</Text>} second={<Text>Second pane</Text>} />
      </View>
      <Text className="g-title">Resizable, ScrollableArea</Text>
      <View className="g-columns">
        <View className="g-frame">
          <Resizable
            label="Panel width"
            size={160}
            min={80}
            max={220}
            onResize={(w: int) => setWidth(w)}
          >
            <Text>Drag the edge</Text>
            <Text className="g-note">{width} px</Text>
          </Resizable>
        </View>
        <View className="g-frame">
          <ScrollableArea>
            <Text>Line one</Text>
            <Text>Line two</Text>
            <Text>Line three</Text>
            <Text>Line four</Text>
            <Text>Line five</Text>
            <Text>Line six</Text>
          </ScrollableArea>
        </View>
      </View>
      <Text className="g-title">OverflowList, ButtonGroup</Text>
      <View className="g-narrow">
        <OverflowList label="Labels" total={6}>
          <Badge label="Design" />
          <Badge label="Runtime" />
          <Badge label="Compiler" />
          <Badge label="Rendering" />
          <Badge label="Input" />
          <Badge label="Docs" />
        </OverflowList>
      </View>
      <View className="g-row">
        <ButtonGroup label="History">
          <Button label="Undo" variant="secondary" onPress={() => setPresses(presses + 1)}>
            <Text>Undo</Text>
          </Button>
          <Button label="Redo" variant="secondary" onPress={() => setPresses(presses + 1)}>
            <Text>Redo</Text>
          </Button>
          <ToggleButton
            label="Pin"
            defaultPressed={true}
            onChange={(on: bool) => setPresses(presses + 1)}
          >
            <Text>Pin</Text>
          </ToggleButton>
        </ButtonGroup>
        <Text className="g-note">Pressed {presses}, back {backs}</Text>
      </View>
      <Text className="g-title">Item, Indicator, CircleCheckIndicator</Text>
      <View role="listbox" aria-label="Views" className="g-stack">
        <Item label="Inbox" as="option" selected={item === 1} onSelect={() => setItem(1)}>
          <Text>Inbox</Text>
        </Item>
        <Item label="Drafts" as="option" selected={item === 2} onSelect={() => setItem(2)}>
          <Text>Drafts</Text>
        </Item>
        <Item label="Archive" as="option" disabled={true} onSelect={() => setItem(3)}>
          <Text>Archive</Text>
        </Item>
      </View>
      <View className="g-row">
        <View className="g-mark-box"><Indicator shape="check" on={true} /></View>
        <View className="g-mark-box"><Indicator shape="dot" on={true} /></View>
        <View className="g-mark-box"><Indicator shape="dash" on={true} /></View>
        <CircleCheckIndicator checked={true} label="Done" />
        <CircleCheckIndicator label="To do" />
        <CircleCheckIndicator checked={true} size="sm" />
      </View>
    </View>
  );
}
