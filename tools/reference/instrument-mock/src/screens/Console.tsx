// SPDX-License-Identifier: MIT

// The hero panel: a light control deck of three numbered units (an LCD preset display with step keys,
// a power key with LED, big knobs, a coupling switch and a level meter) joined by scalloped notches to
// a dark macro band of small knobs on connector trees. Built from the same parts as the rest of the
// mock; its own drawing (notches, trees, grilles) is in console.css.
// Port notes: `number` becomes `float`; the top-level `presets` map and `notches` list become literal
// prop arrays/static elements (top-level constants do not resolve in values yet); the local `step`
// helper call in the LCD buttons becomes two inline setters (a handler may only call setters/ref
// operations and pure functions); `String(...).padStart` is dropped; macro knobs are static (nested
// groups state update with computed keys is not in the subset) and `format` callbacks are replaced by
// `precision`/`unit` on Knob.
import { useState } from "react";
import { Knob } from "../components/Knob";
import { Meter } from "../components/Meter";
import { Segmented } from "../components/Segmented";
import "./console.css";

export type Preset = { name: string; kind: string };

function Lcd({ presets }: { presets: Preset[] }) {
  const [i, setI] = useState(0);
  return (
    <div className="tconsole-lcdrow">
      <div className="tconsole-lcd m-well m-chamfer" aria-live="polite">
        <span className="tconsole-lcd-name mono m-glow">{presets[i].name}</span>
        <div className="tconsole-lcd-meta m-micro">
          <span>{presets[i].kind}</span>
          <span>{`${i + 1}/${presets.length}`}</span>
        </div>
      </div>
      <button
        type="button"
        className="tconsole-step m-raised"
        aria-label="Previous preset"
        onClick={() => setI((i - 1 + presets.length) % presets.length)}
      >
        <span className="tconsole-tri tconsole-tri-left" aria-hidden="true" />
      </button>
      <button
        type="button"
        className="tconsole-step m-raised"
        aria-label="Next preset"
        onClick={() => setI((i + 1) % presets.length)}
      >
        <span className="tconsole-tri" aria-hidden="true" />
      </button>
    </div>
  );
}

function Head({
  index,
  title,
  on,
  setOn,
}: {
  index: string;
  title: string;
  on: boolean;
  setOn: (value: boolean) => void;
}) {
  return (
    <div className="tconsole-head">
      <span className="m-index">{index}</span>
      <h3 className="tconsole-title m-display">{title}</h3>
      <span className="m-engrave" aria-hidden="true" />
      <button
        type="button"
        className="tconsole-power"
        aria-label={`${title} power`}
        aria-pressed={on}
        onClick={() => setOn(!on)}
      >
        <svg className="tconsole-power-glyph" viewBox="0 0 24 24" aria-hidden="true">
          <path d="M12 3v8" />
          <path d="M6.4 6.6a8 8 0 1 0 11.2 0" />
        </svg>
        <span className={`tconsole-power-led m-led ${on ? "m-led-warn" : ""}`} aria-hidden="true" />
      </button>
    </div>
  );
}

export type Macro = { label: string; value: float };

function MacroGroup({ name, macros, seam = false }: { name: string; macros: Macro[]; seam?: boolean }) {
  return (
    <div className={`tconsole-group tconsole-group-${macros.length} ${seam ? "tconsole-group-seam" : ""}`} role="group" aria-label={name}>
      <span className="tconsole-group-name m-micro">{name}</span>
      <span className="tconsole-stem" aria-hidden="true" />
      <span className="tconsole-node" aria-hidden="true" />
      <div className="tconsole-macros">
        {macros.map((m, i) => (
          <div key={m.label} className="tconsole-macro">
            <span
              className={`tconsole-branch tconsole-branch-${i === 0 ? "first" : i === macros.length - 1 ? "last" : "mid"}`}
              aria-hidden="true"
            />
            <Knob size="sm" label={m.label} value={m.value} />
          </div>
        ))}
      </div>
    </div>
  );
}

export function Console() {
  const [inputOn, setInputOn] = useState(true);
  const [filterOn, setFilterOn] = useState(true);
  const [outputOn, setOutputOn] = useState(false);
  const [gain, setGain] = useState<float>(3);
  const [cutoff, setCutoff] = useState<float>(4.2);
  const [q, setQ] = useState<float>(0.7);
  const [mix, setMix] = useState<float>(80);
  const [coupling, setCoupling] = useState("dc");

  return (
    <section className="tconsole" aria-label="Signal console">
      <div className="tconsole-deck">
        <span className="tconsole-grille tconsole-grille-l m-grille" aria-hidden="true" />
        <span className="tconsole-grille tconsole-grille-r m-grille" aria-hidden="true" />
        <div className="tconsole-unit">
          <Head
            index="01"
            title="Input"
            on={inputOn}
            setOn={(v: boolean) => setInputOn(v)}
          />
          <Lcd
            presets={[
              { name: "bus-a/pressure", kind: "SOURCE" },
              { name: "bus-a/temp", kind: "SOURCE" },
              { name: "bus-b/strain-04", kind: "SOURCE" },
            ]}
          />
          <div className="tconsole-controls">
            <div className="tconsole-switch">
              <span className="m-micro">Coupling</span>
              <Segmented
                label="Coupling"
                vertical
                value={coupling}
                onChange={(i: int) => setCoupling(i === 0 ? "dc" : "ac")}
                options={[
                  { value: "dc", label: "DC" },
                  { value: "ac", label: "AC" },
                ]}
              />
            </div>
            <Knob
              label="Gain"
              value={gain}
              onChange={(v: float) => setGain(v)}
              min={-12}
              max={12}
              step={0.5}
              precision={1}
              unit=" dB"
            />
          </div>
        </div>
        <div className="tconsole-unit tconsole-unit-wide tconsole-unit-seam">
          <Head
            index="02"
            title="Filter"
            on={filterOn}
            setOn={(v: boolean) => setFilterOn(v)}
          />
          <Lcd
            presets={[
              { name: "Low-pass 2nd", kind: "RESPONSE" },
              { name: "Band-pass", kind: "RESPONSE" },
              { name: "Notch 50 Hz", kind: "RESPONSE" },
            ]}
          />
          <div className="tconsole-controls">
            <Knob
              label="Cutoff"
              value={cutoff}
              onChange={(v: float) => setCutoff(v)}
              min={0.1}
              max={20}
              step={0.1}
              precision={1}
              unit=" kHz"
            />
            <Knob
              label="Q"
              value={q}
              onChange={(v: float) => setQ(v)}
              min={0.5}
              max={10}
              step={0.1}
              precision={1}
            />
          </div>
        </div>
        <div className="tconsole-unit tconsole-unit-seam">
          <Head
            index="03"
            title="Output"
            on={outputOn}
            setOn={(v: boolean) => setOutputOn(v)}
          />
          <Lcd
            presets={[
              { name: "Ring buffer", kind: "SINK" },
              { name: "CSV stream", kind: "SINK" },
            ]}
          />
          <div className="tconsole-controls">
            <Knob
              label="Mix"
              value={mix}
              onChange={(v: float) => setMix(v)}
              ends={["DRY", "WET"]}
              unit="%"
            />
            <Meter label="Output level" left={0.72} right={0.86} />
          </div>
        </div>
      </div>
      <div className="tconsole-band m-inverse">
        <svg className="tconsole-notch tconsole-n1" viewBox="0 0 64 20" aria-hidden="true">
          <path d="M0 0H64C50 0 41 3 36 14Q32 21 28 14C23 3 14 0 0 0Z" />
        </svg>
        <svg className="tconsole-notch tconsole-n2" viewBox="0 0 64 20" aria-hidden="true">
          <path d="M0 0H64C50 0 41 3 36 14Q32 21 28 14C23 3 14 0 0 0Z" />
        </svg>
        <svg className="tconsole-notch tconsole-n3" viewBox="0 0 64 20" aria-hidden="true">
          <path d="M0 0H64C50 0 41 3 36 14Q32 21 28 14C23 3 14 0 0 0Z" />
        </svg>
        <MacroGroup
          name="A · Trim"
          macros={[
            { label: "Offset", value: 35.0 },
            { label: "Scale", value: 55.0 },
            { label: "Bias", value: 70.0 },
          ]}
        />
        <MacroGroup
          seam
          name="B · Shape"
          macros={[
            { label: "Rise", value: 62.0 },
            { label: "Fall", value: 20.0 },
            { label: "Hold", value: 45.0 },
            { label: "Decay", value: 75.0 },
          ]}
        />
        <MacroGroup
          seam
          name="C · Output"
          macros={[
            { label: "Limit", value: 30.0 },
            { label: "Dither", value: 55.0 },
            { label: "Fade", value: 40.0 },
          ]}
        />
      </div>
    </section>
  );
}
