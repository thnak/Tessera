// SPDX-License-Identifier: MIT
//
// guibench: the Overview page of the gui-bench "app" scenario (phase 1), plus the Messages feed and
// the empty page. The sidebar, the top bar and the content scroller follow the reference geometry
// (1280x800); the data and every rule (filters, sort, live values) live in the C++ DashboardService.
// The stylesheet (ui/app.css) carries the sizes; this file carries the structure.

import { TextChangeEvent, useService, useObservable } from "tessera";
import { Button } from "tessera-ui/Button";
import { Switch } from "tessera-ui/Switch";
import { Checkbox } from "tessera-ui/Checkbox";
import { KpiCard } from "./KpiCard";
import { NavRow } from "./NavRow";
import { SegmentButton } from "./SegmentButton";
import { OrderLine } from "./OrderLine";
import { MessageCard } from "./MessageCard";
import { ChartSlot } from "./ChartSlot";

export function App() {
  const svc = useService<DashboardService>();
  const info = useObservable(svc.info);
  const nav = useObservable(svc.nav);
  const kpi0 = useObservable(svc.kpi0);
  const kpi1 = useObservable(svc.kpi1);
  const kpi2 = useObservable(svc.kpi2);
  const kpi3 = useObservable(svc.kpi3);
  const spark0 = useObservable(svc.spark0);
  const spark1 = useObservable(svc.spark1);
  const spark2 = useObservable(svc.spark2);
  const spark3 = useObservable(svc.spark3);
  const bars = useObservable(svc.bars);
  const segments = useObservable(svc.segments);
  const statuses = useObservable(svc.statuses);
  const orders = useObservable(svc.orders);
  const messages = useObservable(svc.messages);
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
          {info.page === 0 && (
            <View className="kpis">
              <KpiCard
                label={kpi0.label}
                value={kpi0.value}
                delta={kpi0.delta}
                tone={kpi0.tone}
                spark={spark0}
              />
              <KpiCard
                label={kpi1.label}
                value={kpi1.value}
                delta={kpi1.delta}
                tone={kpi1.tone}
                spark={spark1}
              />
              <KpiCard
                label={kpi2.label}
                value={kpi2.value}
                delta={kpi2.delta}
                tone={kpi2.tone}
                spark={spark2}
              />
              <KpiCard
                label={kpi3.label}
                value={kpi3.value}
                delta={kpi3.delta}
                tone={kpi3.tone}
                spark={spark3}
              />
            </View>
          )}
          {info.page === 0 && (
            <View className="row2">
              <View className="card chart">
                <Text className="card-title chart-title">Revenue</Text>
                <View className="segments" role="tablist">
                  {segments.map((s, i) => (
                    <SegmentButton
                      key={s.id}
                      label={s.label}
                      active={s.active}
                      onPick={() => svc.set_segment(i)}
                    />
                  ))}
                </View>
                <View className="plot">
                  <View className="grid grid-1"></View>
                  <View className="grid grid-2"></View>
                  <View className="grid grid-3"></View>
                  <View className="grid grid-4"></View>
                  {bars.map((b) => <ChartSlot key={b.id} h={b.h} p={b.p} compare={info.compare} />)}
                </View>
              </View>
              <View className="card filters">
                <Text className="card-title">Filters</Text>
                <View className="checks">
                  {statuses.map((s, i) => (
                    <Checkbox
                      key={s.id}
                      label={s.label}
                      controlled={true}
                      checked={s.on}
                      onToggle={() => svc.toggle_status(i)}
                    >
                      <Text className="check-text">{s.label}</Text>
                    </Checkbox>
                  ))}
                </View>
                <Text className="compare-label">Compare to previous period</Text>
                <View className="compare">
                  <Switch
                    label="Compare to previous period"
                    controlled={true}
                    checked={info.compare}
                    onToggle={() => svc.toggle_compare()}
                  />
                </View>
                <View className="reset">
                  <Button label="Reset" variant="secondary" onPress={() => svc.reset()}>
                    <Text>Reset</Text>
                  </Button>
                </View>
                <View className="apply">
                  <Button label="Apply" variant="primary" onPress={() => svc.apply()}>
                    <Text>Apply</Text>
                  </Button>
                </View>
              </View>
            </View>
          )}
          {info.page === 0 && (
            <View className="card table" role="table" aria-label="Orders">
              <View className="thead">
                <Text className="th th-order">ORDER</Text>
                <Text className="th th-customer">CUSTOMER</Text>
                <Text className="th th-status">STATUS</Text>
                <Text className="th th-progress">PROGRESS</Text>
                <View
                  className={`th-amount ${info.sorted ? "th-sorted" : "th-plain"}`}
                  role="columnheader"
                  aria-label="AMOUNT"
                  onClick={() => svc.sort_amount()}
                >
                  <Text className="th-amount-text">AMOUNT</Text>
                </View>
              </View>
              {orders.map((o) => (
                <OrderLine
                  key={o.id}
                  number={o.number}
                  customer={o.customer}
                  initials={o.initials}
                  avatar={o.avatar}
                  tone={o.tone}
                  status={o.status}
                  fill={o.fill}
                  amount={o.amount}
                />
              ))}
            </View>
          )}
          {info.page === 1 && (
            <View className="feed">
              {messages.map((m) => (
                <MessageCard
                  key={m.id}
                  author={m.author}
                  initials={m.initials}
                  avatar={m.avatar}
                  time={m.time}
                  body={m.body}
                />
              ))}
            </View>
          )}
          {info.page === 2 && <Text className="empty">Nothing here yet</Text>}
        </Scroll>
      </View>
    </View>
  );
}
