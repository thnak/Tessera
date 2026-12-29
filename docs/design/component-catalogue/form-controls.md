# Form Controls

Inputs, their shared field shell, and value-selection controls. One family contract owns
sizing, end lanes and validation presentation.

Part of the [component catalogue](README.md). Columns: the Astryx public name, the
package it ships in (`core`, `charts`, `richtext`, `vega`, or the experimental `lab`),
its named anatomy parts, and the Tessera component that fills the role today.

| Component | Package | Anatomy (named parts) | Tessera |
|---|---|---|---|
| `Calendar` | core | Calendar root; Month header; Day grid; Day button; Range band; Range preview band; Selected day; Today marker | Built — Calendar |
| `CheckboxInput` | core | Checkbox; Label; Description; Status message | Built — Checkbox |
| `CheckboxList` | core | Group; Group label; Description; Options list; Option row; Checkbox; Option label; Option description; End content; Spinner; Status message | Built — CheckboxList |
| `CircleCheckIndicator` | lab | — | Built — CircleCheckIndicator |
| `CodeEditor` | lab | — | Planned (post-V1) |
| `ComplexSelector` | core | Field; Trigger; Icon-rendered start icon; Caller-rendered start content; Indicator icon; Popup | Built — ComplexSelector (record options from a literal, a state or a derived list, ADR-134; no start icon) |
| `DateInput` | core | Label; Text input; Calendar icon; Calendar popover; Clear button; Status message | Built — DatePicker |
| `DateRangeInput` | core | Label; Field surface; Trigger button; Calendar icon; Calendar popover; Touch sheet frame; Preset sidebar; Preset button; Clear button; Status message | Built — DateRangePicker |
| `DateTimeInput` | core | Label; Segment row; Date input; Calendar icon; Date picker; Time input; Clock icon; Time options popover; Time option; Clear button; Status message | Built — DateTimePicker |
| `EmojiPicker` | lab | Search; Groups; Emoji; Preview | Planned |
| `Field` | core | Container; Label; Ordinary description; Horizontal-label description; Control slot; Status message; Input status icon; Input clear button; Input clear icon; Optional/Required indicator; Label tooltip trigger; Label tooltip surface | Built — Field |
| `FieldStatus` | core | Message box; Detached icon; Message text | Built — FieldStatus (multi-root, ADR-133; no detached icon) |
| `FileInput` | core | Label; Description; Drop zone; Upload icon; Placeholder; File name display; Clear button; Spinner; Status message | Built (partial) — FileInput (shell; picker service #1247 landed, component wiring open) |
| `Indicator` | core | Chrome (checkbox, radio); State mark | Built — Indicator |
| `InputGroup` | core | Label; Prefix addon; Input; Suffix addon; Status message | Built — InputGroup |
| `ListInput` | lab | Label and description; First-record field labels; Record fields; Remove action; Reorder handle; Reorder-mode hint; Empty state; Add action; Validation messages | Built (partial) — ListInput (single-field records) |
| `MultiSelector` | core | Field; Trigger; Icon-rendered start icon; Caller-rendered start content; Trigger clear button; Status icon; Indicator icon; Search row; Search icon; Search clear button; Option row; Option checkbox indicator; Option divider; Section heading; Empty state; Pointer popup; Touch sheet heading; Touch sheet | Built (partial) — MultiSelector (search row, controlled value and aria-multiselectable built; automatic sheet selection is caller-chosen) |
| `NumberInput` | core | Label; Description; Icon; Placeholder; Number steppers | Built — NumberInput |
| `PowerSearch` | core | Label; Filter tokens; Search input; Filter editor; Clear all; End content; Sheet trigger and sheets | Built (partial) — PowerSearch (typed filter editor, end content, defaultValue, record token list and controlled value built; automatic sheet selection is caller-chosen and controlled text waits on #1091) |
| `RadioList` | core | Group label; Description; Options; Status message | Built — RadioGroup; `RadioOptions` owns a string value |
| `RichTextEditor` | richtext | — | Planned (post-V1) |
| `SelectableCardGroup` | core | — | Built — SelectableCardGroup |
| `Selector` | core | Field; Trigger; Icon-rendered start icon; Caller-rendered start content; Trigger clear button; Status icon; Indicator icon; Search row; Search icon; Search clear button; Option row; SelectorOption-rendered content; Bare caller-rendered option content; Option selection indicator; Option divider; Section heading; Empty state; Pointer popup; Touch sheet heading; Touch sheet | Built — Select; Selector |
| `Slider` | core | Label; Description; Slider; Interactive control; Track; Filled range; Tick mark; Mark label; Thumb; Value display; Value tooltip; Status message | Built — Range / RangeSlider |
| `Switch` | core | Field; Track; Thumb; Label; Description; Spinner; Status message | Built — Switch |
| `TextArea` | core | Label; Description; Input container; Text area; Placeholder; Start icon; Custom start content; Spinner; Status icon; Character counter; Field status message; Tooltip status message | Built — TextAreaField |
| `TextInput` | core | Label; Description; Start icon; Placeholder; Clear button; Spinner; Status icon | Built — TextField |
| `TimeInput` | core | Clock icon; Time control; Clear button; Status icon; Spinner | Built — TimePicker |
| `Tokenizer` | core | Label; Token chips; Search input; Dropdown menu; Spinner; End content; Clear button; Status icon | Built (partial) — Tokenizer (suggestion tokens, end content; no status icon) |
| `TransferList` | core | Search; Selected and available sections; Row actions; Reorder hint; Bulk actions; Live announcements | Built (partial) — TransferList (ordered Selected column, reorder controls, controlled value, per-row disabled and data-supplied action/reorder icons built; no drag reorder) |
| `TransferListSelector` | core | Field label and description; Selector trigger; Transfer list; Apply and Cancel footer | Built — TransferListSelector |
| `Typeahead` | core | Field; Input surface; Icon-rendered start icon; Caller-rendered start content; Selected token; Spinner; Clear button; Status icon; Popup surface; Dropdown; Empty state; Result row; Default item content; Caller-rendered item content; Result group heading; Selected result state | Built (partial) — Typeahead (opens on ArrowDown; result group headings from `groups`, ADR-134) |
