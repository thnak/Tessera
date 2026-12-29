// Behaviour-test fixture: the navigation and shell components with callbacks recorded in `log`.
import { useState } from "tessera";
import { AppBar } from "./AppBar";
import { BottomNavigation } from "./BottomNavigation";
import { BottomNavigationItem } from "./BottomNavigationItem";
import { Breadcrumb } from "./Breadcrumb";
import { BreadcrumbItem } from "./BreadcrumbItem";
import { IconButton } from "./IconButton";
import { Link } from "./Link";
import { NavIcon } from "./NavIcon";
import { Sidebar } from "./Sidebar";
import { SidebarGroup } from "./SidebarGroup";
import { SidebarItem } from "./SidebarItem";
import { TabBarMoreItem } from "./TabBarMoreItem";
import { TabBarMoreList } from "./TabBarMoreList";
import { Toolbar } from "./Toolbar";
import { ToolbarGroup } from "./ToolbarGroup";
import { ToolbarSeparator } from "./ToolbarSeparator";

export function NavPage() {
  const [log, setLog] = useState<string>("");
  return (
    <View>
      <View role="status" aria-label={log}></View>
      <AppBar label="App" title="Inbox" showBack onBack={() => setLog(`${log}back;`)}>
        <IconButton label="Search" icon="tabler:search" onPress={() => setLog(`${log}search;`)} />
        <IconButton label="Share" icon="tabler:share" disabled onPress={() => setLog(`${log}share;`)} />
        <IconButton label="Help" icon="tabler:help" onPress={() => setLog(`${log}help;`)} />
      </AppBar>
      <Toolbar label="Format">
        <ToolbarGroup label="Style">
          <IconButton label="Bold" icon="tabler:bold" onPress={() => setLog(`${log}bold;`)} />
          <IconButton label="Italic" icon="tabler:italic" disabled onPress={() => setLog(`${log}italic;`)} />
        </ToolbarGroup>
        <ToolbarSeparator />
        <IconButton label="Clear" icon="tabler:x" onPress={() => setLog(`${log}clear;`)} />
      </Toolbar>
      <Breadcrumb label="Trail">
        <BreadcrumbItem label="Root" onFollow={() => setLog(`${log}root;`)} />
        <BreadcrumbItem label="Silent" />
        <BreadcrumbItem label="Leaf" current />
      </Breadcrumb>
      <Sidebar label="Side">
        <SidebarGroup label="Mail">
          <SidebarItem label="Primary" count="3" selected onSelect={() => setLog(`${log}primary;`)} />
          <SidebarItem label="Archived" disabled onSelect={() => setLog(`${log}archived;`)} />
          <SidebarItem label="Sent" onSelect={() => setLog(`${log}sent;`)} />
        </SidebarGroup>
      </Sidebar>
      <NavIcon label="Dashboard" icon="tabler:home" selected onSelect={() => setLog(`${log}dash;`)} />
      <NavIcon label="Locked" icon="tabler:lock" disabled onSelect={() => setLog(`${log}locked;`)} />
      <NavIcon label="Settings" icon="tabler:settings" onSelect={() => setLog(`${log}settings;`)} />
      <TabBarMoreList label="Overflow">
        <TabBarMoreItem label="Reports" icon="tabler:file" selected onSelect={() => setLog(`${log}reports;`)} />
        <TabBarMoreItem label="Billing" icon="tabler:coin" disabled onSelect={() => setLog(`${log}billing;`)} />
        <TabBarMoreItem label="About" icon="tabler:info-circle" onSelect={() => setLog(`${log}about;`)} />
      </TabBarMoreList>
      <BottomNavigation label="Primary destinations">
        <BottomNavigationItem label="Home" icon="tabler:home" selected onSelect={() => setLog(`${log}home;`)} />
        <BottomNavigationItem label="Offline" icon="tabler:x" disabled onSelect={() => setLog(`${log}offline;`)} />
        <BottomNavigationItem label="Profile" icon="tabler:user" onSelect={() => setLog(`${log}profile;`)} />
      </BottomNavigation>
      <Link label="Terms" onFollow={() => setLog(`${log}terms;`)}>
        <Text>Terms</Text>
      </Link>
      <Link label="Draft" disabled onFollow={() => setLog(`${log}draft;`)}>
        <Text>Draft</Text>
      </Link>
    </View>
  );
}
