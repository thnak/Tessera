// Behaviour-test fixture: disclosure, hierarchy and data-display components.
import { useState } from "tessera";
import { Accordion } from "./Accordion";
import { AccordionItem } from "./AccordionItem";
import { ChartAxisX } from "./ChartAxisX";
import { ChartLegend, LegendItem } from "./ChartLegend";
import { DescriptionItem } from "./DescriptionItem";
import { Descriptions } from "./Descriptions";
import { FieldSet } from "./FieldSet";
import { Table } from "./Table";
import { TableCell } from "./TableCell";
import { TableHeadCell } from "./TableHeadCell";
import { TableRow } from "./TableRow";
import { Timeline } from "./Timeline";
import { TimelineItem } from "./TimelineItem";
import { Tree } from "./Tree";
import { TreeItem } from "./TreeItem";
import { TreeLeaf } from "./TreeLeaf";
import { ValidationSummary } from "./ValidationSummary";

export function ContentPage() {
  const [log, setLog] = useState<string>("");
  const [held, setHeld] = useState<boolean>(false);
  return (
    <View>
      <View role="status" aria-label={log}></View>
      <Accordion label="Questions">
        <AccordionItem title="Shipping" defaultOpen onToggle={() => setLog(`${log}shipping;`)}>
          <Text>Two days</Text>
        </AccordionItem>
        <AccordionItem title="Returns" disabled onToggle={() => setLog(`${log}returns;`)}>
          <Text>Thirty days</Text>
        </AccordionItem>
        <AccordionItem title="Warranty" level={4} controlled open={held}
          onToggle={() => {
            setHeld(!held);
            setLog(`${log}warranty;`);
          }}>
          <Text>One year</Text>
        </AccordionItem>
      </Accordion>
      <Tree label="Files">
        <TreeItem label="Sources" onSelect={() => setLog(`${log}sources;`)}>
          <TreeLeaf label="Main" selected onSelect={() => setLog(`${log}main;`)} />
          <TreeLeaf label="Frozen" disabled onSelect={() => setLog(`${log}frozen;`)} />
        </TreeItem>
        <TreeItem label="Vault" disabled onSelect={() => setLog(`${log}vault;`)}>
          <TreeLeaf label="Secret" />
        </TreeItem>
        <TreeItem label="Docs">
          <TreeLeaf label="Guide" />
        </TreeItem>
        <TreeLeaf label="Readme" onSelect={() => setLog(`${log}readme;`)} />
      </Tree>
      <ValidationSummary label="Fix these" errors={["Name is required", "Email is invalid"]}
        onSelect={(index: int) => setLog(`${log}error${index};`)} />
      <ValidationSummary label="Nothing wrong" />
      <ValidationSummary label="Heads up" polite errors={["Name is short"]} />
      <FieldSet label="Address" description="Where to send it">
        <Text>fields</Text>
      </FieldSet>
      <FieldSet label="Locked address" disabled>
        <Text>locked fields</Text>
      </FieldSet>
      <Table caption="Prices">
        <TableRow header>
          <TableHeadCell><Text>Item</Text></TableHeadCell>
          <TableHeadCell align="end"><Text>Cost</Text></TableHeadCell>
        </TableRow>
        <TableRow selected>
          <TableCell><Text>Pen</Text></TableCell>
          <TableCell align="end"><Text>2</Text></TableCell>
        </TableRow>
        <TableRow striped>
          <TableCell><Text>Pad</Text></TableCell>
          <TableCell align="end"><Text>5</Text></TableCell>
        </TableRow>
      </Table>
      <Timeline label="History">
        <TimelineItem title="Created" time="09:00" body="By Ana" tone="success" />
        <TimelineItem title="Closed" last />
      </Timeline>
      <Descriptions label="Order" bordered>
        <DescriptionItem term="Number"><Text>42</Text></DescriptionItem>
        <DescriptionItem term="Status"><Text>Paid</Text></DescriptionItem>
      </Descriptions>
      <ChartLegend>
        <LegendItem label="Revenue" />
        <LegendItem label="Cost" series={2} />
      </ChartLegend>
      <ChartAxisX start="Jan" mid="Jun" end="Dec" />
    </View>
  );
}
