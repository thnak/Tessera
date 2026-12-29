// Behaviour-test fixture: the navigation components that open an overlay.
import { useState } from "tessera";
import { Button } from "./Button";
import { InfoTip } from "./InfoTip";
import { MobileNav } from "./MobileNav";
import { NavHeadingMenu } from "./NavHeadingMenu";
import { NavHeadingMenuItem } from "./NavHeadingMenuItem";
import { SidebarGroup } from "./SidebarGroup";
import { SidebarItem } from "./SidebarItem";
import { BottomNavigationItem } from "./BottomNavigationItem";
import { IconButton } from "./IconButton";
import { Item } from "./Item";
import { Link } from "./Link";
import { NavIcon } from "./NavIcon";
import { TabBarMoreItem } from "./TabBarMoreItem";
import { TreeItem } from "./TreeItem";
import { TreeLeaf } from "./TreeLeaf";

export function OverlayNavPage() {
  const [log, setLog] = useState<string>("");
  // A second record: the Site drawer's toggle runs in the same click as a destination's callback,
  // and both handlers would read the same `log`.
  const [toggles, setToggles] = useState<string>("");
  const [shown, setShown] = useState<boolean>(false);
  const [drawer, setDrawer] = useState<boolean>(false);
  return (
    <View>
      <View role="status" aria-label={log}></View>
      <View role="note" aria-label={toggles}></View>
      <InfoTip label="About fees" title="Fees" text="Charged monthly" />
      <InfoTip label="About taxes" text="Added at checkout" controlled open={shown}
        onToggle={() => {
          setShown(!shown);
          setLog(`${log}taxes;`);
        }} />
      <MobileNav label="Site" title="Menu" onToggle={() => setToggles(`${toggles}t`)}>
        <SidebarGroup label="Pages">
          <SidebarItem label="Start" onSelect={() => setLog(`${log}start;`)} />
          <SidebarItem label="Soon" disabled onSelect={() => setLog(`${log}soon;`)} />
          <SidebarItem label="Pricing" onSelect={() => setLog(`${log}pricing;`)} />
        </SidebarGroup>
      </MobileNav>
      <MobileNav label="Admin" toggleLabel="Open admin" closeLabel="Close admin" controlled
        open={drawer}
        onToggle={() => {
          setDrawer(!drawer);
          setLog(`${log}admin;`);
        }}>
        <SidebarItem label="Users" onSelect={() => setLog(`${log}users;`)} />
      </MobileNav>
      <MobileNav label="Inert" toggleLabel="Open inert" closeLabel="Close inert">
        <NavIcon label="Off icon" icon="tabler:lock" disabled onSelect={() => setLog(`${log}x;`)} />
        <TabBarMoreItem label="Off row" icon="tabler:lock" disabled onSelect={() => setLog(`${log}x;`)} />
        <BottomNavigationItem label="Off tab" icon="tabler:lock" disabled onSelect={() => setLog(`${log}x;`)} />
        <TreeLeaf label="Off leaf" disabled onSelect={() => setLog(`${log}x;`)} />
        <TreeItem label="Off branch" disabled onSelect={() => setLog(`${log}x;`)}>
          <TreeLeaf label="Hidden leaf" />
        </TreeItem>
        <IconButton label="Off button" icon="tabler:lock" disabled onPress={() => setLog(`${log}x;`)} />
        <Link label="Off link" disabled onFollow={() => setLog(`${log}x;`)}>
          <Text>Off link</Text>
        </Link>
        <Item label="Off item" disabled onSelect={() => setLog(`${log}x;`)}>
          <Text>Off item</Text>
        </Item>
        <Button label="Off action" disabled onPress={() => setLog(`${log}x;`)}>
          <Text>Off action</Text>
        </Button>
        <Button label="Busy action" loading onPress={() => setLog(`${log}x;`)}>
          <Text>Busy action</Text>
        </Button>
      </MobileNav>
      <NavHeadingMenu heading="Products">
        <NavHeadingMenuItem label="Editor" description="Write things" icon="tabler:pencil" current
          onSelect={() => setLog(`${log}editor;`)} />
        <NavHeadingMenuItem label="Legacy" disabled onSelect={() => setLog(`${log}legacy;`)} />
        <NavHeadingMenuItem label="Cloud" customLabel onSelect={() => setLog(`${log}cloud;`)}>
          <Text>Cloud (beta)</Text>
        </NavHeadingMenuItem>
      </NavHeadingMenu>
      <NavHeadingMenu heading="Archive" disabled>
        <NavHeadingMenuItem label="Old" />
      </NavHeadingMenu>
      <Button label="After" onPress={() => setLog(`${log}after;`)}>
        <Text>After</Text>
      </Button>
    </View>
  );
}
