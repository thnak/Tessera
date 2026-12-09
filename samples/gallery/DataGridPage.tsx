// SPDX-License-Identifier: MIT

// The DataGrid gallery page (issue #1531, ADR-109, docs/specs/components/DataGrid.md). Three grids:
// a client-paged one (sortable score column, resizable name column, multiple selection with a
// select-all header, a Pagination footer), a compact long one in a VirtualList (only the realized
// window is in the scene), an editable cell-navigation grid in a fixed-height frame (grid roles,
// two-dimensional arrows, a pinned first column, a column move handle, inline editing of the name,
// header kept above the scrolling body) and an empty one next to a loading one. The page holds state only: the
// sort, the page, the selection and the widths; the grid components hold none. `--page datagrid`;
// `gallery_datagrid_runtime` runs it headless.

import { DataGrid } from "./DataGrid";
import { DataGridHeader } from "./DataGridHeader";
import { DataGridHeadCell } from "./DataGridHeadCell";
import { DataGridDemoRow } from "./DataGridDemoRow";
import { DataGridEditRow } from "./DataGridEditRow";

export function DataGridPage() {
  const [page, setPage] = useState<int>(1);
  const [sortDir, setSortDir] = useState<int>(0);
  const [picked, setPicked] = useState<int>(0);
  const [nameWidth, setNameWidth] = useState<int>(160);
  const [scoreWidth, setScoreWidth] = useState<int>(96);
  const [asc, setAsc] = useState<int[]>([1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12]);
  const [desc, setDesc] = useState<int[]>([12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1]);
  const [flip, setFlip] = useState<boolean>(false);
  const [editing, setEditing] = useState<int>(0);
  const [names, setNames] = useState<string[]>([
    "Ada",
    "Grace",
    "Linus",
    "Margaret",
    "Dennis",
    "Barbara",
  ]);
  const [bulk, setBulk] = useState<int[]>([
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
  ]);
  return (
    <View className="g-page">
      <Text className="g-title">DataGrid</Text>
      <DataGrid
        label="Accounts"
        total={12}
        columnCount={4}
        selectable="multiple"
        page={page}
        pageSize={5}
        onPageChange={(p: int) => setPage(p)}
      >
        <DataGridHeader
          selectable={true}
          selected={picked === 0 ? "none" : "some"}
          onSelectAll={() => setPicked(picked === 0 ? 1 : 0)}
        >
          <DataGridHeadCell
            label="Name"
            width={nameWidth}
            resizable={true}
            onResize={(w: int) => setNameWidth(w)}
          />
          <DataGridHeadCell label="Status" />
          <DataGridHeadCell
            label="Score"
            width={scoreWidth}
            align="end"
            sortable={true}
            sort={sortDir === 1 ? "ascending" : sortDir === 2 ? "descending" : "none"}
            onSort={() => setSortDir(sortDir === 2 ? 0 : sortDir + 1)}
          />
        </DataGridHeader>
        {sortDir !== 1 && (
          <View role="rowgroup" focusGroup="vertical" className="tdg-body">
            {asc.slice((page - 1) * 5, page * 5).map((id) => (
              <DataGridDemoRow
                key={id}
                id={id}
                index={id - 1}
                selected={picked === id}
                nameWidth={nameWidth}
                scoreWidth={scoreWidth}
                onSelect={(k: int) => setPicked(k)}
              />
            ))}
          </View>
        )}
        {sortDir === 1 && (
          <View role="rowgroup" focusGroup="vertical" className="tdg-body">
            {desc.slice((page - 1) * 5, page * 5).map((id) => (
              <DataGridDemoRow
                key={id}
                id={id}
                index={12 - id}
                selected={picked === id}
                nameWidth={nameWidth}
                scoreWidth={scoreWidth}
                onSelect={(k: int) => setPicked(k)}
              />
            ))}
          </View>
        )}
      </DataGrid>
      <DataGrid label="Long list" total={24} columnCount={4} density="compact" selectable="single">
        <DataGridHeader selectable={true}>
          <DataGridHeadCell label="Name" width={160} />
          <DataGridHeadCell label="Status" />
          <DataGridHeadCell label="Score" width={96} align="end" />
        </DataGridHeader>
        <VirtualList role="rowgroup" className="tdg-body dgp-virtual" itemSize={28}>
          {bulk.map((id) => (
            <DataGridDemoRow
              key={id}
              id={id}
              index={id - 1}
              selected={picked === id}
              nameWidth={160}
              scoreWidth={96}
              onSelect={(k: int) => setPicked(k)}
            />
          ))}
        </VirtualList>
      </DataGrid>
      <View className="dgp-scroll">
        <DataGrid label="Editable" total={6} columnCount={3} scroll={true} emptyLabel="No people">
          <DataGridHeader>
            <DataGridHeadCell label="Name" width={160} pin="start" colIndex={1} />
            {!flip && (
              <DataGridHeadCell
                label="Team"
                colIndex={2}
                reorderable={true}
                onMove={(d: int) => setFlip(true)}
              />
            )}
            <DataGridHeadCell
              label="Score"
              width={96}
              align="end"
              colIndex={flip ? 2 : 3}
              reorderable={true}
              onMove={(d: int) => setFlip(d < 0)}
            />
            {flip && (
              <DataGridHeadCell
                label="Team"
                colIndex={3}
                reorderable={true}
                onMove={(d: int) => setFlip(false)}
              />
            )}
          </DataGridHeader>
          <View role="rowgroup" focusGroup="grid" windowing="off" className="tdg-body">
            {names.map((n, i) => (
              <DataGridEditRow
                key={i + 1}
                id={i + 1}
                initial={n}
                editing={editing === i + 1}
                flip={flip}
                nameWidth={160}
                onBegin={(k: int) => setEditing(k)}
                onDone={() => setEditing(0)}
              />
            ))}
          </View>
        </DataGrid>
      </View>
      <View className="dgp-pair">
        <DataGrid label="No results" total={0} columnCount={3} emptyLabel="No accounts match">
          <DataGridHeader>
            <DataGridHeadCell label="Name" />
            <DataGridHeadCell label="Score" align="end" />
          </DataGridHeader>
          <View role="rowgroup" className="tdg-body dgp-short"></View>
        </DataGrid>
        <DataGrid
          label="Fetching"
          total={3}
          columnCount={3}
          loading={true}
          loadingLabel="Loading accounts"
        >
          <DataGridHeader>
            <DataGridHeadCell label="Name" />
            <DataGridHeadCell label="Score" align="end" />
          </DataGridHeader>
          <View role="rowgroup" className="tdg-body dgp-short"></View>
        </DataGrid>
      </View>
    </View>
  );
}
