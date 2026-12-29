// SPDX-License-Identifier: MIT

// Panel 06 (colour tokens) of the Instrument Controls page (#1885), ported from
// tools/reference/instrument-mock/src/screens/Controls.tsx. The name lists are the mock's own: the
// 48 theme tokens and the 33 material tokens, in the mock's order. Each chip reads its live value
// through `var(--name)` (an inline style the engine resolves like a declaration), so the swatch grid
// follows the active theme without duplicating a colour. tools/parity/instrument.html mirrors the
// rendered DOM.
//
// The mock reads the lists from instrument.theme.json / material.tokens.json; default JSON imports
// are outside the TSX subset (#1884), so the arrays are literal props exactly as in the mock's
// subset port.

function TokenSwatches({ names }: { names: string[] }) {
  return (
    <View className="swatches">
      {names.map((name) => (
        <View className="swatch" key={name}>
          <View className="swatch-chip" style={{ backgroundColor: `var(${name})` }}></View>
          <Text className="swatch-name mono">{name}</Text>
        </View>
      ))}
    </View>
  );
}

export function InstrumentTokenPanel() {
  return (
    <View className="tpanel m-plate">
      <View className="tpanel-header">
        <Text className="tpanel-index m-index">06</Text>
        <Text className="tpanel-title m-display">Colour tokens</Text>
        <View className="tpanel-rule m-engrave"></View>
        <Text className="tpanel-meta m-micro">48 theme + 33 material</Text>
      </View>
      <View className="tpanel-body">
        <TokenSwatches names={[
          "--surface",
          "--surface-raised",
          "--surface-sunken",
          "--on-surface",
          "--on-surface-muted",
          "--border",
          "--border-strong",
          "--accent",
          "--on-accent",
          "--danger",
          "--on-danger",
          "--success",
          "--on-success",
          "--warning",
          "--on-warning",
          "--focus-ring",
          "--accent-hover",
          "--accent-pressed",
          "--danger-hover",
          "--danger-pressed",
          "--success-hover",
          "--success-pressed",
          "--warning-hover",
          "--warning-pressed",
          "--surface-hover",
          "--surface-pressed",
          "--surface-selected",
          "--accent-subtle",
          "--on-accent-subtle",
          "--danger-subtle",
          "--on-danger-subtle",
          "--success-subtle",
          "--on-success-subtle",
          "--warning-subtle",
          "--on-warning-subtle",
          "--data-1",
          "--data-2",
          "--data-3",
          "--data-4",
          "--data-5",
          "--data-6",
          "--data-7",
          "--data-8",
          "--window-background",
          "--window-foreground",
          "--shadow-raised-color",
          "--backdrop-color",
          "--shadow-floating-color",
        ]} />
        <TokenSwatches names={[
          "--mat-chassis-a",
          "--mat-chassis-b",
          "--mat-level-0",
          "--mat-level-1",
          "--mat-level-2",
          "--mat-level-3",
          "--mat-level-4",
          "--mat-raised-a",
          "--mat-raised-b",
          "--mat-recess-a",
          "--mat-recess-b",
          "--mat-well-a",
          "--mat-well-b",
          "--mat-on-well",
          "--mat-on-well-muted",
          "--mat-engrave",
          "--mat-inverse-a",
          "--mat-inverse-b",
          "--mat-on-inverse",
          "--mat-on-inverse-muted",
          "--mat-signal",
          "--mat-signal-warn",
          "--mat-fill",
          "--mat-fill-warn",
          "--mat-led-ok",
          "--mat-led-off",
          "--mat-accent-a",
          "--mat-accent-b",
          "--mat-danger-a",
          "--mat-danger-b",
          "--mat-focus-ring",
          "--mat-focus-gap",
          "--mat-focus-ring-inverse",
        ]} />
      </View>
    </View>
  );
}
