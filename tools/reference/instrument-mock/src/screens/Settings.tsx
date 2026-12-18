// SPDX-License-Identifier: MIT

// Settings: a real form with every input kind, inline validation, a dirty-aware save bar and a
// danger zone that confirms through the dialog.
// Port notes: per-field state replaces the generic `set(field, value)` helper and `Form` record
// state (computed property names and object spreads are outside the subset); validation is the
// inline `trim()`/regex expression the subset's pure string functions support; the native
// `<form onSubmit>`/`FormEvent` submit is a Save button click because `<form>` lowers onto the
// library `Form` component and needs an import (conservative substitution - Enter does not submit).
import { useState, type TextChangeEvent } from "react";
import { Button } from "../components/Button";
import { Checkbox } from "../components/Checkbox";
import { Panel } from "../components/Panel";
import { RadioGroup } from "../components/RadioGroup";
import { Select } from "../components/Select";
import { Slider } from "../components/Slider";
import { Switch } from "../components/Switch";
import { TextField } from "../components/TextField";
import "./page.css";
import "./settings.css";

export function Settings({ onReset, onSaved }: { onReset: () => void; onSaved: () => void }) {
  const [name, setName] = useState("Bench 3");
  const [host, setHost] = useState("10.0.4.17:5025");
  const [rate, setRate] = useState("48000");
  const [buffer, setBuffer] = useState(64);
  const [trigger, setTrigger] = useState("edge");
  const [autoStart, setAutoStart] = useState(true);
  const [keepRaw, setKeepRaw] = useState(false);
  const [notify, setNotify] = useState(true);
  const [telemetry, setTelemetry] = useState(false);
  const [dirty, setDirty] = useState(false);

  const nameError = name.trim() === "" ? "A bench needs a name." : "";
  const hostErr = host.trim() === ""
    ? "Enter a host and port."
    : !/^[\w.-]+:\d{1,5}$/.test(host.trim())
      ? "Use host:port, for example 10.0.4.17:5025."
      : "";
  const valid = nameError === "" && hostErr === "";

  return (
    <div className="page settings-page">
      <div className="page-header">
        <div className="page-heading">
          <span className="m-micro">Configure / Bench 3</span>
          <h1 className="page-title m-display">Settings</h1>
          <p className="page-subtitle">Capture defaults for this bench.</p>
        </div>
      </div>

      <div className="columns">
        <Panel index="01" title="Capture" screws>
          <TextField
            label="Bench name"
            value={name}
            onChange={(e: TextChangeEvent) => { setName(e.target.value); setDirty(true); }}
            required
            error={nameError}
          />
          <TextField
            label="Instrument address"
            value={host}
            onChange={(e: TextChangeEvent) => { setHost(e.target.value); setDirty(true); }}
            mono
            hint="host:port of the SCPI endpoint"
            error={hostErr}
          />
          <Select
            label="Sample rate"
            value={rate}
            onChange={(i: int) => {
              setRate(i === 0 ? "1000" : i === 1 ? "12000" : i === 2 ? "48000" : "96000");
              setDirty(true);
            }}
            options={[
              { value: "1000", label: "1 kHz" },
              { value: "12000", label: "12 kHz" },
              { value: "48000", label: "48 kHz" },
              { value: "96000", label: "96 kHz" },
            ]}
            hint="Higher rates need a larger buffer."
          />
          <Slider
            label="Ring buffer"
            value={buffer}
            onChange={(v: int) => { setBuffer(v); setDirty(true); }}
            min={8}
            max={256}
            step={8}
            unit=" MB"
          />
          <RadioGroup
            legend="Trigger"
            value={trigger}
            onChange={(i: int) => {
              setTrigger(i === 0 ? "free" : i === 1 ? "edge" : i === 2 ? "level" : "ext");
              setDirty(true);
            }}
            inline
            options={[
              { value: "free", label: "Free run" },
              { value: "edge", label: "Edge" },
              { value: "level", label: "Level" },
              { value: "ext", label: "External", disabled: true },
            ]}
          />
        </Panel>

        <div className="stack">
          <Panel index="02" title="Behaviour">
            <Checkbox
              label="Start capture on connect"
              checked={autoStart}
              onChange={(v: boolean) => { setAutoStart(v); setDirty(true); }}
              description="Resumes the last channel set."
            />
            <Checkbox
              label="Keep raw frames"
              checked={keepRaw}
              onChange={(v: boolean) => { setKeepRaw(v); setDirty(true); }}
            />
            <Checkbox label="Write to network share" checked={false} onChange={(v: boolean) => {}} disabled />
            <div className="divider" />
            <Switch
              label="Desktop notifications"
              checked={notify}
              onChange={(v: boolean) => { setNotify(v); setDirty(true); }}
            />
            <Switch
              label="Send anonymous usage data"
              checked={telemetry}
              onChange={(v: boolean) => { setTelemetry(v); setDirty(true); }}
            />
            <Switch label="Hardware timestamping" checked={false} onChange={(v: boolean) => {}} disabled />
          </Panel>

          <Panel index="03" title="Danger zone">
            <div className="settings-danger">
              <span className="settings-hazard" aria-hidden="true" />
              <div className="settings-danger-text">
                <span>Reset bench</span>
                <span className="note">Clears channel maps and calibration. Captures are kept.</span>
              </div>
              <Button variant="danger" onClick={onReset}>
                Reset…
              </Button>
            </div>
          </Panel>
        </div>
      </div>

      <div className="settings-savebar m-inverse">
        <div className="settings-savestate m-micro">
          <span className={`m-led ${dirty ? "m-led-warn" : "m-led-ok"}`} aria-hidden="true" />
          {dirty ? "unsaved changes" : "all changes saved"}
        </div>
        <div className="page-actions">
          <Button
            variant="secondary"
            disabled={!dirty}
            onClick={() => {
              setName("Bench 3");
              setHost("10.0.4.17:5025");
              setRate("48000");
              setBuffer(64);
              setTrigger("edge");
              setAutoStart(true);
              setKeepRaw(false);
              setNotify(true);
              setTelemetry(false);
              setDirty(false);
            }}
          >
            Revert
          </Button>
          <Button
            disabled={!dirty || !valid}
            onClick={() => {
              if (dirty && valid) {
                setDirty(false);
                onSaved();
              }
            }}
          >
            Save
          </Button>
        </div>
      </div>
    </div>
  );
}
