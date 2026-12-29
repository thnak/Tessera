# QRCode

A component spec in the [template](_template.md) format (ADR-064 item 4). A QRCode draws the QR symbol (ISO/IEC 18004) of a string. It is a stage-3 component of [component-library.md](../../design/component-library.md) section 8.

```text
component: QRCode
family: Content
tier: 5
status: current
implementation: complete, packages/tessera-ui/QRCode.tsx and src/ui/qr/
verified_by: [qr_code, library_behaviour_feedback, tests/golden/gallery/feedback_light.png]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `value`, `label`, `level`, `size`, `tooLongLabel` | section 3 |
| Behavior | Re-encodes when `value` or `level` changes | FR1 to FR4 |
| Accessibility | A named `img`; the value is not exposed | AR1 |
| Themeability | Dark on white in every theme; two override variables | section 6 |
| Compatibility | A prop, size or part name is never removed in a minor release | section 10 |

## 2. Intent and ownership

A QR symbol hands a link or token to a phone.

- **Owns:** the encoding, the quiet zone, the colours a scanner needs.
- **Does not own:** what the value means, and scanning (the QRScanner component of stage 6).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `value` | string | required | The text to encode, as UTF-8 bytes (numeric and alphanumeric modes when they fit) | Too long shows `tooLongLabel`; empty shows an empty box |
| `label` | text | required | Accessible name: say where the code leads | n/a |
| `level` | `L`, `M`, `Q`, `H` | `M` | Error correction, about 7, 15, 25, 30 % | Reads as `M` |
| `size` | `sm` (96px), `md` (160px), `lg` (256px) | `md` | Side of the box | No size class |
| `tooLongLabel` | text | English default | Shown when no symbol holds the value | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The symbol MUST be the smallest version that holds the value at the level (the level is raised when it costs no version). | Fewer modules scan better |
| FR2 | The path MUST keep a four-module quiet zone. | ISO/IEC 18004 |
| FR3 | A value that no version holds MUST show the message, never a truncated symbol. | A wrong code is worse than none |
| FR4 | Encoding MUST be deterministic. | Goldens and caching |

| State | Carried by | Painted by |
|---|---|---|
| symbol | a `Path` | ink on paper |
| too long | the message text | `.tqr-message` |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The root is an `img` named by `label`; the encoded value is not put in the accessibility tree (it may be a secret). | WCAG 1.1.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tqr` | target | The paper box |
| `tqr-code` | target | The symbol path |
| `tqr-message` | target | The too-long text |

- **Variables:** `--tqr-paper` (`#ffffff`), `--tqr-ink` (`#000000`). These defaults are literal colours on purpose: scanners need a dark symbol on a light ground, so theme colour roles must not apply.
- **Tokens read:** radius, spacing and label type.

## 7. Relationships

`qrPath(value, level)` is a built-in pure function ([ir-v1-expr](../ir-v1-expr.md) section 4.2) over `tessera::ui::qr_path`; the symbol is drawn by one `Path` with a computed `d`. The encoder is Project Nayuki qrcodegen ([dependencies](../dependencies.md)).

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR3 | `qr_code` | reference matrix, capacity limits, finder patterns, path against matrix | a module differs |
| FR4 | `qr_code`, gallery golden | n/a | pixel or matrix change |
| AR1 | `library_behaviour_feedback` | value changed, emptied | role or name missing |

## 9. Current state

Implemented. The rendered gallery goldens were decoded once with zxing-cpp; that check is not part of CI. No logo overlay, ECI segments or structured append.

## 10. Decisions and open questions

- DEC1: a third-party encoder (MIT, static) instead of an own one.
- DEC2: one rectangle per horizontal run of modules.
