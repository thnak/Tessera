// Behaviour-test fixture: the heavily used overlay and selection components.
import { useState } from "tessera";
import { Button } from "./Button";
import { Dialog } from "./Dialog";
import { Menu } from "./Menu";
import { MenuItem } from "./MenuItem";
import { Popover } from "./Popover";
import { Select } from "./Select";
import { Tab } from "./Tab";
import { TabPanel } from "./TabPanel";
import { Tabs } from "./Tabs";

export function HeavyPage() {
  const [log, setLog] = useState<string>("");
  const [tab, setTab] = useState<int>(2);
  const [dialog, setDialog] = useState<boolean>(false);
  return (
    <View>
      <View role="status" aria-label={log}></View>
      <Button label="Before" onPress={() => setLog(`${log}before;`)}>
        <Text>Before</Text>
      </Button>
      <Tabs label="Views">
        <Tab label="One" selected={tab === 1} onSelect={() => setTab(1)}>
          <Text>One</Text>
        </Tab>
        <Tab label="Two" selected={tab === 2} onSelect={() => setTab(2)}>
          <Text>Two</Text>
        </Tab>
        <Tab label="Three" disabled onSelect={() => setTab(3)}>
          <Text>Three</Text>
        </Tab>
        <Tab label="Four" selected={tab === 4} onSelect={() => setTab(4)}>
          <Text>Four</Text>
        </Tab>
      </Tabs>
      <TabPanel label="Panel">
        <Text>{tab}</Text>
      </TabPanel>
      <Menu label="Actions">
        <MenuItem label="Open" onSelect={() => setLog(`${log}open;`)} />
        <MenuItem label="Delete" disabled onSelect={() => setLog(`${log}delete;`)} />
        <MenuItem label="Share" submenu>
          <MenuItem label="Email" onSelect={() => setLog(`${log}email;`)} />
          <MenuItem label="Link" onSelect={() => setLog(`${log}link;`)} />
        </MenuItem>
        <MenuItem label="Print" onSelect={() => setLog(`${log}print;`)} />
      </Menu>
      <Menu label="Locked menu" disabled>
        <MenuItem label="Never" />
      </Menu>
      <Select label="Fruit" options={["Apple", "Banana", "Cherry"]} disabledOptions={[2]}
        onChange={(value: int) => setLog(`${log}fruit${value};`)} />
      <Select label="Locked fruit" options={["Apple"]} disabled hideLabel />
      <Popover label="Details" triggerLabel="More" onToggle={() => setLog(`${log}more;`)}>
        <Button label="Inside" onPress={() => setLog(`${log}inside;`)}>
          <Text>Inside</Text>
        </Button>
      </Popover>
      <Button label="Delete file" onPress={() => setDialog(true)}>
        <Text>Delete file</Text>
      </Button>
      <Dialog open={dialog} title="Delete?" description="This cannot be undone"
        primaryLabel="Confirm" secondaryLabel="Keep"
        onClose={() => {
          setDialog(false);
          setLog(`${log}closed;`);
        }}
        onPrimary={() => setLog(`${log}confirm;`)}
        onSecondary={() => setLog(`${log}keep;`)}>
        <Text>Body</Text>
      </Dialog>
    </View>
  );
}
