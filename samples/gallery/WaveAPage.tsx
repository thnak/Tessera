// SPDX-License-Identifier: MIT

// The wave A gallery page: the navigation, data-display and input components added on 2026-12-08
// (Accordion, Section, Breadcrumb, Pagination, Stepper, Timeline, Stat, Descriptions, Gauge, Table, Tree,
// Toolbar, Sidebar, BottomNavigation, Rating, RangeSlider, PinInput, FieldSet, ValidationSummary,
// CopyButton). The host switches theme, density and direction; the page holds no appearance logic.

import { Accordion } from "./Accordion";
import { AccordionItem } from "./AccordionItem";
import { Section } from "./Section";
import { Breadcrumb } from "./Breadcrumb";
import { BreadcrumbItem } from "./BreadcrumbItem";
import { Pagination } from "./Pagination";
import { Stepper } from "./Stepper";
import { Step } from "./Step";
import { Timeline } from "./Timeline";
import { TimelineItem } from "./TimelineItem";
import { Stat } from "./Stat";
import { Descriptions } from "./Descriptions";
import { DescriptionItem } from "./DescriptionItem";
import { Gauge } from "./Gauge";
import { Table } from "./Table";
import { TableRow } from "./TableRow";
import { TableCell } from "./TableCell";
import { TableHeadCell } from "./TableHeadCell";
import { Tree } from "./Tree";
import { TreeItem } from "./TreeItem";
import { TreeLeaf } from "./TreeLeaf";
import { Toolbar } from "./Toolbar";
import { ToolbarGroup } from "./ToolbarGroup";
import { ToolbarSeparator } from "./ToolbarSeparator";
import { Sidebar } from "./Sidebar";
import { SidebarItem } from "./SidebarItem";
import { SidebarGroup } from "./SidebarGroup";
import { BottomNavigation } from "./BottomNavigation";
import { BottomNavigationItem } from "./BottomNavigationItem";
import { Rating } from "./Rating";
import { RangeSlider } from "./RangeSlider";
import { PinInput } from "./PinInput";
import { FieldSet } from "./FieldSet";
import { ValidationSummary } from "./ValidationSummary";
import { CopyButton } from "./CopyButton";

export function WaveAPage() {
  const [page, setPage] = useState<int>(3);
  return (
    <View className="g-page">
      <Text className="g-title">Wave A components</Text>
      <Breadcrumb label="Path">
        <BreadcrumbItem label="Home" />
        <BreadcrumbItem label="Library" />
        <BreadcrumbItem label="Components" current={true} />
      </Breadcrumb>
      <Pagination label="Results" page={page} pageCount={9} onChange={(p: int) => setPage(p)} />
      <Stepper label="Checkout">
        <Step label="Cart" state="done" marker="1" />
        <Step label="Payment" state="current" marker="2" />
        <Step label="Confirm" marker="3" last={true} />
      </Stepper>
      <Timeline label="Activity">
        <TimelineItem
          title="Deployed"
          time="10:02"
          body="Build 41 reached production"
          tone="success"
        />
        <TimelineItem title="Review requested" time="09:40" last={true} />
      </Timeline>
      <View className="g-row">
        <Stat label="Revenue" value="$12.4k" delta="4.2%" trend="up" tone="success"><View /></Stat>
        <Stat label="Churn" value="2.1%" delta="0.3%" trend="up" tone="danger"><View /></Stat>
      </View>
      <Gauge
        label="CPU"
        value={62}
        min={0}
        max={100}
        low={50}
        high={80}
        optimum={20}
        valueText="62%"
      />
      <Descriptions label="Account" bordered={true}>
        <DescriptionItem term="Owner"><Text>Ada Lovelace</Text></DescriptionItem>
        <DescriptionItem term="Plan"><Text>Team</Text></DescriptionItem>
      </Descriptions>
      <Table caption="Members">
        <TableRow header={true}>
          <TableHeadCell><Text>Name</Text></TableHeadCell>
          <TableHeadCell align="end"><Text>Seats</Text></TableHeadCell>
        </TableRow>
        <TableRow>
          <TableCell><Text>Ada</Text></TableCell>
          <TableCell align="end"><Text>3</Text></TableCell>
        </TableRow>
        <TableRow striped={true} selected={true}>
          <TableCell><Text>Grace</Text></TableCell>
          <TableCell align="end"><Text>5</Text></TableCell>
        </TableRow>
      </Table>
      <Tree label="Files">
        <TreeItem label="src" defaultExpanded={true}>
          <TreeItem label="ui" defaultExpanded={true}>
            <TreeLeaf label="view.cpp" selected={true} />
          </TreeItem>
          <TreeLeaf label="main.cpp" />
        </TreeItem>
      </Tree>
      <Toolbar label="Formatting">
        <ToolbarGroup label="Text">
          <CopyButton label="Copy" onCopy={() => setPage(1)} />
        </ToolbarGroup>
        <ToolbarSeparator />
      </Toolbar>
      <Sidebar label="Sections">
        <SidebarItem label="Home" icon="tabler:check" selected={true} onSelect={() => setPage(1)} />
        <SidebarGroup label="Admin">
          <SidebarItem
            label="Billing"
            icon="tabler:check"
            disabled={true}
            onSelect={() => setPage(1)}
          />
        </SidebarGroup>
        <SidebarGroup label="Folders">
          <SidebarItem label="Inbox" count="12" onSelect={() => setPage(2)} />
          <SidebarItem label="Work" count="0" level={1} onSelect={() => setPage(4)} />
          <SidebarItem label="Plans" icon="tabler:check" level={2} onSelect={() => setPage(5)} />
        </SidebarGroup>
      </Sidebar>
      <BottomNavigation label="Primary">
        <BottomNavigationItem
          label="Home"
          icon="tabler:check"
          selected={true}
          onSelect={() => setPage(1)}
        />
        <BottomNavigationItem label="Search" icon="tabler:check" onSelect={() => setPage(1)} />
      </BottomNavigation>
      <Accordion label="FAQ">
        <AccordionItem title="What is wave A?" defaultOpen={true}>
          <Text>Twenty new components.</Text>
        </AccordionItem>
        <AccordionItem title="Disabled" disabled={true}><Text>Hidden</Text></AccordionItem>
      </Accordion>
      <Section title="Inputs" description="Rating, range and pin">
        <Rating label="Quality" defaultValue={3.0} />
        <RangeSlider label="Price" min={0} max={100} step={5} defaultLow={20} defaultHigh={70} />
        <PinInput label="Code" length={4} />
      </Section>
      <FieldSet label="Profile" description="Public details"><Text>Fields go here</Text></FieldSet>
      <ValidationSummary label="Problems" errors={["Name is required", "Email is invalid"]} />
    </View>
  );
}
