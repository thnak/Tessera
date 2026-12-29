// SPDX-License-Identifier: MIT

// `ColorPicker`, the inline colour chooser of the Instrument library (docs/specs/components/
// ColorPicker.md): a saturation and brightness area, a hue slider, an optional alpha slider, a preview
// with a hex field and an optional row of swatches.
//
// The value is a hex string (`#rrggbb`, or `#rrggbbaa` below full alpha). Uncontrolled it starts at
// `defaultValue`; with a non-empty `value` the caller owns it. Either way `onChange(value: string)`
// reports every change. The picker keeps hue, saturation, brightness and alpha of its own, so a hue
// is not lost at black or grey; a `value` that stops matching them replaces them.
//
// Accessibility: the box is a `group` named by `label`. The area is one focusable `slider` whose name
// carries both percentages (arrows step, Shift steps by ten, PageUp/PageDown move brightness by ten,
// Home/End move saturation to an end); hue and alpha are `slider`s with the Slider keys; the hex field
// is a `textbox` that commits on Enter or blur; the swatches are a `radiogroup` named by their colour.

import { KeyEvent, PointerEvent, TextChangeEvent, useState } from "tessera";
import { Slider } from "./primitives/Slider";

export type ColorPickerProps = {
  label: string;
  value?: string;
  defaultValue?: string;
  alpha?: boolean;
  swatches?: string[];
  disabled?: boolean;
  onChange?: (value: string) => void;
};

export function ColorPicker({
  label,
  value = "",
  defaultValue = "#3366cc",
  alpha = false,
  swatches = [],
  disabled = false,
  onChange,
}: ColorPickerProps) {
  const [own, setOwn] = useState<double[]>([]);
  const [dragging, setDragging] = useState<boolean>(false);
  const [editing, setEditing] = useState<boolean>(false);
  const [draft, setDraft] = useState<string>("");
  // The colour shown is the caller's (or the default's) until the picker holds one that matches it.
  const base = value !== "" ? value : defaultValue;
  const external = length(own) === 0 ||
    (
      value !== "" &&
        hexToHsv(value, 0) >= 0.0 &&
        hsvToHex(own[0], own[1], own[2], own[3]) !== hsvToHex(
          hexToHsv(value, 0),
          hexToHsv(value, 1),
          hexToHsv(value, 2),
          alpha ? hexToHsv(value, 3) : 100.0
        )
    );
  const hue = external ? max(hexToHsv(base, 0), 0.0) : own[0];
  const sat = external ? max(hexToHsv(base, 1), 0.0) : own[1];
  const val = external ? max(hexToHsv(base, 2), 0.0) : own[2];
  const opacity = !alpha ? 100.0 : external ? (
    hexToHsv(base, 3) >= 0.0 ? hexToHsv(base, 3) : 100.0
  ) : own[3];
  const hex = hsvToHex(hue, sat, val, opacity);
  return (
    <View
      role="group"
      aria-label={label}
      className={`tcp ${disabled ? "tcp-disabled" : "tcp-enabled"}`}
      onKeyDown={(e: KeyEvent) => {
        if (e.key === "Enter" && editing && !disabled && hexToHsv(draft, 0) >= 0.0) {
          onChange(
            hsvToHex(
              hexToHsv(draft, 0),
              hexToHsv(draft, 1),
              hexToHsv(draft, 2),
              alpha ? hexToHsv(draft, 3) : 100.0
            )
          );
          setOwn([
            hexToHsv(draft, 0),
            hexToHsv(draft, 1),
            hexToHsv(draft, 2),
            alpha ? hexToHsv(draft, 3) : 100.0,
          ]);
          setEditing(false);
        }
      }}
    >
      <View
        role="slider"
        tabIndex={0}
        aria-label={`${label} saturation ${toInt(round(sat))}%, brightness ${toInt(round(val))}%`}
        aria-disabled={disabled}
        aria-valuenow={toInt(round(sat))}
        aria-valuemin={0}
        aria-valuemax={100}
        className="tcp-area"
        style={{ "--tcp-hue": hsvToHex(hue, 100.0, 100.0, 100.0) }}
        onPointerDown={(e: PointerEvent) => {
          if (!disabled && e.width > 0 && e.height > 0) {
            setDragging(true);
            onChange(
              hsvToHex(
                hue,
                clamp(e.x / e.width, 0.0, 1.0) * 100.0,
                100.0 - clamp(e.y / e.height, 0.0, 1.0) * 100.0,
                opacity
              )
            );
            setOwn([
              hue,
              clamp(e.x / e.width, 0.0, 1.0) * 100.0,
              100.0 - clamp(e.y / e.height, 0.0, 1.0) * 100.0,
              opacity,
            ]);
          }
        }}
        onPointerMove={(e: PointerEvent) => {
          if (dragging && !disabled && e.width > 0 && e.height > 0) {
            onChange(
              hsvToHex(
                hue,
                clamp(e.x / e.width, 0.0, 1.0) * 100.0,
                100.0 - clamp(e.y / e.height, 0.0, 1.0) * 100.0,
                opacity
              )
            );
            setOwn([
              hue,
              clamp(e.x / e.width, 0.0, 1.0) * 100.0,
              100.0 - clamp(e.y / e.height, 0.0, 1.0) * 100.0,
              opacity,
            ]);
          }
        }}
        onPointerUp={() => setDragging(false)}
        onKeyDown={(e: KeyEvent) => {
          if (
            !disabled &&
              (
                e.key === "ArrowRight" ||
                  e.key === "ArrowLeft" ||
                  e.key === "ArrowUp" ||
                  e.key === "ArrowDown" ||
                  e.key === "PageUp" ||
                  e.key === "PageDown" ||
                  e.key === "Home" ||
                  e.key === "End"
              )
          ) {
            onChange(
              hsvToHex(
                hue,
                e.key === "ArrowRight" ? min(
                  sat + (e.shift ? 10.0 : 1.0),
                  100.0
                ) : e.key === "ArrowLeft" ? max(
                  sat - (e.shift ? 10.0 : 1.0),
                  0.0
                ) : e.key === "Home" ? 0.0 : e.key === "End" ? 100.0 : sat,
                e.key === "ArrowUp" ? min(
                  val + (e.shift ? 10.0 : 1.0),
                  100.0
                ) : e.key === "ArrowDown" ? max(
                  val - (e.shift ? 10.0 : 1.0),
                  0.0
                ) : e.key === "PageUp" ? min(val + 10.0, 100.0) : e.key === "PageDown" ? max(
                  val - 10.0,
                  0.0
                ) : val,
                opacity
              )
            );
            setOwn([
              hue,
              e.key === "ArrowRight" ? min(
                sat + (e.shift ? 10.0 : 1.0),
                100.0
              ) : e.key === "ArrowLeft" ? max(
                sat - (e.shift ? 10.0 : 1.0),
                0.0
              ) : e.key === "Home" ? 0.0 : e.key === "End" ? 100.0 : sat,
              e.key === "ArrowUp" ? min(
                val + (e.shift ? 10.0 : 1.0),
                100.0
              ) : e.key === "ArrowDown" ? max(
                val - (e.shift ? 10.0 : 1.0),
                0.0
              ) : e.key === "PageUp" ? min(val + 10.0, 100.0) : e.key === "PageDown" ? max(
                val - 10.0,
                0.0
              ) : val,
              opacity,
            ]);
          }
        }}
      >
        <View className="tcp-area-top" style={{ flexGrow: 100.0 - val }}></View>
        <View className="tcp-area-row">
          <View className="tcp-area-rest" style={{ flexGrow: sat }}></View>
          <View className="tcp-thumb"></View>
          <View className="tcp-area-rest" style={{ flexGrow: 100.0 - sat }}></View>
        </View>
        <View className="tcp-area-bottom" style={{ flexGrow: val }}></View>
      </View>
      <Slider
        label={`${label} hue`}
        max={359}
        controlled={true}
        value={toInt(round(hue))}
        disabled={disabled}
        className="tcp-hue"
        onChange={(next: int) => {
          onChange(hsvToHex(toFloat(next), sat, val, opacity));
          setOwn([toFloat(next), sat, val, opacity]);
        }}
      >
        <View className="tcp-area-rest" style={{ flexGrow: hue }}></View>
        <View className="tcp-thumb"></View>
        <View className="tcp-area-rest" style={{ flexGrow: 359.0 - min(hue, 359.0) }}></View>
      </Slider>
      {alpha && (
        <View className="tcp-alpha-row" style={{ "--tcp-color": hsvToHex(hue, sat, val, 100.0) }}>
          <Slider
            label={`${label} alpha`}
            controlled={true}
            value={toInt(round(opacity))}
            disabled={disabled}
            className="tcp-alpha"
            onChange={(next: int) => {
              onChange(hsvToHex(hue, sat, val, toFloat(next)));
              setOwn([hue, sat, val, toFloat(next)]);
            }}
          >
            <View className="tcp-area-rest" style={{ flexGrow: opacity }}></View>
            <View className="tcp-thumb"></View>
            <View className="tcp-area-rest" style={{ flexGrow: 100.0 - opacity }}></View>
          </Slider>
        </View>
      )}
      <View className="tcp-value">
        <View className="tcp-preview" aria-hidden={true} style={{ backgroundColor: hex }}></View>
        <TextInput
          className="tcp-hex"
          aria-label={`${label} hex`}
          aria-invalid={editing && hexToHsv(draft, 0) < 0.0}
          value={editing ? draft : hex}
          disabled={disabled}
          aria-disabled={disabled}
          onChange={(e: TextChangeEvent) => {
            setEditing(true);
            setDraft(e.value);
          }}
          onBlur={() => {
            if (editing && !disabled && hexToHsv(draft, 0) >= 0.0) {
              onChange(
                hsvToHex(
                  hexToHsv(draft, 0),
                  hexToHsv(draft, 1),
                  hexToHsv(draft, 2),
                  alpha ? hexToHsv(draft, 3) : 100.0
                )
              );
              setOwn([
                hexToHsv(draft, 0),
                hexToHsv(draft, 1),
                hexToHsv(draft, 2),
                alpha ? hexToHsv(draft, 3) : 100.0,
              ]);
            }
            setEditing(false);
          }}
        />
      </View>
      {length(swatches) > 0 && (
        <View
          role="radiogroup"
          aria-label={`${label} swatches`}
          focusGroup="horizontal"
          className="tcp-swatches"
        >
          {swatches.map((swatch) => (
            <View
              key={swatch}
              role="radio"
              tabIndex={0}
              aria-label={swatch}
              aria-checked={hex === hsvToHex(
                hexToHsv(swatch, 0),
                hexToHsv(swatch, 1),
                hexToHsv(swatch, 2),
                alpha ? hexToHsv(swatch, 3) : 100.0
              )}
              aria-disabled={disabled}
              className="tcp-swatch"
              style={{ backgroundColor: swatch }}
              onClick={() => {
                if (!disabled && hexToHsv(swatch, 0) >= 0.0) {
                  onChange(
                    hsvToHex(
                      hexToHsv(swatch, 0),
                      hexToHsv(swatch, 1),
                      hexToHsv(swatch, 2),
                      alpha ? hexToHsv(swatch, 3) : 100.0
                    )
                  );
                  setOwn([
                    hexToHsv(swatch, 0),
                    hexToHsv(swatch, 1),
                    hexToHsv(swatch, 2),
                    alpha ? hexToHsv(swatch, 3) : 100.0,
                  ]);
                  setEditing(false);
                }
              }}
            ></View>
          ))}
        </View>
      )}
    </View>
  );
}
