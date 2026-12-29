// SPDX-License-Identifier: MIT

// The data views gallery page: TreeTable (a controlled two-level tree and a long windowed one),
// PropertyGrid (two categories over library inputs) and Masonry (cards of different heights). The
// page holds the state; the components hold only a PropertyGroup's expansion. `--page data-views`;
// `gallery_data_views_runtime` runs it headless.

import { useState } from "tessera";
import { TreeTable } from "./TreeTable";
import { TreeTableRow } from "./TreeTableRow";
import { TreeTableLeaf } from "./TreeTableLeaf";
import { DataGridHeader } from "./DataGridHeader";
import { DataGridHeadCell } from "./DataGridHeadCell";
import { DataGridCell } from "./DataGridCell";
import { DataViewsTreeRow } from "./DataViewsTreeRow";
import { PropertyGrid } from "./PropertyGrid";
import { PropertyGroup } from "./PropertyGroup";
import { PropertyRow } from "./PropertyRow";
import { Switch } from "./Switch";
import { SegmentedControl } from "./SegmentedControl";
import { Masonry } from "./Masonry";
import { Card } from "./Card";

export function DataViewsPage() {
  const [src, setSrc] = useState<boolean>(true);
  const [ui, setUi] = useState<boolean>(false);
  const [docs, setDocs] = useState<boolean>(false);
  const [picked, setPicked] = useState<int>(0);
  const [opened, setOpened] = useState<int>(0);
  const [title, setTitle] = useState<string>("Toolbar");
  const [visible, setVisible] = useState<boolean>(true);
  const [align, setAlign] = useState<int>(1);
  const [entries, setEntries] = useState<int[]>([
    1,
    2,
    3,
    4,
    5,
    6,
    7,
    8,
    9,
    10,
    11,
    12,
    13,
    14,
    15,
    16,
    17,
    18,
    19,
    20,
    21,
    22,
    23,
    24,
    25,
    26,
    27,
    28,
    29,
    30,
    31,
    32,
    33,
    34,
    35,
    36,
    37,
    38,
    39,
    40,
  ]);
  return (
    <View className="g-page">
      <Text className="g-title">Data views</Text>
      <TreeTable label="Project files" total={8} columnCount={3}>
        <DataGridHeader>
          <DataGridHeadCell label="Name" width={260} />
          <DataGridHeadCell label="Kind" />
          <DataGridHeadCell label="Size" width={90} align="end" />
        </DataGridHeader>
        <View role="rowgroup" focusGroup="vertical" className="tdg-body">
          <TreeTableRow
            rowId={1}
            index={0}
            name="src"
            nameWidth={260}
            expanded={src}
            selected={picked === 1}
            onToggle={(k: int) => setSrc(!src)}
            onSelect={(k: int) => setPicked(k)}
            onActivate={(k: int) => setOpened(k)}
          >
            <DataGridCell><Text>Folder</Text></DataGridCell>
            <DataGridCell width={90} align="end"><Text>48 kB</Text></DataGridCell>
          </TreeTableRow>
          {src && (
            <TreeTableRow
              rowId={2}
              index={1}
              level={2}
              name="ui"
              nameWidth={260}
              expanded={ui}
              selected={picked === 2}
              onToggle={(k: int) => setUi(!ui)}
              onSelect={(k: int) => setPicked(k)}
              onActivate={(k: int) => setOpened(k)}
            >
              <DataGridCell><Text>Folder</Text></DataGridCell>
              <DataGridCell width={90} align="end"><Text>31 kB</Text></DataGridCell>
            </TreeTableRow>
          )}
          {src && ui && (
            <TreeTableLeaf
              rowId={3}
              index={2}
              level={3}
              name="view.cpp"
              nameWidth={260}
              selected={picked === 3}
              onSelect={(k: int) => setPicked(k)}
              onActivate={(k: int) => setOpened(k)}
            >
              <DataGridCell><Text>C++ source</Text></DataGridCell>
              <DataGridCell width={90} align="end"><Text>31 kB</Text></DataGridCell>
            </TreeTableLeaf>
          )}
          {src && (
            <TreeTableLeaf
              rowId={4}
              index={3}
              level={2}
              name="main.cpp"
              nameWidth={260}
              selected={picked === 4}
              onSelect={(k: int) => setPicked(k)}
              onActivate={(k: int) => setOpened(k)}
            >
              <DataGridCell><Text>C++ source</Text></DataGridCell>
              <DataGridCell width={90} align="end"><Text>17 kB</Text></DataGridCell>
            </TreeTableLeaf>
          )}
          <TreeTableRow
            rowId={5}
            index={4}
            name="docs"
            nameWidth={260}
            expanded={docs}
            selected={picked === 5}
            onToggle={(k: int) => setDocs(!docs)}
            onSelect={(k: int) => setPicked(k)}
            onActivate={(k: int) => setOpened(k)}
          >
            <DataGridCell><Text>Folder</Text></DataGridCell>
            <DataGridCell width={90} align="end"><Text>12 kB</Text></DataGridCell>
          </TreeTableRow>
          {docs && (
            <TreeTableLeaf
              rowId={6}
              index={5}
              level={2}
              name="index.md"
              nameWidth={260}
              selected={picked === 6}
              onSelect={(k: int) => setPicked(k)}
              onActivate={(k: int) => setOpened(k)}
            >
              <DataGridCell><Text>Markdown</Text></DataGridCell>
              <DataGridCell width={90} align="end"><Text>12 kB</Text></DataGridCell>
            </TreeTableLeaf>
          )}
          <TreeTableLeaf
            rowId={7}
            index={6}
            name="README.md"
            nameWidth={260}
            selected={picked === 7}
            onSelect={(k: int) => setPicked(k)}
            onActivate={(k: int) => setOpened(k)}
          >
            <DataGridCell><Text>Markdown</Text></DataGridCell>
            <DataGridCell width={90} align="end"><Text>3 kB</Text></DataGridCell>
          </TreeTableLeaf>
        </View>
      </TreeTable>
      <Text role="status" className="dvp-opened">{`Opened row ${opened}`}</Text>
      <TreeTable label="Build output" total={40} columnCount={2} density="compact">
        <DataGridHeader>
          <DataGridHeadCell label="Name" width={260} />
          <DataGridHeadCell label="Size" width={90} align="end" />
        </DataGridHeader>
        <VirtualList role="rowgroup" className="tdg-body dvp-virtual" itemSize={28}>
          {entries.map((id) => (
            <DataViewsTreeRow
              key={id}
              id={id}
              selected={picked === id + 100}
              onSelect={(k: int) => setPicked(k + 100)}
            />
          ))}
        </VirtualList>
      </TreeTable>
      <PropertyGrid label="Inspector">
        <PropertyGroup label="General">
          <PropertyRow
            name="Title"
            description="Shown in the window"
            modified={title !== "Toolbar"}
            onReset={() => setTitle("Toolbar")}
          >
            <TextInput
              className="tpgr-input"
              aria-label="Title"
              value={title}
              onChange={(e: TextChangeEvent) => setTitle(e.value)}
            />
          </PropertyRow>
          <PropertyRow name="Visible" modified={!visible} onReset={() => setVisible(true)}>
            <Switch
              label="Visible"
              controlled={true}
              checked={visible}
              onChange={(v: bool) => setVisible(v)}
            ></Switch>
          </PropertyRow>
        </PropertyGroup>
        <PropertyGroup label="Layout" defaultExpanded={false}>
          <PropertyRow name="Align">
            <SegmentedControl
              label="Align"
              options={["Start", "Center", "End"]}
              value={align}
              onChange={(i: int) => setAlign(i)}
            />
          </PropertyRow>
        </PropertyGroup>
      </PropertyGrid>
      <Masonry columns={3}>
        <Card title="Build"><Text>Green</Text></Card>
        <Card title="Tests">
          <Text>812 passed</Text>
          <Text>3 skipped</Text>
          <Text>0 failed</Text>
        </Card>
        <Card title="Docs">
          <Text>Checked</Text>
          <Text>No orphans</Text>
        </Card>
        <Card title="Size"><Text>2.1 MB</Text></Card>
        <Card title="Startup">
          <Text>38 ms cold</Text>
          <Text>9 ms warm</Text>
        </Card>
      </Masonry>
    </View>
  );
}
