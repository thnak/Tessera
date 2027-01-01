// Behaviour-test fixture: a DataGrid wider than its frame, with a select column and columns pinned
// to both edges (issue #1909).
import { DataGrid } from "./DataGrid";
import { DataGridCell } from "./DataGridCell";
import { DataGridHeadCell } from "./DataGridHeadCell";
import { DataGridHeader } from "./DataGridHeader";
import { DataGridRow } from "./DataGridRow";
import { DataGridScroll } from "./DataGridScroll";

export function GridFixturePage() {
  return (
    <View className="grid-frame">
      <DataGrid label="Wide" total={2} columnCount={4} selectable="single">
        <DataGridScroll>
          <DataGridHeader selectable={true}>
            <DataGridHeadCell label="Name" width={120} pin="start" pinOffset={36} />
            <DataGridHeadCell label="Alpha" width={300} sortable={true} sort="ascending" />
            <DataGridHeadCell label="Beta" width={300} />
            <DataGridHeadCell label="Total" width={80} pin="end" />
          </DataGridHeader>
          <View role="rowgroup" className="tdg-body">
            <DataGridRow rowId={1} index={0} label="Ada" selectable={true}>
              <DataGridCell width={120} pin="start" pinOffset={36}>
                <Text>Ada</Text>
              </DataGridCell>
              <DataGridCell width={300}>
                <Text>alpha 1</Text>
              </DataGridCell>
              <DataGridCell width={300}>
                <Text>beta 1</Text>
              </DataGridCell>
              <DataGridCell width={80} pin="end">
                <Text>11</Text>
              </DataGridCell>
            </DataGridRow>
          </View>
        </DataGridScroll>
      </DataGrid>
    </View>
  );
}
