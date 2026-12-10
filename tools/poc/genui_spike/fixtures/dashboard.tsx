import { useState } from "tessera";
import { Card } from "tessera-ui/Card";
import { Heading } from "tessera-ui/Heading";
import { Stack } from "tessera-ui/Stack";
import { Stat } from "tessera-ui/Stat";
import { Badge } from "tessera-ui/Badge";
import { Tabs } from "tessera-ui/Tabs";
import { Tab } from "tessera-ui/Tab";
import { TabPanel } from "tessera-ui/TabPanel";
import { Table } from "tessera-ui/Table";
import { TableRow } from "tessera-ui/TableRow";
import { TableCell } from "tessera-ui/TableCell";
import { TableHeadCell } from "tessera-ui/TableHeadCell";
import { ProgressBar } from "tessera-ui/ProgressBar";
import { Meter } from "tessera-ui/Meter";
import { Avatar } from "tessera-ui/Avatar";
import { List } from "tessera-ui/List";
import { ListItem } from "tessera-ui/ListItem";
import { Section } from "tessera-ui/Section";
import { EmptyState } from "tessera-ui/EmptyState";
import { Divider } from "tessera-ui/Divider";
import { Chip } from "tessera-ui/Chip";
import { Button } from "tessera-ui/Button";

// An operations dashboard: stat tiles, a tabbed area with a table, a list and meters, filters and
// a refresh counter. It exercises two dozen tessera-ui components and every state kind the form uses.
export function Dashboard() {
  const [tab, setTab] = useState<int>(0);
  const [region, setRegion] = useState<int>(0);
  const [refreshes, setRefreshes] = useState<int>(0);
  const [expanded, setExpanded] = useState<bool>(false);
  const [names, setNames] = useState<string[]>(["Ada", "Grace", "Linus", "Margaret", "Edsger", "Barbara"]);

  const regionName = region === 0 ? "Global" : region === 1 ? "Europe" : "Asia";
  const load = 40 + refreshes * 7;

  return (
    <Card title="Operations">
      <Stack direction="column" gap="lg">
        <View className="tiles">
          <Stat label="Revenue" value="$48,200" delta="+4.2%" trend="up" tone="success">
            <Text>Revenue for {regionName}</Text>
          </Stat>
          <Stat label="Orders" value="1,284" delta="+1.1%" trend="up" tone="success">
            <Text>Orders for {regionName}</Text>
          </Stat>
          <Stat label="Refunds" value="37" delta="-0.5%" trend="down" tone="warning">
            <Text>Refunds for {regionName}</Text>
          </Stat>
          <Stat label="Latency" value="212 ms" delta="+9 ms" trend="up" tone="danger">
            <Text>Latency for {regionName}</Text>
          </Stat>
          <Stat label="Uptime" value="99.98%" delta="steady" trend="flat" tone="neutral">
            <Text>Uptime for {regionName}</Text>
          </Stat>
          <Stat label="Signups" value="412" delta="+18" trend="up" tone="success">
            <Text>Signups for {regionName}</Text>
          </Stat>
        </View>
        <Divider />
        <View className="filters">
          <Chip label="Global" selected={region === 0} onToggle={() => setRegion(0)}>
            <Text>Global</Text>
          </Chip>
          <Chip label="Europe" selected={region === 1} onToggle={() => setRegion(1)}>
            <Text>Europe</Text>
          </Chip>
          <Chip label="Asia" selected={region === 2} onToggle={() => setRegion(2)}>
            <Text>Asia</Text>
          </Chip>
          <Button label="Refresh" onPress={() => setRefreshes(refreshes + 1)}>
            <Text>Refresh</Text>
          </Button>
        </View>
        <Tabs label="Dashboard sections">
          <Tab label="Overview" selected={tab === 0} onSelect={() => setTab(0)}>
            <Text>Overview</Text>
          </Tab>
          <Tab label="Orders" selected={tab === 1} onSelect={() => setTab(1)}>
            <Text>Orders</Text>
          </Tab>
          <Tab label="Team" selected={tab === 2} onSelect={() => setTab(2)}>
            <Text>Team</Text>
          </Tab>
          <Tab label="Health" selected={tab === 3} onSelect={() => setTab(3)}>
            <Text>Health</Text>
          </Tab>
        </Tabs>
        {tab === 0 && (
          <TabPanel label="Overview">
            <Section title="Targets" description="Quarter to date">
              <ProgressBar label="Revenue target" value={30} max={100} />
              <ProgressBar label="Orders target" value={38} max={100} />
              <ProgressBar label="Signups target" value={46} max={100} />
              <ProgressBar label="Retention target" value={54} max={100} />
              <ProgressBar label="Support target" value={62} max={100} />
              <ProgressBar label="Releases target" value={70} max={100} />
              <ProgressBar label="Hiring target" value={78} max={100} />
              <ProgressBar label="Security target" value={86} max={100} />
            </Section>
            <Section title="Capacity">
              <Meter label="CPU" value={load} min={0} max={100} low={30} high={80} optimum={20} />
              <Meter label="Memory" value={33} min={0} max={100} low={30} high={80} optimum={20} />
              <Meter label="Disk" value={46} min={0} max={100} low={30} high={80} optimum={20} />
              <Meter label="Network" value={59} min={0} max={100} low={30} high={80} optimum={20} />
              <Meter label="Queue" value={72} min={0} max={100} low={30} high={80} optimum={20} />
              <Meter label="Cache" value={85} min={0} max={100} low={30} high={80} optimum={20} />
            </Section>
          </TabPanel>
        )}
        {tab === 1 && (
          <TabPanel label="Orders">
            <Table caption="Recent orders">
              <TableRow header={true}>
                <TableHeadCell>Order</TableHeadCell>
                <TableHeadCell>Customer</TableHeadCell>
                <TableHeadCell align="end">Total</TableHeadCell>
                <TableHeadCell>Status</TableHeadCell>
              </TableRow>
              <TableRow striped={false}>
                <TableCell>#1001</TableCell>
                <TableCell>Ada</TableCell>
                <TableCell align="end">40.00</TableCell>
                <TableCell><Badge label="Paid" tone="success" /></TableCell>
              </TableRow>
              <TableRow striped={true}>
                <TableCell>#1002</TableCell>
                <TableCell>Grace</TableCell>
                <TableCell align="end">53.00</TableCell>
                <TableCell><Badge label="Shipped" tone="info" /></TableCell>
              </TableRow>
              <TableRow striped={false}>
                <TableCell>#1003</TableCell>
                <TableCell>Linus</TableCell>
                <TableCell align="end">66.00</TableCell>
                <TableCell><Badge label="Pending" tone="warning" /></TableCell>
              </TableRow>
              <TableRow striped={true}>
                <TableCell>#1004</TableCell>
                <TableCell>Margaret</TableCell>
                <TableCell align="end">79.00</TableCell>
                <TableCell><Badge label="Paid" tone="success" /></TableCell>
              </TableRow>
              <TableRow striped={false}>
                <TableCell>#1005</TableCell>
                <TableCell>Edsger</TableCell>
                <TableCell align="end">92.00</TableCell>
                <TableCell><Badge label="Refunded" tone="danger" /></TableCell>
              </TableRow>
              <TableRow striped={true}>
                <TableCell>#1006</TableCell>
                <TableCell>Barbara</TableCell>
                <TableCell align="end">105.00</TableCell>
                <TableCell><Badge label="Shipped" tone="info" /></TableCell>
              </TableRow>
              <TableRow striped={false}>
                <TableCell>#1007</TableCell>
                <TableCell>Ken</TableCell>
                <TableCell align="end">118.00</TableCell>
                <TableCell><Badge label="Paid" tone="success" /></TableCell>
              </TableRow>
              <TableRow striped={true}>
                <TableCell>#1008</TableCell>
                <TableCell>Dennis</TableCell>
                <TableCell align="end">131.00</TableCell>
                <TableCell><Badge label="Pending" tone="warning" /></TableCell>
              </TableRow>
              <TableRow striped={false}>
                <TableCell>#1009</TableCell>
                <TableCell>Radia</TableCell>
                <TableCell align="end">144.00</TableCell>
                <TableCell><Badge label="Paid" tone="success" /></TableCell>
              </TableRow>
              <TableRow striped={true}>
                <TableCell>#1010</TableCell>
                <TableCell>Donald</TableCell>
                <TableCell align="end">157.00</TableCell>
                <TableCell><Badge label="Shipped" tone="info" /></TableCell>
              </TableRow>
              <TableRow striped={false}>
                <TableCell>#1011</TableCell>
                <TableCell>Frances</TableCell>
                <TableCell align="end">170.00</TableCell>
                <TableCell><Badge label="Pending" tone="warning" /></TableCell>
              </TableRow>
              <TableRow striped={true}>
                <TableCell>#1012</TableCell>
                <TableCell>John</TableCell>
                <TableCell align="end">183.00</TableCell>
                <TableCell><Badge label="Paid" tone="success" /></TableCell>
              </TableRow>
              <TableRow striped={false}>
                <TableCell>#1013</TableCell>
                <TableCell>Tim</TableCell>
                <TableCell align="end">196.00</TableCell>
                <TableCell><Badge label="Refunded" tone="danger" /></TableCell>
              </TableRow>
              <TableRow striped={true}>
                <TableCell>#1014</TableCell>
                <TableCell>Vint</TableCell>
                <TableCell align="end">209.00</TableCell>
                <TableCell><Badge label="Shipped" tone="info" /></TableCell>
              </TableRow>
            </Table>
          </TabPanel>
        )}
        {tab === 2 && (
          <TabPanel label="Team">
            <List label="Top contributors">
              {names.map((name) => (
                <ListItem key={name}>
                  <Avatar label={name} initials="AB" size="sm" />
                  <Text>{name}</Text>
                </ListItem>
              ))}
            </List>
            <Button label="Show details" onPress={() => setExpanded(!expanded)}>
              <Text>{expanded ? "Hide details" : "Show details"}</Text>
            </Button>
            {expanded && (
              <Section title="Details" description="Contributions this quarter">
                {names.map((name) => (
                  <Text key={name}>{`${name}: merged changes`}</Text>
                ))}
                <Badge label="Team 1" tone="success" />
                <Badge label="Team 2" tone="info" />
                <Badge label="Team 3" tone="warning" />
                <Badge label="Team 4" tone="neutral" />
              </Section>
            )}
          </TabPanel>
        )}
        {tab === 3 && (
          <TabPanel label="Health">
            <EmptyState title="No incidents">
              <Text>Everything is running normally in {regionName}.</Text>
            </EmptyState>
            <View className="check">
              <Badge label="Service 1" tone="success" />
              <Text>Checked {refreshes + 0} times</Text>
            </View>
            <View className="check">
              <Badge label="Service 2" tone="info" />
              <Text>Checked {refreshes + 1} times</Text>
            </View>
            <View className="check">
              <Badge label="Service 3" tone="neutral" />
              <Text>Checked {refreshes + 2} times</Text>
            </View>
            <View className="check">
              <Badge label="Service 4" tone="success" />
              <Text>Checked {refreshes + 3} times</Text>
            </View>
            <View className="check">
              <Badge label="Service 5" tone="info" />
              <Text>Checked {refreshes + 4} times</Text>
            </View>
            <View className="check">
              <Badge label="Service 6" tone="neutral" />
              <Text>Checked {refreshes + 5} times</Text>
            </View>
            <View className="check">
              <Badge label="Service 7" tone="success" />
              <Text>Checked {refreshes + 6} times</Text>
            </View>
            <View className="check">
              <Badge label="Service 8" tone="info" />
              <Text>Checked {refreshes + 7} times</Text>
            </View>
            <View className="check">
              <Badge label="Service 9" tone="neutral" />
              <Text>Checked {refreshes + 8} times</Text>
            </View>
            <View className="check">
              <Badge label="Service 10" tone="success" />
              <Text>Checked {refreshes + 9} times</Text>
            </View>
          </TabPanel>
        )}
        <Text>{`Region ${regionName}, refreshed ${refreshes} times, load ${load}`}</Text>
      </Stack>
    </Card>
  );
}
