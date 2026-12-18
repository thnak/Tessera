// SPDX-License-Identifier: MIT

// Controls: every control in every state side by side, the type scale, and the colour tokens of the
// active theme (names read from instrument.theme.json, colours from the live CSS variables), so a
// reviewer can judge the language without hunting through screens.
// Port notes: the default JSON imports (`instrument.theme.json`, `material.tokens.json`) are not in
// the subset, so the same colour-token name lists are embedded as static prop arrays (the swatches
// still read the live `var(--token)` values); the Button matrix and token swatches live in small
// child components because array literals and top-level constants cannot be `.map` sources in a
// component body. String-valued callbacks are index callbacks (#1091); `format` callbacks become
// Knob `precision`/`unit` props.
import { useState, type TextChangeEvent } from "react";
import { Badge } from "../components/Badge";
import { Button } from "../components/Button";
import { Checkbox } from "../components/Checkbox";
import { Knob } from "../components/Knob";
import { Meter } from "../components/Meter";
import { Segmented } from "../components/Segmented";
import { Panel } from "../components/Panel";
import { RadioGroup } from "../components/RadioGroup";
import { Select } from "../components/Select";
import { Slider } from "../components/Slider";
import { Switch } from "../components/Switch";
import { TextField } from "../components/TextField";
import "./page.css";
import "./controls.css";

function ButtonRow({ variant, states }: { variant: string; states: string[] }) {
  return (
    <div className="matrix-row" role="row">
      <span className="matrix-name mono" role="rowheader">
        {variant}
      </span>
      {states.map((s) => (
        <div key={s} className="matrix-cell" role="cell">
          <Button
            variant={variant}
            disabled={s === "disabled"}
            forceState={s === "hover" ? "hover" : s === "active" ? "active" : s === "focus" ? "focus" : ""}
          >
            Apply
          </Button>
        </div>
      ))}
    </div>
  );
}

function ButtonMatrix({ variants, states }: { variants: string[]; states: string[] }) {
  return (
    <Panel index="01" title="Button" meta="button.css + material">
      <div className="matrix" role="table" aria-label="Button states">
        <div className="matrix-row" role="row">
          <span className="matrix-head" role="columnheader">variant</span>
          {states.map((s) => (
            <span key={s} className="matrix-head" role="columnheader">
              {s}
            </span>
          ))}
        </div>
        <ButtonRow variant="primary" states={["default", "hover", "active", "focus", "disabled"]} />
        <ButtonRow variant="secondary" states={["default", "hover", "active", "focus", "disabled"]} />
        <ButtonRow variant="ghost" states={["default", "hover", "active", "focus", "disabled"]} />
        <ButtonRow variant="danger" states={["default", "hover", "active", "focus", "disabled"]} />
        <ButtonRow variant="dark" states={["default", "hover", "active", "focus", "disabled"]} />
      </div>
      <div className="row">
        <span className="note mono">size sm</span>
        {variants.map((v) => (
          <Button key={v} variant={v} size="sm">
            Apply
          </Button>
        ))}
      </div>
    </Panel>
  );
}

function TokenSwatches({ themeTokens, materialTokens }: { themeTokens: string[]; materialTokens: string[] }) {
  return (
    <Panel
      index="06"
      title="Colour tokens"
      meta={`${themeTokens.length} theme + ${materialTokens.length} material`}
    >
      <div className="swatches">
        {themeTokens.map((name) => (
          <div key={name} className="swatch">
            <span className="swatch-chip" style={{ backgroundColor: `var(${name})` }} />
            <span className="swatch-name mono">{name}</span>
          </div>
        ))}
        {materialTokens.map((name) => (
          <div key={name} className="swatch">
            <span className="swatch-chip" style={{ backgroundColor: `var(${name})` }} />
            <span className="swatch-name mono">{name}</span>
          </div>
        ))}
      </div>
    </Panel>
  );
}

export function Controls() {
  const [text, setText] = useState("");
  const [on, setOn] = useState(true);
  const [level, setLevel] = useState(40);
  const [pick, setPick] = useState("a");
  const [dial, setDial] = useState<float>(62);
  const [small, setSmall] = useState<float>(40);
  const [mode, setMode] = useState("log");
  return (
    <div className="page">
      <div className="page-header">
        <div className="page-heading">
          <span className="m-micro">Reference</span>
          <h1 className="page-title m-display">Controls</h1>
          <p className="page-subtitle">Every control and state on the active theme. Hover, active and focus are forced.</p>
        </div>
      </div>

      <ButtonMatrix
        variants={["primary", "secondary", "ghost", "danger", "dark"]}
        states={["default", "hover", "active", "focus", "disabled"]}
      />

      <div className="columns">
        <Panel index="02" title="Text input">
          <TextField label="Default" value={text} onChange={(e: TextChangeEvent) => setText(e.target.value)} placeholder="Placeholder" />
          <TextField label="Focused" value="Bench 3" forceFocus />
          <TextField label="Invalid" value="10.0.4" error="Use host:port." mono />
          <TextField label="Disabled" value="read only" disabled />
          <Select label="Select" value="b" options={[{ value: "b", label: "48 kHz" }]} />
        </Panel>
        <Panel index="03" title="Selection">
          <Checkbox label="Checked" checked onChange={(v: boolean) => {}} />
          <Checkbox label="Unchecked" checked={false} onChange={(v: boolean) => {}} />
          <Checkbox label="Disabled checked" checked disabled onChange={(v: boolean) => {}} />
          <Switch label="Switch" checked={on} onChange={(v: boolean) => setOn(v)} />
          <Switch label="Switch disabled" checked disabled onChange={(v: boolean) => {}} />
          <RadioGroup
            legend="Radio group"
            value={pick}
            onChange={(i: int) => setPick(i === 0 ? "a" : i === 1 ? "b" : "c")}
            inline
            options={[
              { value: "a", label: "One" },
              { value: "b", label: "Two" },
              { value: "c", label: "Off", disabled: true },
            ]}
          />
          <Slider label="Slider" value={level} onChange={(v: int) => setLevel(v)} unit="%" />
          <Slider label="Slider disabled" value={70} unit="%" disabled />
        </Panel>
      </div>

      <Panel index="04" title="Instrument parts" meta="knob · segmented · meter · well">
        <div className="parts-row">
          <Knob label="Dial" value={dial} onChange={(v: float) => setDial(v)} unit="%" />
          <div className="parts-stack">
            <span className="m-micro">Segmented</span>
            <Segmented
              label="Mode"
              value={mode}
              onChange={(i: int) => setMode(i === 0 ? "log" : i === 1 ? "lin" : "db")}
              options={[
                { value: "log", label: "Log" },
                { value: "lin", label: "Lin" },
                { value: "db", label: "dB" },
              ]}
            />
            <div className="parts-lcd m-well m-chamfer">
              <span className="mono m-glow">48.20 MB/s</span>
              <span className="m-micro">LCD well</span>
            </div>
          </div>
          <Meter label="Level" left={0.55} right={0.9} />
          <div className="parts-band m-inverse">
            <Knob size="sm" label="Macro" value={small} onChange={(v: float) => setSmall(v)} />
            <Segmented
              inverse
              label="Inverse mode"
              value={mode}
              onChange={(i: int) => setMode(i === 0 ? "log" : "lin")}
              options={[
                { value: "log", label: "Log" },
                { value: "lin", label: "Lin" },
              ]}
            />
          </div>
        </div>
      </Panel>

      <div className="columns">
        <Panel index="05" title="Type">
          <span className="type-display m-display">Display 26/32 Plex Sans 600 (synthesized)</span>
          <span className="type-title">Title 18/24 IBM Plex Sans</span>
          <span>Body 14/20 IBM Plex Sans, the quick brown fox</span>
          <span className="m-micro">Micro label 11/16 mono uppercase</span>
          <span className="mono">Mono 0123456789 48.20 MB/s</span>
          <div className="row">
            <Badge tone="neutral">neutral</Badge>
            <Badge tone="accent">accent</Badge>
            <Badge tone="success">success</Badge>
            <Badge tone="warning">warning</Badge>
            <Badge tone="danger">danger</Badge>
          </div>
        </Panel>
        <TokenSwatches
themeTokens={[
        "--surface", "--surface-raised", "--surface-sunken", "--on-surface",
        "--on-surface-muted", "--border", "--border-strong", "--accent", "--on-accent",
        "--danger", "--on-danger", "--success", "--on-success", "--warning", "--on-warning",
        "--focus-ring", "--accent-hover", "--accent-pressed", "--danger-hover",
        "--danger-pressed", "--success-hover", "--success-pressed", "--warning-hover",
        "--warning-pressed", "--surface-hover", "--surface-pressed", "--surface-selected",
        "--accent-subtle", "--on-accent-subtle", "--danger-subtle", "--on-danger-subtle",
        "--success-subtle", "--on-success-subtle", "--warning-subtle", "--on-warning-subtle",
        "--data-1", "--data-2", "--data-3", "--data-4", "--data-5", "--data-6", "--data-7",
        "--data-8", "--window-background", "--window-foreground", "--shadow-raised-color",
        "--backdrop-color", "--shadow-floating-color",
      ]}
materialTokens={[
        "--mat-chassis-a", "--mat-chassis-b", "--mat-level-0", "--mat-level-1", "--mat-level-2",
        "--mat-level-3", "--mat-level-4", "--mat-raised-a", "--mat-raised-b", "--mat-recess-a",
        "--mat-recess-b", "--mat-well-a", "--mat-well-b", "--mat-on-well", "--mat-on-well-muted",
        "--mat-engrave", "--mat-inverse-a", "--mat-inverse-b", "--mat-on-inverse",
        "--mat-on-inverse-muted", "--mat-signal", "--mat-signal-warn", "--mat-led-ok",
        "--mat-led-off", "--mat-accent-a", "--mat-accent-b", "--mat-danger-a", "--mat-danger-b",
        "--mat-focus-ring", "--mat-focus-gap", "--mat-focus-ring-inverse",
      ]}
        />
      </div>
    </div>
  );
}
