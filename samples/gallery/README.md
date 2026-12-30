# gallery

The component gallery and the native parity page (`--page form` paints `FormPage.tsx` with the engine).
It has several screens (`Gallery`, `DashPage`, `FormPage`, `SafeAreaPage`, `SwatchPage`: every colour token of a theme, painted with the bundled Plex font pack; `ListsPage`: the `ul`/`ol` markers and inline `sub`/`sup`/`small`; `TablesPage`: the `table` tags with spans, collapsed borders and fixed layout; `TagsPage`: `input` checkbox/radio/range, `progress`, `meter` and `details` written as lowercase tags; `DialogPage` (`--page dialog`): the `<dialog>` tag lowered onto the library `Dialog`, opened by a View trigger (`gallery_dialog_runtime`, `dialog_<theme>` goldens); `WidgetsPage`: horizontal and vertical Tabs, IconButton, Link, Chip (one removable), warning/danger/success Banners and EmptyState; `InputsPage`: TextField, TextAreaField and List; `DataGridPage` (`--page datagrid`): the DataGrid parts (a paged sortable grid with selection and resize, a compact VirtualList grid, the empty and loading grids; `gallery_datagrid_runtime`), `WaveCPage` (`--page wavec`): Dialog, AlertDialog, Popover, Tooltip, Menu, Select, ComboBox, Toast, Calendar and DatePicker, which open on the window's overlay host), so it deliberately has no `tessera.json`: a project names one entry, and without one the Studio offers the screens as a choice
and copies `packages/tessera-ui/Button.tsx` next to them the way `CMakeLists.txt` does for the native build.

The catalogue pages show every library component the pages above do not, by theme:

- `ContentPage` (`--page content`): Code, Kbd, Label, Citation, LineClamp, Blockquote, MetadataList, CodeBlock, Timestamp, Timer, Thumbnail, AspectRatio, AvatarGroup and the MediaTheme and SyntaxTheme scopes.
- `LayoutPage` (`--page layout`): AppBar, Layout, Grid, Center, TwoPane, Resizable, ScrollableArea, OverflowList, ButtonGroup, Item, Indicator and CircleCheckIndicator.
- `FieldsPage` (`--page fields`): Form, Field, InputGroup, NumberInput, PasswordInput, SearchInput, Selector, Typeahead, Tokenizer, ListInput, FileInput, CheckboxList, ToggleButton, ClickableCard, SelectableCard and SelectableCardGroup.
- `NavigationPage` (`--page navigation`): TopNav (composed and overflowing), MobileNav, NavHeadingMenu, NavIcon, Outline, TabBarMoreList, ScrollSpy, Carousel and PageControl.
- `OverlaysPage` (`--page overlays`): DropdownMenu, MoreMenu, ContextMenu, HoverCard, InfoTip, Drawer, BottomSheet, BottomSheetSwitcher, Lightbox, Tour, ToastRegion and ToastRegionBottom.
- `MarkdownPage` (`--page markdown`): the `Markdown` intrinsic with its block and inline kinds.
- `SortablePage` (`--page sortable`): Sortable and Kanban with the page applying each move; `library_sortable` compiles the same page and drives it by pointer and keyboard.
- `FilesPage` (`--page files`): Dropzone and FileInput; `gallery_files_runtime` drops files on them and answers their file dialogs.
- `ChoicesPage` (`--page choices`): the inputs and selectors that hand their caller a string: RadioOptions, Link under a LinkProvider, Typeahead, Tokenizer, ListInput and a controlled PowerSearch; `gallery_choices_runtime` drives it by pointer and keyboard.
- `ShellPage` (`--page shell`): MenuBar, SplitButton, FloatingActionButton and StatusBar laid out as a window; `gallery_shell_runtime` drives it by pointer and keyboard.
- `MarksPage` (`--page marks`): ChartSwatch, ChartErrorBar, ChartCandlestick, CapsuleStatus, the SankeyChart surface and the Map frame.

Adding one is a name in `_gallery_catalogue_page_names` (`CMakeLists.txt`), its components and sheets in the two lists
under it, the sheets in `resources.cpp` and a row in `page_table.hpp`. `gallery_catalogue_runtime` drives them headless
and the `<page>_*` goldens pin their look. Limits: the pictures (`assets/images.manifest`) draw on the native build only, because the web app driver has no image stack; `FileInput` has no OS file picker, so the page fakes the pick; `Map` shows its frame only, because no build has a surface host for `MapView` (Map.md section 9).

`InstrumentPage` (`--page instrument`, #1885) ports the Controls screen of
`tools/reference/instrument-mock` on top of the material layer: `instrument-material.theme.json` is a
separate theme asset with the same ids and core tokens as `instrument.theme.json` plus the mock's
proposed `--mat-*` recipes (so Instrument core keeps its flat look, #1152), and the sheets
`material.css` (the raised/plate/recess/well/engrave/inverse recipes), `instrument.css` (the page,
panel, key, matrix and type styles) and `instrument-controls.css` (the fields, selection controls,
instrument parts and token grid; both sheets scoped to `.ip-page`) paint it. Four modules assemble
the page: `InstrumentPage.tsx` (header, panel 01 Button, panel 05 Type), `InstrumentInputPanels.tsx`
(02 Text input, 03 Selection), `InstrumentPartsPanel.tsx` (04 Instrument parts) and
`InstrumentTokenPanel.tsx` (06 Colour tokens), the last two in the mock's two-up columns. The
controls are the library components restyled page-locally; the forced-state matrix and the dark key
use the existing `variant` fallback (an unknown variant passes through as `tbtn-<variant>`), not a
library API. Two captured frames settle the Select and Range first layout (the golden and parity
flags pass `--frames 2`), and the page is 1280x2800. Its goldens are `instrument_light`,
`instrument_dark` and `instrument_high_contrast`, and the Chrome twin is
`tools/parity/instrument.html` (`python -B scripts/ci/parity_gate.py --page instrument`, 0.18 %
structure). Known gaps, recorded on #1885: no Knob component (the mock's Dial/Macro knob is omitted
rather than approximated); `TextField` has no `forceFocus`/`mono` and `Select` no visible label or
inline listbox, so the page fakes those states with its own wrappers; the library `Meter` is one
horizontal bar, not the mock's two-column L/R LEDs; the screw slot is a pseudo-element the engine
does not materialise.

On the web (issue #1023) the same pages are the `gallery_web` target of the `wasm-webgpu` preset: `web_main.cpp` runs
them on the web app driver, and the page, theme and density come from the URL query
(`?page=form&theme=instrument-dark`). See [web-target.md](../../docs/design/web-target.md).

An overlay page (`wavec`) mounts after the window's `AppHost` exists: `Scene::mount_overlays` provides the host's
`OverlayHost` as the `OverlayService` and mounts the page over it (`main.cpp` capture and window drivers, `web_main.cpp`),
and unmounts it before the window dies. `gallery_wavec_runtime_tests` (`wavec_*_tests.cpp`) runs the wave C components
headless over the same stylesheets and checks open/close, focus, dismissal, keyboard and the toast timer; the
`wavec_*` lavapipe goldens show one overlay open (Dialog and Toast are not golden cases: their triggers are library
Buttons, which press through a behavior binding the capture driver does not attach).
