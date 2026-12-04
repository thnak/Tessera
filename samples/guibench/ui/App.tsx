// SPDX-License-Identifier: MIT
//
// guibench: the Overview page of the gui-bench "app" scenario (phase 1), plus the Messages feed and
// the empty page. The sidebar, the top bar and the content scroller follow the reference geometry
// (1280x800); the data and every rule (filters, sort, live values) live in the C++ DashboardService.
// The stylesheet (ui/app.css) carries the sizes; this file carries the structure.

import { TextChangeEvent, useService, useObservable } from "tessera";
import { Button } from "tessera-ui/Button";
import { Switch } from "tessera-ui/Switch";
import { NavRow } from "./NavRow";
import { OverviewPage } from "./OverviewPage";
import { MessagesPage } from "./MessagesPage";

export function App() {
  const svc = useService<DashboardService>();
  const info = useObservable(svc.info);
  const nav = useObservable(svc.nav);
  // Note: bind::search_changed
  const onSearch = (e: TextChangeEvent): void => {};
  return (
    <View className="app">
      <View className="sidebar" role="navigation" aria-label="Main">
        <View className="logo"></View>
        <Text className="brand">Acme Analytics</Text>
        <View className="nav-list">
          {nav.map((n, i) => (
            <NavRow
              key={n.id}
              label={n.label}
              active={n.active}
              badge={n.badge}
              onPick={() => svc.select_nav(i)}
            />
          ))}
        </View>
        <View className="user">
          <View className="user-rule"></View>
          <View className="user-avatar"><Text className="user-initials">AL</Text></View>
          <Text className="user-name">Ada Lovelace</Text>
          <Text className="user-role">Admin</Text>
        </View>
      </View>
      <View className="main">
        <View className="topbar">
          <Text className="page-title">{info.title}</Text>
          <TextInput
            className="search"
            aria-label="Search customers"
            placeholder="Search customers"
            value={info.search}
            onChange={onSearch}
          />
          <Text className={`search-placeholder ${info.search === "" ? "shown" : "hidden"}`}>
            Search customers
          </Text>
          <View className="live">
            <Switch
              label="Live updates"
              controlled={true}
              checked={info.live}
              onToggle={() => svc.toggle_live()}
            />
          </View>
          <View className={`spinner ${info.live ? "shown" : "hidden"}`}></View>
          <View className="export">
            <Button label="Export" variant="primary" onPress={() => svc.toggle_menu()}>
              <Text>Export</Text>
            </Button>
          </View>
          <View className="top-avatar"><Text className="top-initials">AL</Text></View>
          <View className={`menu ${info.menu ? "menu-open" : "menu-shut"}`} role="menu">
            <View className="menu-item" role="menuitem" onClick={() => svc.close_menu()}>
              <Text className="menu-text">Export CSV</Text>
            </View>
            <View className="menu-item" role="menuitem" onClick={() => svc.close_menu()}>
              <Text className="menu-text">Export PDF</Text>
            </View>
            <View className="menu-item" role="menuitem" onClick={() => svc.close_menu()}>
              <Text className="menu-text">Print</Text>
            </View>
          </View>
        </View>
        <Scroll className="content">
          {info.page === 0 && <OverviewPage />}
          {info.page === 1 && <MessagesPage />}
          {info.page === 2 && <Text className="empty">Nothing here yet</Text>}
        </Scroll>
      </View>
    </View>
  );
}
