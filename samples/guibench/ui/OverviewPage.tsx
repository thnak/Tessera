// SPDX-License-Identifier: MIT
//
// guibench: the Overview page. A component of its own (rather than three conditional siblings in
// App) so the whole page is one lazily mounted branch: it is built when the Overview is first shown
// (React mounts a branch when its condition first holds), and a run that starts elsewhere never
// builds it. `.page` has the content scroller's column layout, so the boxes are the reference's.

import { useService, useObservable } from "tessera";
import { Button } from "tessera-ui/Button";
import { Switch } from "tessera-ui/Switch";
import { Checkbox } from "tessera-ui/Checkbox";
import { KpiCard } from "./KpiCard";
import { SegmentButton } from "./SegmentButton";
import { OrderLine } from "./variant/OrderLine";
import { ChartSlot } from "./ChartSlot";

export function OverviewPage() {
  const svc = useService<DashboardService>();
  const info = useObservable(svc.info);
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
  return (
    <View className="page">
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
      <View className="card table" role="table" aria-label="Orders" windowing="off">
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
    </View>
  );
}
