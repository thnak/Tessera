# SPDX-License-Identifier: MIT

# Gallery skeleton (issue #239, ADR-047 item 10), native lane. The page is generated at build time
# from Gallery.tsx and the library Button by the host-built codegen CLI (host-only, like the
# compiler demo), so the gallery always shows the Button that ships.
#
# One codegen path (ADR-040, issue #219): the CLI writes the generated `<Component>.g.hpp` bases and
# scaffolds the developer `<Component>.hpp/.cpp` classes once. Every component here has no `bind::`
# region, so the scaffolded classes are empty; the page drives them through the base API
# (`build`/`mount`/`attach_scheduler`).
set(_gallery_gen ${CMAKE_CURRENT_BINARY_DIR}/generated)
set(_gallery_button ${PROJECT_SOURCE_DIR}/packages/tessera-ui/Button.tsx)
set(_gallery_safe_area ${PROJECT_SOURCE_DIR}/packages/tessera-ui/SafeArea.tsx)
set(_gallery_icon ${PROJECT_SOURCE_DIR}/packages/tessera-ui/Icon.tsx)
set(_gallery_controls
    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/Switch.tsx
    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/Checkbox.tsx
    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/Radio.tsx
    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/RadioGroup.tsx)
set(_gallery_display
    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/Badge.tsx
    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/StatusDot.tsx
    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/Divider.tsx
    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/Card.tsx
    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/Avatar.tsx
    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/Skeleton.tsx
    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/Spinner.tsx)
set(_gallery_charts
    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/AreaChart.tsx
    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/Chart.tsx
    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/DonutChart.tsx
    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/PieChart.tsx
    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/BarChart.tsx
    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/ChartAxisX.tsx
    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/ChartAxisY.tsx
    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/ChartGrid.tsx
    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/ChartLegend.tsx
    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/LineChart.tsx
    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/Sparkline.tsx)
set(_gallery_foundations
    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/Heading.tsx
    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/VisuallyHidden.tsx
    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/Stack.tsx
    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/Spacer.tsx)
set(_gallery_tags
    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/RadioOptions.tsx
    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/Range.tsx
    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/ProgressBar.tsx
    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/Meter.tsx
    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/Details.tsx)
set(_gallery_widget_names Tabs Tab TabPanel IconButton Link Chip Banner EmptyState TextField
    TextAreaField FieldLabel FieldStatus List ListItem
    Accordion AccordionItem Section Breadcrumb BreadcrumbItem Pagination PaginationPage Stepper Step Timeline TimelineItem Stat Descriptions DescriptionItem Gauge Table TableRow TableCell TableHeadCell Tree TreeItem TreeLeaf Toolbar ToolbarGroup ToolbarSeparator Sidebar SidebarItem SidebarGroup BottomNavigation BottomNavigationItem Rating RangeSlider PinInput FieldSet ValidationSummary CopyButton
    Dialog DialogHeroHeader AlertDialog Popover Tooltip Menu MenuItem MenuGroup MenuSeparator Select SelectOption SegmentedControl ComboBox MultiSelector MultiSelectorOption ComplexSelector ComplexSelectorOption CommandPalette CommandItem Toast ToastCard ToastRegion ToastRegionBottom Calendar CalendarMonth CalendarRow CalendarDay MonthGrid YearGrid CalendarPresets CalendarPresetItem DatePicker PowerSearch PowerSearchToken PowerSearchTokens PowerSearchEditor TransferList TransferListRow TransferListSelector
    RangeDay RangeRow RangeMonth RangeCalendar DateRangePicker TimeCell TimeColumn TimePanel TimePicker DateTimePicker MonthPicker MonthPickerRow MonthPickerCell YearPicker YearPickerRow YearPickerCell WeekStrip WeekStripDay HeatmapCalendar HeatmapColumn HeatmapCell BannerCalendar BannerSlide AgendaCalendar AgendaRow AgendaDay AgendaDot AgendaItem Countdown
    DataGrid DataGridHeader DataGridHeadCell DataGridRow DataGridCell DataGridNavRow DataGridNavCell DataGridScroll)
# The catalogue pages (every library component no other page shows), one file per theme. A page named here
# is copied, generated and compiled; its components and sheets go in the two lists below, its row in
# page_table.hpp. scripts/check_sample_outputs.py reads the same lists.
set(_gallery_catalogue_page_names ContentPage LayoutPage FieldsPage NavigationPage OverlaysPage MarksPage
    MarkdownPage FormTagsPage ChoicesPage DataViewsPage
    DataViewsTreeRow PickersPage
    SortablePage ShellPage FeedbackPage FilesPage)
set(_gallery_catalogue_components
    AspectRatio AvatarGroup Blockquote Citation Code CodeBlock HoverCard Kbd Label LineClamp
    MediaTheme MetadataItem MetadataList SyntaxTheme Thumbnail Timer Timestamp AppBar ButtonGroup
    Center CircleCheckIndicator Grid Indicator Item Layout OverflowList Resizable ScrollableArea
    ToggleButton TwoPane CheckboxList ClickableCard Field FileInput Form InputGroup ListInput
    ListInputRow NumberInput PasswordInput SearchInput SelectableCard SelectableCardGroup Selector
    Tokenizer TokenizerToken Typeahead Carousel MobileNav NavHeadingMenu NavHeadingMenuItem
    NavIcon Outline OutlineItem PageControl PageControlDot ScrollSpy TabBarMoreItem TabBarMoreList
    TopNav TopNavFlex TopNavItem BottomSheet BottomSheetSwitcher ContextMenu Drawer DropdownMenu
    InfoTip Lightbox MoreMenu Tour CapsuleStatus ChartCandlestick ChartErrorBar ChartSwatch Map
    SankeyChart HtmlSelect HtmlDateInput HtmlTimeInput HtmlFileInput
    TreeTable TreeTableRow TreeTableLeaf PropertyGrid PropertyGroup PropertyRow Masonry ColorPicker
    Sortable SortableItem Kanban KanbanColumn KanbanCard
    MenuBar MenuBarMenu MenuBarRow StatusBar StatusBarItem SplitButton FloatingActionButton
    InfiniteScroll PullToRefresh QRCode AnimatedIcon Dropzone)
set(_gallery_catalogue_css
    aspect-ratio.css avatar-group.css blockquote.css citation.css code.css codeblock.css
    hovercard.css kbd.css label.css line-clamp.css media-theme.css metadata-list.css
    syntax-theme.css thumbnail.css timer.css timestamp.css app-bar.css button-group.css center.css
    circle-check.css grid.css indicator.css item.css page-layout.css overflow-list.css
    resizable.css scrollable-area.css two-pane.css checkbox-list.css card-action.css
    file-input.css input-group.css list-input.css number-input.css selector.css tokenizer.css
    typeahead.css carousel.css mobile-nav.css nav-heading-menu.css nav-icon.css outline.css
    page-control.css scroll-spy.css tab-bar-more-list.css top-nav.css bottomsheet.css
    bottomsheet-switcher.css drawer.css info-tip.css lightbox.css tour.css chart-marks.css
    live-capsule.css map.css markdown.css tree-table.css property-grid.css masonry.css
    color-picker.css sortable.css kanban.css menubar.css statusbar.css splitbutton.css fab.css
    infinite-scroll.css pull-to-refresh.css qrcode.css icons/animated-icons.css dropzone.css)
list(APPEND _gallery_widget_names ${_gallery_catalogue_components})
set(_gallery_catalogue_pages)
set(_gallery_catalogue_srcs)
set(_gallery_catalogue_outputs)
foreach (_name IN LISTS _gallery_catalogue_page_names)
    list(APPEND _gallery_catalogue_pages ${CMAKE_CURRENT_SOURCE_DIR}/${_name}.tsx)
    list(APPEND _gallery_catalogue_srcs ${_gallery_gen}/src/${_name}.tsx)
    list(APPEND _gallery_catalogue_outputs
        ${_gallery_gen}/${_name}.g.hpp ${_gallery_gen}/${_name}.hpp ${_gallery_gen}/${_name}.cpp)
endforeach ()
set(_gallery_widgets)
set(_gallery_widget_outputs)
set(_gallery_widget_srcs)
foreach (_name IN LISTS _gallery_widget_names)
    list(APPEND _gallery_widgets ${PROJECT_SOURCE_DIR}/packages/tessera-ui/${_name}.tsx)
    list(APPEND _gallery_widget_srcs ${_gallery_gen}/src/${_name}.tsx)
    list(APPEND _gallery_widget_outputs
        ${_gallery_gen}/${_name}.g.hpp ${_gallery_gen}/${_name}.hpp ${_gallery_gen}/${_name}.cpp)
endforeach ()
# The widget stylesheets, read by resources.cpp from one directory (the web build preloads them at
# /gallery under the same names).
set(_gallery_widget_css tabs.css iconbutton.css link.css chip.css banner.css empty-state.css
    textfield.css list.css breadcrumb.css pagination.css stat.css descriptions.css gauge.css toolbar.css sidebar.css bottom-navigation.css rating.css range-slider.css pin-input.css accordion.css section.css fieldset.css field.css validationsummary.css copybutton.css stepper.css timeline.css table.css tree.css
    dialog.css dialogheroheader.css alertdialog.css popover.css tooltip.css menu.css select.css combobox.css multiselector.css powersearch.css transferlist.css transferlistselector.css complexselector.css commandpalette.css toast.css calendar.css datepicker.css
    rangecalendar.css daterangepicker.css timepicker.css datetimepicker.css monthpicker.css yearpicker.css weekstrip.css heatmap-calendar.css banner-calendar.css agenda-calendar.css countdown.css datagrid.css segmented.css)
set(_gallery_primitives ${PROJECT_SOURCE_DIR}/packages/tessera-ui/primitives/Progress.tsx
    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/primitives/Slider.tsx)
set(_gallery_icon_glyph ${PROJECT_SOURCE_DIR}/packages/tessera-ui/icons/IconGlyph.tsx)
set(_gallery_animated_glyph ${PROJECT_SOURCE_DIR}/packages/tessera-ui/icons/AnimatedIconGlyph.tsx)
# The Settings starter template lives in samples/settings (issues #240, #527) and builds only on the
# library components above; the gallery runs it as `--page settings`.
set(_gallery_settings_page ${PROJECT_SOURCE_DIR}/samples/settings/SettingsPage.tsx)
set(_gallery_settings_css ${PROJECT_SOURCE_DIR}/samples/settings/settings.css)
# The codegen CLI as a command. In an Emscripten build it is the Node tool (NODERAWFS, see the
# compiler's CMakeLists), so it runs through node: the emsdk's (`EMSDK_NODE`, which emsdk_env.sh
# exports and CI sets) or the one on the PATH.
set(_gallery_codegen $<TARGET_FILE:tessera_codegen_cli>)
if (EMSCRIPTEN)
    if (DEFINED ENV{EMSDK_NODE})
        set(_gallery_node "$ENV{EMSDK_NODE}")
    else ()
        find_program(_gallery_node NAMES node REQUIRED)
    endif ()
    set(_gallery_codegen ${_gallery_node} $<TARGET_FILE:tessera_codegen_cli>)
endif ()
set(_gallery_outputs
    ${_gallery_gen}/Button.g.hpp ${_gallery_gen}/Button.hpp ${_gallery_gen}/Button.cpp
    ${_gallery_gen}/Gallery.g.hpp ${_gallery_gen}/Gallery.hpp ${_gallery_gen}/Gallery.cpp
    ${_gallery_gen}/SafeArea.g.hpp ${_gallery_gen}/SafeArea.hpp ${_gallery_gen}/SafeArea.cpp
    ${_gallery_gen}/SafeAreaPage.g.hpp ${_gallery_gen}/SafeAreaPage.hpp
    ${_gallery_gen}/SafeAreaPage.cpp
    ${_gallery_gen}/FormPage.g.hpp ${_gallery_gen}/FormPage.hpp ${_gallery_gen}/FormPage.cpp
    ${_gallery_gen}/DashPage.g.hpp ${_gallery_gen}/DashPage.hpp ${_gallery_gen}/DashPage.cpp
    ${_gallery_gen}/SwatchPage.g.hpp ${_gallery_gen}/SwatchPage.hpp ${_gallery_gen}/SwatchPage.cpp
    ${_gallery_gen}/MaterialPage.g.hpp ${_gallery_gen}/MaterialPage.hpp ${_gallery_gen}/MaterialPage.cpp
    ${_gallery_gen}/HotkeysPage.g.hpp ${_gallery_gen}/HotkeysPage.hpp ${_gallery_gen}/HotkeysPage.cpp
    ${_gallery_gen}/Icon.g.hpp ${_gallery_gen}/Icon.hpp ${_gallery_gen}/Icon.cpp
    ${_gallery_gen}/IconGlyph.g.hpp ${_gallery_gen}/IconGlyph.hpp ${_gallery_gen}/IconGlyph.cpp
    ${_gallery_gen}/AnimatedIconGlyph.g.hpp ${_gallery_gen}/AnimatedIconGlyph.hpp
    ${_gallery_gen}/AnimatedIconGlyph.cpp
    ${_gallery_gen}/IconsPage.g.hpp ${_gallery_gen}/IconsPage.hpp ${_gallery_gen}/IconsPage.cpp
    ${_gallery_gen}/ListsPage.g.hpp ${_gallery_gen}/ListsPage.hpp ${_gallery_gen}/ListsPage.cpp
    ${_gallery_gen}/ControlsPage.g.hpp ${_gallery_gen}/ControlsPage.hpp
    ${_gallery_gen}/ControlsPage.cpp
    ${_gallery_gen}/InstrumentPage.g.hpp ${_gallery_gen}/InstrumentPage.hpp
    ${_gallery_gen}/InstrumentPage.cpp
    ${_gallery_gen}/InstrumentInputPanels.g.hpp ${_gallery_gen}/InstrumentInputPanels.hpp
    ${_gallery_gen}/InstrumentInputPanels.cpp
    ${_gallery_gen}/InstrumentPartsPanel.g.hpp ${_gallery_gen}/InstrumentPartsPanel.hpp
    ${_gallery_gen}/InstrumentPartsPanel.cpp
    ${_gallery_gen}/InstrumentTokenPanel.g.hpp ${_gallery_gen}/InstrumentTokenPanel.hpp
    ${_gallery_gen}/InstrumentTokenPanel.cpp
    ${_gallery_gen}/TokenSwatches.g.hpp ${_gallery_gen}/TokenSwatches.hpp
    ${_gallery_gen}/TokenSwatches.cpp
    ${_gallery_gen}/Switch.g.hpp ${_gallery_gen}/Switch.hpp ${_gallery_gen}/Switch.cpp
    ${_gallery_gen}/Checkbox.g.hpp ${_gallery_gen}/Checkbox.hpp ${_gallery_gen}/Checkbox.cpp
    ${_gallery_gen}/Radio.g.hpp ${_gallery_gen}/Radio.hpp ${_gallery_gen}/Radio.cpp
    ${_gallery_gen}/RadioGroup.g.hpp ${_gallery_gen}/RadioGroup.hpp
    ${_gallery_gen}/RadioGroup.cpp
    ${_gallery_gen}/RadioOptions.g.hpp ${_gallery_gen}/RadioOptions.hpp
    ${_gallery_gen}/RadioOptions.cpp
    ${_gallery_gen}/TagsPage.g.hpp ${_gallery_gen}/TagsPage.hpp ${_gallery_gen}/TagsPage.cpp
    ${_gallery_gen}/DialogPage.g.hpp ${_gallery_gen}/DialogPage.hpp ${_gallery_gen}/DialogPage.cpp
    ${_gallery_gen}/Range.g.hpp ${_gallery_gen}/Range.hpp ${_gallery_gen}/Range.cpp
    ${_gallery_gen}/ProgressBar.g.hpp ${_gallery_gen}/ProgressBar.hpp
    ${_gallery_gen}/ProgressBar.cpp
    ${_gallery_gen}/Meter.g.hpp ${_gallery_gen}/Meter.hpp ${_gallery_gen}/Meter.cpp
    ${_gallery_gen}/Details.g.hpp ${_gallery_gen}/Details.hpp ${_gallery_gen}/Details.cpp
    ${_gallery_gen}/Progress.g.hpp ${_gallery_gen}/Progress.hpp ${_gallery_gen}/Progress.cpp
    ${_gallery_gen}/Slider.g.hpp ${_gallery_gen}/Slider.hpp ${_gallery_gen}/Slider.cpp
    ${_gallery_gen}/TablesPage.g.hpp ${_gallery_gen}/TablesPage.hpp ${_gallery_gen}/TablesPage.cpp
    ${_gallery_gen}/WidgetsPage.g.hpp ${_gallery_gen}/WidgetsPage.hpp ${_gallery_gen}/WidgetsPage.cpp
    ${_gallery_gen}/InputsPage.g.hpp ${_gallery_gen}/InputsPage.hpp ${_gallery_gen}/InputsPage.cpp
    ${_gallery_gen}/SettingsPage.g.hpp ${_gallery_gen}/SettingsPage.hpp
    ${_gallery_gen}/SettingsPage.cpp
    ${_gallery_gen}/DisplayPage.g.hpp ${_gallery_gen}/DisplayPage.hpp ${_gallery_gen}/DisplayPage.cpp
    ${_gallery_gen}/WaveAPage.g.hpp ${_gallery_gen}/WaveAPage.hpp ${_gallery_gen}/WaveAPage.cpp
    ${_gallery_gen}/WaveCPage.g.hpp ${_gallery_gen}/WaveCPage.hpp ${_gallery_gen}/WaveCPage.cpp
    ${_gallery_gen}/WaveDPage.g.hpp ${_gallery_gen}/WaveDPage.hpp ${_gallery_gen}/WaveDPage.cpp
    ${_gallery_gen}/WaveEPage.g.hpp ${_gallery_gen}/WaveEPage.hpp ${_gallery_gen}/WaveEPage.cpp
    ${_gallery_gen}/DataGridPage.g.hpp ${_gallery_gen}/DataGridPage.hpp
    ${_gallery_gen}/DataGridPage.cpp
    ${_gallery_gen}/DataGridDemoRow.g.hpp ${_gallery_gen}/DataGridDemoRow.hpp
    ${_gallery_gen}/DataGridDemoRow.cpp
    ${_gallery_gen}/DataGridEditRow.g.hpp ${_gallery_gen}/DataGridEditRow.hpp
    ${_gallery_gen}/DataGridEditRow.cpp
    ${_gallery_gen}/Badge.g.hpp ${_gallery_gen}/Badge.hpp ${_gallery_gen}/Badge.cpp
    ${_gallery_gen}/StatusDot.g.hpp ${_gallery_gen}/StatusDot.hpp ${_gallery_gen}/StatusDot.cpp
    ${_gallery_gen}/Divider.g.hpp ${_gallery_gen}/Divider.hpp ${_gallery_gen}/Divider.cpp
    ${_gallery_gen}/Card.g.hpp ${_gallery_gen}/Card.hpp ${_gallery_gen}/Card.cpp
    ${_gallery_gen}/Avatar.g.hpp ${_gallery_gen}/Avatar.hpp ${_gallery_gen}/Avatar.cpp
    ${_gallery_gen}/Skeleton.g.hpp ${_gallery_gen}/Skeleton.hpp ${_gallery_gen}/Skeleton.cpp
    ${_gallery_gen}/Spinner.g.hpp ${_gallery_gen}/Spinner.hpp ${_gallery_gen}/Spinner.cpp
    ${_gallery_gen}/ChartsPage.g.hpp ${_gallery_gen}/ChartsPage.hpp ${_gallery_gen}/ChartsPage.cpp
    ${_gallery_gen}/ChartOptionsPage.g.hpp ${_gallery_gen}/ChartOptionsPage.hpp
    ${_gallery_gen}/ChartOptionsPage.cpp
    ${_gallery_gen}/ChartMapsPage.g.hpp ${_gallery_gen}/ChartMapsPage.hpp
    ${_gallery_gen}/ChartMapsPage.cpp
    ${_gallery_gen}/Chart.g.hpp ${_gallery_gen}/Chart.hpp ${_gallery_gen}/Chart.cpp
    ${_gallery_gen}/AreaChart.g.hpp ${_gallery_gen}/AreaChart.hpp ${_gallery_gen}/AreaChart.cpp
    ${_gallery_gen}/DonutChart.g.hpp ${_gallery_gen}/DonutChart.hpp ${_gallery_gen}/DonutChart.cpp
    ${_gallery_gen}/PieChart.g.hpp ${_gallery_gen}/PieChart.hpp ${_gallery_gen}/PieChart.cpp
    ${_gallery_gen}/BarChart.g.hpp ${_gallery_gen}/BarChart.hpp ${_gallery_gen}/BarChart.cpp
    ${_gallery_gen}/Bar.g.hpp ${_gallery_gen}/Bar.hpp ${_gallery_gen}/Bar.cpp
    ${_gallery_gen}/ChartAxisX.g.hpp ${_gallery_gen}/ChartAxisX.hpp ${_gallery_gen}/ChartAxisX.cpp
    ${_gallery_gen}/ChartAxisY.g.hpp ${_gallery_gen}/ChartAxisY.hpp ${_gallery_gen}/ChartAxisY.cpp
    ${_gallery_gen}/ChartGrid.g.hpp ${_gallery_gen}/ChartGrid.hpp ${_gallery_gen}/ChartGrid.cpp
    ${_gallery_gen}/ChartLegend.g.hpp ${_gallery_gen}/ChartLegend.hpp ${_gallery_gen}/ChartLegend.cpp
    ${_gallery_gen}/LegendItem.g.hpp ${_gallery_gen}/LegendItem.hpp ${_gallery_gen}/LegendItem.cpp
    ${_gallery_gen}/LineChart.g.hpp ${_gallery_gen}/LineChart.hpp ${_gallery_gen}/LineChart.cpp
    ${_gallery_gen}/Sparkline.g.hpp ${_gallery_gen}/Sparkline.hpp ${_gallery_gen}/Sparkline.cpp
    ${_gallery_gen}/FoundationsPage.g.hpp ${_gallery_gen}/FoundationsPage.hpp
    ${_gallery_gen}/FoundationsPage.cpp
    ${_gallery_gen}/Heading.g.hpp ${_gallery_gen}/Heading.hpp ${_gallery_gen}/Heading.cpp
    ${_gallery_gen}/VisuallyHidden.g.hpp ${_gallery_gen}/VisuallyHidden.hpp
    ${_gallery_gen}/VisuallyHidden.cpp
    ${_gallery_gen}/Stack.g.hpp ${_gallery_gen}/Stack.hpp ${_gallery_gen}/Stack.cpp
    ${_gallery_gen}/Spacer.g.hpp ${_gallery_gen}/Spacer.hpp ${_gallery_gen}/Spacer.cpp
    ${_gallery_gen}/gallery_types.hpp ${_gallery_gen}/gallery_style_tables.hpp
    ${_gallery_gen}/gallery_vector_assets.hpp ${_gallery_gen}/automation.manifest.json
    ${_gallery_widget_outputs} ${_gallery_catalogue_outputs}
    # The second component of Link.tsx.
    ${_gallery_gen}/LinkProvider.g.hpp ${_gallery_gen}/LinkProvider.hpp ${_gallery_gen}/LinkProvider.cpp)
include(${CMAKE_CURRENT_LIST_DIR}/data_driven.cmake)
add_custom_command(
    OUTPUT ${_gallery_outputs}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_gallery_gen}/src
    COMMAND ${CMAKE_COMMAND} -E copy ${_gallery_button} ${_gallery_gen}/src/Button.tsx
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/Gallery.tsx ${_gallery_gen}/src/Gallery.tsx
    COMMAND ${CMAKE_COMMAND} -E copy ${_gallery_safe_area} ${_gallery_gen}/src/SafeArea.tsx
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/SafeAreaPage.tsx ${_gallery_gen}/src/SafeAreaPage.tsx
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/FormPage.tsx ${_gallery_gen}/src/FormPage.tsx
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/form.module.css ${_gallery_gen}/src/form.module.css
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/DashPage.tsx ${_gallery_gen}/src/DashPage.tsx
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/SwatchPage.tsx ${_gallery_gen}/src/SwatchPage.tsx
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/MaterialPage.tsx ${_gallery_gen}/src/MaterialPage.tsx
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/HotkeysPage.tsx ${_gallery_gen}/src/HotkeysPage.tsx
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_gallery_gen}/src/icons
    COMMAND ${CMAKE_COMMAND} -E copy ${_gallery_icon} ${_gallery_gen}/src/Icon.tsx
    COMMAND ${CMAKE_COMMAND} -E copy ${_gallery_icon_glyph} ${_gallery_gen}/src/icons/IconGlyph.tsx
    COMMAND ${CMAKE_COMMAND} -E copy ${_gallery_animated_glyph}
            ${_gallery_gen}/src/icons/AnimatedIconGlyph.tsx
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/IconsPage.tsx ${_gallery_gen}/src/IconsPage.tsx
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/ListsPage.tsx ${_gallery_gen}/src/ListsPage.tsx
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_gallery_controls} ${_gallery_gen}/src
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/ControlsPage.tsx ${_gallery_gen}/src/ControlsPage.tsx
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/InstrumentPage.tsx ${_gallery_gen}/src/InstrumentPage.tsx
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/InstrumentInputPanels.tsx ${_gallery_gen}/src/InstrumentInputPanels.tsx
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/InstrumentPartsPanel.tsx ${_gallery_gen}/src/InstrumentPartsPanel.tsx
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/InstrumentTokenPanel.tsx ${_gallery_gen}/src/InstrumentTokenPanel.tsx
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/TablesPage.tsx ${_gallery_gen}/src/TablesPage.tsx
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_gallery_widgets} ${_gallery_gen}/src
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_gallery_catalogue_pages} ${_gallery_gen}/src
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/WidgetsPage.tsx ${_gallery_gen}/src/WidgetsPage.tsx
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/InputsPage.tsx ${_gallery_gen}/src/InputsPage.tsx
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_gallery_tags} ${_gallery_gen}/src
    COMMAND ${CMAKE_COMMAND} -E copy ${_gallery_settings_page} ${_gallery_gen}/src/SettingsPage.tsx
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_gallery_display} ${_gallery_gen}/src
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/DisplayPage.tsx ${_gallery_gen}/src/DisplayPage.tsx
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/WaveAPage.tsx ${_gallery_gen}/src/WaveAPage.tsx
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/WaveCPage.tsx ${_gallery_gen}/src/WaveCPage.tsx
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/WaveDPage.tsx ${_gallery_gen}/src/WaveDPage.tsx
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/WaveEPage.tsx ${_gallery_gen}/src/WaveEPage.tsx
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/DataGridPage.tsx ${_gallery_gen}/src/DataGridPage.tsx
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/DataGridDemoRow.tsx ${_gallery_gen}/src/DataGridDemoRow.tsx
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/DataGridEditRow.tsx ${_gallery_gen}/src/DataGridEditRow.tsx
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_gallery_charts} ${_gallery_gen}/src
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/ChartsPage.tsx ${_gallery_gen}/src/ChartsPage.tsx
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/ChartOptionsPage.tsx ${_gallery_gen}/src/ChartOptionsPage.tsx
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/ChartMapsPage.tsx ${_gallery_gen}/src/ChartMapsPage.tsx
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_gallery_foundations} ${_gallery_gen}/src
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/FoundationsPage.tsx ${_gallery_gen}/src/FoundationsPage.tsx
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_gallery_gen}/src/primitives
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_gallery_primitives} ${_gallery_gen}/src/primitives
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/TagsPage.tsx ${_gallery_gen}/src/TagsPage.tsx
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/DialogPage.tsx ${_gallery_gen}/src/DialogPage.tsx
    COMMAND ${_gallery_codegen} --write ${_gallery_codegen_flags}
            --line-directives=$<IF:$<CONFIG:Debug>,on,off>
            --out ${_gallery_gen}
            --namespace gallery --salt gallery --root ${_gallery_gen}/src
            ${_gallery_gen}/src/Button.tsx ${_gallery_gen}/src/Gallery.tsx
            ${_gallery_gen}/src/SafeArea.tsx ${_gallery_gen}/src/SafeAreaPage.tsx
            ${_gallery_gen}/src/FormPage.tsx ${_gallery_gen}/src/DashPage.tsx
            ${_gallery_gen}/src/MaterialPage.tsx
            ${_gallery_gen}/src/SwatchPage.tsx ${_gallery_gen}/src/HotkeysPage.tsx
            ${_gallery_gen}/src/Icon.tsx
            ${_gallery_gen}/src/icons/IconGlyph.tsx ${_gallery_gen}/src/IconsPage.tsx
            ${_gallery_gen}/src/icons/AnimatedIconGlyph.tsx
            ${_gallery_gen}/src/ListsPage.tsx ${_gallery_gen}/src/ControlsPage.tsx
            ${_gallery_gen}/src/InstrumentPage.tsx
            ${_gallery_gen}/src/InstrumentInputPanels.tsx
            ${_gallery_gen}/src/InstrumentPartsPanel.tsx
            ${_gallery_gen}/src/InstrumentTokenPanel.tsx
            ${_gallery_gen}/src/Switch.tsx ${_gallery_gen}/src/Checkbox.tsx
            ${_gallery_gen}/src/Radio.tsx ${_gallery_gen}/src/RadioGroup.tsx ${_gallery_gen}/src/TablesPage.tsx
            ${_gallery_gen}/src/TagsPage.tsx ${_gallery_gen}/src/DialogPage.tsx ${_gallery_gen}/src/Range.tsx
            ${_gallery_gen}/src/RadioOptions.tsx
            ${_gallery_gen}/src/ProgressBar.tsx ${_gallery_gen}/src/Meter.tsx
            ${_gallery_gen}/src/Details.tsx ${_gallery_gen}/src/primitives/Progress.tsx
            ${_gallery_gen}/src/primitives/Slider.tsx
            ${_gallery_gen}/src/WidgetsPage.tsx ${_gallery_gen}/src/InputsPage.tsx
            ${_gallery_widget_srcs} ${_gallery_catalogue_srcs}
            ${_gallery_gen}/src/WaveAPage.tsx ${_gallery_gen}/src/WaveCPage.tsx ${_gallery_gen}/src/WaveDPage.tsx ${_gallery_gen}/src/WaveEPage.tsx
            ${_gallery_gen}/src/WaveAPage.tsx ${_gallery_gen}/src/WaveCPage.tsx
            ${_gallery_gen}/src/DataGridPage.tsx ${_gallery_gen}/src/DataGridDemoRow.tsx ${_gallery_gen}/src/DataGridEditRow.tsx
            ${_gallery_gen}/src/SettingsPage.tsx
            ${_gallery_gen}/src/FoundationsPage.tsx ${_gallery_gen}/src/Heading.tsx ${_gallery_gen}/src/VisuallyHidden.tsx ${_gallery_gen}/src/Stack.tsx ${_gallery_gen}/src/Spacer.tsx
            ${_gallery_gen}/src/DisplayPage.tsx ${_gallery_gen}/src/Badge.tsx ${_gallery_gen}/src/StatusDot.tsx ${_gallery_gen}/src/Divider.tsx ${_gallery_gen}/src/Card.tsx ${_gallery_gen}/src/Avatar.tsx ${_gallery_gen}/src/Skeleton.tsx ${_gallery_gen}/src/Spinner.tsx
            ${_gallery_gen}/src/ChartsPage.tsx ${_gallery_gen}/src/AreaChart.tsx ${_gallery_gen}/src/BarChart.tsx
            ${_gallery_gen}/src/DonutChart.tsx ${_gallery_gen}/src/PieChart.tsx
            ${_gallery_gen}/src/ChartAxisX.tsx ${_gallery_gen}/src/ChartAxisY.tsx
            ${_gallery_gen}/src/ChartGrid.tsx ${_gallery_gen}/src/ChartLegend.tsx
            ${_gallery_gen}/src/LineChart.tsx ${_gallery_gen}/src/Sparkline.tsx
            ${_gallery_gen}/src/Chart.tsx ${_gallery_gen}/src/ChartOptionsPage.tsx
            ${_gallery_gen}/src/ChartMapsPage.tsx
    DEPENDS tessera_codegen_cli ${CMAKE_CURRENT_SOURCE_DIR}/ChartOptionsPage.tsx ${CMAKE_CURRENT_SOURCE_DIR}/ChartMapsPage.tsx ${_gallery_widgets} ${CMAKE_CURRENT_SOURCE_DIR}/WaveAPage.tsx ${CMAKE_CURRENT_SOURCE_DIR}/WaveCPage.tsx ${CMAKE_CURRENT_SOURCE_DIR}/WaveDPage.tsx ${CMAKE_CURRENT_SOURCE_DIR}/WaveEPage.tsx ${CMAKE_CURRENT_SOURCE_DIR}/WidgetsPage.tsx ${CMAKE_CURRENT_SOURCE_DIR}/InputsPage.tsx ${_gallery_settings_page} ${_gallery_controls} ${CMAKE_CURRENT_SOURCE_DIR}/ControlsPage.tsx ${CMAKE_CURRENT_SOURCE_DIR}/InstrumentPage.tsx ${CMAKE_CURRENT_SOURCE_DIR}/InstrumentInputPanels.tsx ${CMAKE_CURRENT_SOURCE_DIR}/InstrumentPartsPanel.tsx ${CMAKE_CURRENT_SOURCE_DIR}/InstrumentTokenPanel.tsx ${CMAKE_CURRENT_SOURCE_DIR}/TagsPage.tsx ${CMAKE_CURRENT_SOURCE_DIR}/DialogPage.tsx ${_gallery_tags} ${_gallery_display} ${CMAKE_CURRENT_SOURCE_DIR}/DisplayPage.tsx ${_gallery_charts} ${CMAKE_CURRENT_SOURCE_DIR}/ChartsPage.tsx ${_gallery_foundations} ${CMAKE_CURRENT_SOURCE_DIR}/FoundationsPage.tsx ${_gallery_primitives} ${_gallery_button} ${_gallery_safe_area}
    DEPENDS tessera_codegen_cli ${CMAKE_CURRENT_SOURCE_DIR}/ChartOptionsPage.tsx ${CMAKE_CURRENT_SOURCE_DIR}/ChartMapsPage.tsx ${_gallery_widgets} ${CMAKE_CURRENT_SOURCE_DIR}/WaveAPage.tsx ${CMAKE_CURRENT_SOURCE_DIR}/WaveCPage.tsx ${CMAKE_CURRENT_SOURCE_DIR}/DataGridPage.tsx ${CMAKE_CURRENT_SOURCE_DIR}/DataGridDemoRow.tsx ${CMAKE_CURRENT_SOURCE_DIR}/WidgetsPage.tsx ${CMAKE_CURRENT_SOURCE_DIR}/InputsPage.tsx ${_gallery_settings_page} ${_gallery_controls} ${CMAKE_CURRENT_SOURCE_DIR}/ControlsPage.tsx ${CMAKE_CURRENT_SOURCE_DIR}/InstrumentPage.tsx ${CMAKE_CURRENT_SOURCE_DIR}/InstrumentInputPanels.tsx ${CMAKE_CURRENT_SOURCE_DIR}/InstrumentPartsPanel.tsx ${CMAKE_CURRENT_SOURCE_DIR}/InstrumentTokenPanel.tsx ${CMAKE_CURRENT_SOURCE_DIR}/TagsPage.tsx ${CMAKE_CURRENT_SOURCE_DIR}/DialogPage.tsx ${_gallery_tags} ${_gallery_display} ${CMAKE_CURRENT_SOURCE_DIR}/DisplayPage.tsx ${_gallery_charts} ${CMAKE_CURRENT_SOURCE_DIR}/ChartsPage.tsx ${_gallery_foundations} ${CMAKE_CURRENT_SOURCE_DIR}/FoundationsPage.tsx ${_gallery_primitives} ${_gallery_button} ${_gallery_safe_area}
            ${CMAKE_CURRENT_SOURCE_DIR}/Gallery.tsx ${CMAKE_CURRENT_SOURCE_DIR}/SafeAreaPage.tsx
            ${CMAKE_CURRENT_SOURCE_DIR}/FormPage.tsx ${CMAKE_CURRENT_SOURCE_DIR}/DashPage.tsx
            ${CMAKE_CURRENT_SOURCE_DIR}/MaterialPage.tsx
            ${CMAKE_CURRENT_SOURCE_DIR}/SwatchPage.tsx ${CMAKE_CURRENT_SOURCE_DIR}/HotkeysPage.tsx
            ${_gallery_icon} ${_gallery_icon_glyph} ${_gallery_animated_glyph}
            ${CMAKE_CURRENT_SOURCE_DIR}/IconsPage.tsx ${CMAKE_CURRENT_SOURCE_DIR}/ListsPage.tsx
            ${CMAKE_CURRENT_SOURCE_DIR}/TablesPage.tsx ${_gallery_catalogue_pages}
            ${CMAKE_CURRENT_SOURCE_DIR}/form.module.css
    COMMENT "Generating the gallery page"
    VERBATIM)

# The web build (issue #1023, ADR-046): the same generated pages and sheets, driven by the web app
# driver. The generation above runs the target-built codegen CLI, which is the Node tool in an
# Emscripten build (NODERAWFS), executed through CMAKE_CROSSCOMPILING_EMULATOR. The CSS, theme and
# font are preloaded into the module's file system at /gallery; the shared resources read them there.
if (EMSCRIPTEN)
    set(_gallery_web_files
        button.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/button.css
        icon.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/icon.css
        switch.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/switch.css
        checkbox.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/checkbox.css
        radio.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/radio.css
        range.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/range.css
        progress.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/progress.css
        disclosure.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/disclosure.css
        tabs.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/tabs.css
        iconbutton.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/iconbutton.css
        link.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/link.css
        chip.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/chip.css
        banner.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/banner.css
        empty-state.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/empty-state.css
        textfield.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/textfield.css
        list.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/list.css
        breadcrumb.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/breadcrumb.css
        pagination.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/pagination.css
        stat.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/stat.css
        descriptions.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/descriptions.css
        gauge.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/gauge.css
        toolbar.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/toolbar.css
        sidebar.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/sidebar.css
        bottom-navigation.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/bottom-navigation.css
        rating.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/rating.css
        range-slider.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/range-slider.css
        pin-input.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/pin-input.css
        accordion.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/accordion.css
        section.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/section.css
        fieldset.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/fieldset.css
        field.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/field.css
        validationsummary.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/validationsummary.css
        copybutton.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/copybutton.css
        stepper.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/stepper.css
        timeline.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/timeline.css
        table.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/table.css
        tree.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/tree.css
        dialog.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/dialog.css
        dialogheroheader.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/dialogheroheader.css
        alertdialog.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/alertdialog.css
        popover.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/popover.css
        tooltip.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/tooltip.css
        menu.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/menu.css
        select.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/select.css
        combobox.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/combobox.css
        multiselector.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/multiselector.css
        powersearch.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/powersearch.css
        transferlist.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/transferlist.css
        transferlistselector.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/transferlistselector.css
        complexselector.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/complexselector.css
        commandpalette.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/commandpalette.css
        toast.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/toast.css
        calendar.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/calendar.css
        datepicker.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/datepicker.css
        rangecalendar.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/rangecalendar.css
        daterangepicker.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/daterangepicker.css
        timepicker.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/timepicker.css
        datetimepicker.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/datetimepicker.css
        monthpicker.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/monthpicker.css
        yearpicker.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/yearpicker.css
        weekstrip.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/weekstrip.css
        heatmap-calendar.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/heatmap-calendar.css
        banner-calendar.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/banner-calendar.css
        agenda-calendar.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/agenda-calendar.css
        countdown.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/countdown.css
        datagrid.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/datagrid.css
        segmented.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/segmented.css
        badge.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/badge.css
        status-dot.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/status-dot.css
        divider.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/divider.css
        card.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/card.css
        avatar.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/avatar.css
        skeleton.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/skeleton.css
        spinner.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/spinner.css
        chart.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/chart.css
        layout.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/layout.css
        visually-hidden.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/visually-hidden.css
        safe-area.css=${PROJECT_SOURCE_DIR}/packages/tessera-ui/safe-area.css
        gallery.css=${CMAKE_CURRENT_SOURCE_DIR}/gallery.css
        form.module.css=${CMAKE_CURRENT_SOURCE_DIR}/form.module.css
        dash.css=${CMAKE_CURRENT_SOURCE_DIR}/dash.css
        swatch.css=${CMAKE_CURRENT_SOURCE_DIR}/swatch.css
        lists.css=${CMAKE_CURRENT_SOURCE_DIR}/lists.css
        tables.css=${CMAKE_CURRENT_SOURCE_DIR}/tables.css
        settings.css=${_gallery_settings_css}
        material.css=${CMAKE_CURRENT_SOURCE_DIR}/material.css
        instrument.css=${CMAKE_CURRENT_SOURCE_DIR}/instrument.css
        instrument-controls.css=${CMAKE_CURRENT_SOURCE_DIR}/instrument-controls.css
        instrument.theme.json=${PROJECT_SOURCE_DIR}/packages/tessera-ui/themes/instrument.theme.json
        instrument-material.theme.json=${PROJECT_SOURCE_DIR}/packages/tessera-ui/themes/instrument-material.theme.json
        IBMPlexSans-Regular.ttf=${PROJECT_SOURCE_DIR}/packages/tessera-fonts/ibm-plex/fonts/IBMPlexSans-Regular.ttf)
    foreach (_sheet IN LISTS _gallery_catalogue_css)
        list(APPEND _gallery_web_files ${_sheet}=${PROJECT_SOURCE_DIR}/packages/tessera-ui/${_sheet})
    endforeach ()
    add_executable(gallery_web web_main.cpp resources.cpp form_module.cpp ${_gallery_outputs})
    target_include_directories(gallery_web PRIVATE ${_gallery_gen})
    target_link_libraries(gallery_web PRIVATE
        tessera_app_web
        tessera_behavior
        tessera_scene
        tessera_text_edit
        tessera_animation
        tessera_style
        tessera_css_module
        tessera_markdown
        tessera_appfw_core)
    target_compile_definitions(gallery_web PRIVATE
        TESSERA_GALLERY_FONT="/gallery/IBMPlexSans-Regular.ttf"
        TESSERA_GALLERY_SAFE_AREA_CSS="/gallery/safe-area.css"
        TESSERA_GALLERY_BUTTON_CSS="/gallery/button.css"
        TESSERA_GALLERY_ICON_CSS="/gallery/icon.css"
        TESSERA_GALLERY_SWITCH_CSS="/gallery/switch.css"
        TESSERA_GALLERY_CHECKBOX_CSS="/gallery/checkbox.css"
        TESSERA_GALLERY_RADIO_CSS="/gallery/radio.css"
        TESSERA_GALLERY_RANGE_CSS="/gallery/range.css"
        TESSERA_GALLERY_PROGRESS_CSS="/gallery/progress.css"
        TESSERA_GALLERY_DISCLOSURE_CSS="/gallery/disclosure.css"
        TESSERA_GALLERY_WIDGETS_DIR="/gallery"
        TESSERA_GALLERY_DISPLAY_CSS_DIR="/gallery"
        TESSERA_GALLERY_CSS="/gallery/gallery.css"
        TESSERA_GALLERY_FORM_CSS="/gallery/form.module.css"
        TESSERA_GALLERY_DASH_CSS="/gallery/dash.css"
        TESSERA_GALLERY_SWATCH_CSS="/gallery/swatch.css"
        TESSERA_GALLERY_LISTS_CSS="/gallery/lists.css"
        TESSERA_GALLERY_TABLES_CSS="/gallery/tables.css"
        TESSERA_GALLERY_SETTINGS_CSS="/gallery/settings.css"
        TESSERA_GALLERY_MATERIAL_CSS="/gallery/material.css"
        TESSERA_GALLERY_INSTRUMENT_CSS="/gallery/instrument.css"
        TESSERA_GALLERY_INSTRUMENT_CONTROLS_CSS="/gallery/instrument-controls.css"
        TESSERA_GALLERY_THEME="/gallery/instrument.theme.json"
        TESSERA_GALLERY_MATERIAL_THEME="/gallery/instrument-material.theme.json")
    target_compile_features(gallery_web PRIVATE cxx_std_23)
    tessera_web_app(gallery_web)
    # The ThorVG rasterizer, the glyph atlas and the font want more than the default stack and heap.
    target_link_options(gallery_web PRIVATE
        "SHELL:-s ENVIRONMENT=web,node"
        "SHELL:-s ALLOW_MEMORY_GROWTH=1"
        "SHELL:-s STACK_SIZE=1048576")
    foreach (_entry IN LISTS _gallery_web_files)
        string(REPLACE "=" ";" _pair "${_entry}")
        list(GET _pair 0 _name)
        list(GET _pair 1 _source)
        target_link_options(gallery_web PRIVATE "SHELL:--preload-file ${_source}@/gallery/${_name}")
    endforeach ()
    return()
endif ()


# The generated pages and components, compiled once and linked by the app and every runtime test.
# Before this library each of the 15 executables compiled all of them again: about 10,600 CPU
# seconds of a 45,000-second MSVC Release build (docs/design/build-time-analysis.md, "Duplicate
# compilation"). OBJECT, not STATIC, so every generated object still reaches every executable exactly
# as it did when the sources were listed there. Listing the outputs here is also what orders the
# compiles after the custom command that writes them (#900).
add_library(gallery_pages OBJECT ${_gallery_outputs})
target_include_directories(gallery_pages PUBLIC ${_gallery_gen})
# The generated bases are compiled once, in each component's own .cpp (the scaffold's explicit
# instantiation), so every object here links what the whole base needs, not just what a test calls.
target_link_libraries(gallery_pages PUBLIC tessera_style_stylesheet tessera_scene tessera_behavior tessera_text_edit tessera_animation
    tessera_virtual tessera_appfw_core tessera_paint tessera_markdown)
target_compile_features(gallery_pages PUBLIC cxx_std_23)
# Issue #1893: every generated base carries the same framework and standard include set, so a
# per-target precompiled header removes its parse from all but the first of the ~190 page TUs.
tessera_precompile_component_headers(gallery_pages)

add_executable(gallery main.cpp golden.cpp golden.hpp)
target_link_libraries(gallery PRIVATE gallery_pages gallery_resources)
target_include_directories(gallery PRIVATE ${_gallery_gen})
# main.cpp includes every generated page; MSVC runs out of COFF sections without /bigobj (C1128).
if(MSVC)
    target_compile_options(gallery PRIVATE /bigobj)
endif()
target_link_libraries(gallery PRIVATE
    tessera_app_window
    tessera_scene
    tessera_text_edit
    tessera_animation
    tessera_style_stylesheet
    tessera_css_module
    tessera_appfw_core
    tessera_harness_capture
    tessera_chart
    tessera_chart_host
    tessera_path
    tessera_stb)
target_compile_definitions(gallery PRIVATE
    TESSERA_GALLERY_FONT="${PROJECT_SOURCE_DIR}/packages/tessera-fonts/ibm-plex/fonts/IBMPlexSans-Regular.ttf"
    TESSERA_GALLERY_SAFE_AREA_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/safe-area.css"
    TESSERA_GALLERY_BUTTON_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/button.css"
    TESSERA_GALLERY_SWITCH_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/switch.css"
    TESSERA_GALLERY_CHECKBOX_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/checkbox.css"
    TESSERA_GALLERY_RADIO_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/radio.css"
    TESSERA_GALLERY_RANGE_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/range.css"
    TESSERA_GALLERY_PROGRESS_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/progress.css"
    TESSERA_GALLERY_DISCLOSURE_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/disclosure.css"
    TESSERA_GALLERY_WIDGETS_DIR="${PROJECT_SOURCE_DIR}/packages/tessera-ui"
    TESSERA_GALLERY_DISPLAY_CSS_DIR="${PROJECT_SOURCE_DIR}/packages/tessera-ui"
    TESSERA_GALLERY_ICON_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/icon.css"
    TESSERA_GALLERY_CSS="${CMAKE_CURRENT_SOURCE_DIR}/gallery.css"
    TESSERA_GALLERY_FORM_CSS="${CMAKE_CURRENT_SOURCE_DIR}/form.module.css"
    TESSERA_GALLERY_DASH_CSS="${CMAKE_CURRENT_SOURCE_DIR}/dash.css"
    TESSERA_GALLERY_SWATCH_CSS="${CMAKE_CURRENT_SOURCE_DIR}/swatch.css"
    TESSERA_GALLERY_LISTS_CSS="${CMAKE_CURRENT_SOURCE_DIR}/lists.css"
    TESSERA_GALLERY_TABLES_CSS="${CMAKE_CURRENT_SOURCE_DIR}/tables.css"
    TESSERA_GALLERY_SETTINGS_CSS="${_gallery_settings_css}"
    TESSERA_GALLERY_MATERIAL_CSS="${CMAKE_CURRENT_SOURCE_DIR}/material.css"
    TESSERA_GALLERY_INSTRUMENT_CSS="${CMAKE_CURRENT_SOURCE_DIR}/instrument.css"
    TESSERA_GALLERY_INSTRUMENT_CONTROLS_CSS="${CMAKE_CURRENT_SOURCE_DIR}/instrument-controls.css"
    TESSERA_GALLERY_THEME="${PROJECT_SOURCE_DIR}/packages/tessera-ui/themes/instrument.theme.json"
    TESSERA_GALLERY_MATERIAL_THEME="${PROJECT_SOURCE_DIR}/packages/tessera-ui/themes/instrument-material.theme.json")
target_compile_features(gallery PRIVATE cxx_std_23)
# The pictures `Image` nodes of the content, overlays and wavee pages name. Native only: the web app driver
# has no image stack yet, so those boxes stay empty in gallery_web.
tessera_embed_assets(gallery MANIFEST ${CMAKE_CURRENT_SOURCE_DIR}/assets/images.manifest
    NAMESPACE gallery_images)

# The gallery's resource loading and form module, shared by the app and the wave C runtime test; they
# read the gallery's compile definitions (font, stylesheets, theme), so they take the same ones.
add_library(gallery_resources OBJECT form_module.cpp form_module.hpp resources.cpp resources.hpp)
get_target_property(_gallery_defs gallery COMPILE_DEFINITIONS)
target_compile_definitions(gallery_resources PRIVATE ${_gallery_defs})
target_link_libraries(gallery_resources PUBLIC gallery_pages tessera_app_window tessera_style_theme
    tessera_css_module tessera_appfw_core)

if (TESSERA_BUILD_TESTS)
    enable_testing()
    # The page table (issue #528): every name `--page` accepts has a branch that builds it, an
    # unknown name is refused by both lists, and only the form page claims a CSS module. It needs no
    # GPU, so it runs on every lane - which matters because it is the test that catches the drift a
    # second list would introduce.
    # `page_table.hpp` includes the generated page headers, so this target must not start
    # compiling before they exist. Listing the outputs in `add_executable` is what tells CMake
    # that - the `gallery` target above does exactly that, and omitting it here left the test
    # compiling against a directory the custom command had not written yet (#900). The include
    # directory alone is not a dependency: it names where to look, not when the files appear.
    add_executable(gallery_page_table_tests page_table_tests.cpp)
    target_link_libraries(gallery_page_table_tests PRIVATE gallery_pages)
    # The page types are generated components: a Form page pulls in the text-input runtime even
    # though the test never types, because the table instantiates every page's Scene.
    target_link_libraries(gallery_page_table_tests PRIVATE tessera_scene tessera_behavior tessera_text_edit
        tessera_animation tessera_layout tessera_virtual tessera_appfw_core)
    target_include_directories(gallery_page_table_tests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR} ${_gallery_gen})
    target_compile_features(gallery_page_table_tests PRIVATE cxx_std_23)
    add_test(NAME gallery_page_table COMMAND gallery_page_table_tests)

    # Headless interaction of Switch, Checkbox and Radio through the generated controls page (issue
    # #240): keyboard and pointer through the real InputRouter, no GPU.
    # The window fixture of the runtime tests that need real layout and the overlay host, compiled once.
    get_target_property(_gallery_defs gallery COMPILE_DEFINITIONS)
    add_library(gallery_window_fixture OBJECT wavec_fixture.cpp)
    target_link_libraries(gallery_window_fixture PUBLIC gallery_pages gallery_resources tessera_scene
        tessera_behavior tessera_text_edit tessera_animation tessera_layout tessera_virtual
        tessera_appfw_core tessera_app_window tessera_style_stylesheet tessera_css_module)
    target_compile_definitions(gallery_window_fixture PRIVATE ${_gallery_defs})
    target_include_directories(gallery_window_fixture PUBLIC ${_gallery_gen})
    target_compile_features(gallery_window_fixture PUBLIC cxx_std_23)

    add_executable(gallery_controls_runtime_tests controls_runtime_tests.cpp)
    target_link_libraries(gallery_controls_runtime_tests PRIVATE gallery_pages)
    target_link_libraries(gallery_controls_runtime_tests PRIVATE tessera_scene tessera_behavior tessera_text_edit
        tessera_animation)
    target_include_directories(gallery_controls_runtime_tests PRIVATE ${_gallery_gen})
    target_compile_features(gallery_controls_runtime_tests PRIVATE cxx_std_23)
    add_test(NAME gallery_controls_runtime COMMAND gallery_controls_runtime_tests)

    # Headless interaction of Tabs, IconButton, Link, Chip and Banner through the generated widgets
    # page (issue #240): keyboard and pointer through the real InputRouter, no GPU.
    add_executable(gallery_widgets_runtime_tests widgets_runtime_tests.cpp)
    target_link_libraries(gallery_widgets_runtime_tests PRIVATE gallery_pages)
    target_link_libraries(gallery_widgets_runtime_tests PRIVATE tessera_scene tessera_behavior tessera_text_edit
        tessera_animation)
    target_include_directories(gallery_widgets_runtime_tests PRIVATE ${_gallery_gen})
    target_compile_features(gallery_widgets_runtime_tests PRIVATE cxx_std_23)
    add_test(NAME gallery_widgets_runtime COMMAND gallery_widgets_runtime_tests)

    # Headless typing and focus of TextField and TextAreaField through the generated inputs page
    # (issue #240): the real InputRouter, no GPU.
    add_executable(gallery_inputs_runtime_tests inputs_runtime_tests.cpp)
    target_link_libraries(gallery_inputs_runtime_tests PRIVATE gallery_pages)
    target_link_libraries(gallery_inputs_runtime_tests PRIVATE tessera_scene tessera_behavior tessera_text_edit
        tessera_animation)
    target_include_directories(gallery_inputs_runtime_tests PRIVATE ${_gallery_gen})
    target_compile_features(gallery_inputs_runtime_tests PRIVATE cxx_std_23)
    add_test(NAME gallery_inputs_runtime COMMAND gallery_inputs_runtime_tests)

    # The same through the HTML form tags (issue #1041): the generated tags page, keyboard and
    # pointer through the real InputRouter, no GPU.
    add_executable(gallery_tags_runtime_tests tags_runtime_tests.cpp)
    target_link_libraries(gallery_tags_runtime_tests PRIVATE gallery_pages)
    target_link_libraries(gallery_tags_runtime_tests PRIVATE tessera_scene tessera_behavior tessera_text_edit
        tessera_animation tessera_layout tessera_virtual)
    target_include_directories(gallery_tags_runtime_tests PRIVATE ${_gallery_gen})
    target_compile_features(gallery_tags_runtime_tests PRIVATE cxx_std_23)
    add_test(NAME gallery_tags_runtime COMMAND gallery_tags_runtime_tests)

    # The `<dialog>` HTML tag (issue #1052): the generated dialog page lowers the tag onto the
    # library Dialog in the modal layer over the real OverlayHost and InputRouter; focus trap,
    # Escape, outside press and focus restore, no GPU.
    add_executable(gallery_dialog_runtime_tests dialog_runtime_tests.cpp)
    target_link_libraries(gallery_dialog_runtime_tests PRIVATE gallery_pages gallery_resources)
    get_target_property(_gallery_defs gallery COMPILE_DEFINITIONS)
    target_compile_definitions(gallery_dialog_runtime_tests PRIVATE ${_gallery_defs})
    target_link_libraries(gallery_dialog_runtime_tests PRIVATE tessera_scene tessera_behavior
        tessera_text_edit tessera_animation tessera_layout tessera_virtual tessera_appfw_core
        tessera_app_window tessera_style_stylesheet tessera_css_module)
    target_include_directories(gallery_dialog_runtime_tests PRIVATE ${_gallery_gen})
    target_compile_features(gallery_dialog_runtime_tests PRIVATE cxx_std_23)
    add_test(NAME gallery_dialog_runtime COMMAND gallery_dialog_runtime_tests)

    # The Settings starter template (issues #240, #527): the generated page, keyboard and pointer
    # through the real InputRouter, no GPU. Building it is also the codegen compile test: the
    # page and every library component it uses go through the CLI and the C++ compiler.
    add_executable(gallery_settings_runtime_tests settings_runtime_tests.cpp)
    target_link_libraries(gallery_settings_runtime_tests PRIVATE gallery_pages gallery_resources
        gallery_window_fixture)
    target_compile_definitions(gallery_settings_runtime_tests PRIVATE ${_gallery_defs})
    target_link_libraries(gallery_settings_runtime_tests PRIVATE tessera_scene tessera_behavior
        tessera_text_edit tessera_animation tessera_layout tessera_virtual tessera_appfw_core
        tessera_app_window tessera_style_stylesheet tessera_css_module)
    target_include_directories(gallery_settings_runtime_tests PRIVATE ${_gallery_gen})
    target_compile_features(gallery_settings_runtime_tests PRIVATE cxx_std_23)
    add_test(NAME gallery_settings_runtime COMMAND gallery_settings_runtime_tests)
    # Headless accessibility contract of the display components (issue #240): roles, names and
    # hidden presentation boxes through the generated display page, no GPU.
    add_executable(gallery_display_runtime_tests display_runtime_tests.cpp)
    target_link_libraries(gallery_display_runtime_tests PRIVATE gallery_pages)
    target_link_libraries(gallery_display_runtime_tests PRIVATE tessera_scene tessera_behavior tessera_text_edit
        tessera_animation)
    target_include_directories(gallery_display_runtime_tests PRIVATE ${_gallery_gen})
    target_compile_features(gallery_display_runtime_tests PRIVATE cxx_std_23)
    add_test(NAME gallery_display_runtime COMMAND gallery_display_runtime_tests)

    add_executable(gallery_wavea_runtime_tests wavea_runtime_tests.cpp)
    target_link_libraries(gallery_wavea_runtime_tests PRIVATE gallery_pages)
    target_link_libraries(gallery_wavea_runtime_tests PRIVATE tessera_scene tessera_behavior tessera_text_edit
        tessera_animation tessera_layout tessera_virtual)
    target_include_directories(gallery_wavea_runtime_tests PRIVATE ${_gallery_gen})
    target_compile_features(gallery_wavea_runtime_tests PRIVATE cxx_std_23)
    add_test(NAME gallery_wavea_runtime COMMAND gallery_wavea_runtime_tests)

    # The DataGrid components (issue #1531, ADR-109) through the generated `DataGridPage`: roles and
    # counts, sort cycle, client paging, selection, resize by key, the VirtualList window and the
    # overlays, with the real InputRouter. No GPU.
    add_executable(gallery_datagrid_runtime_tests datagrid_runtime_tests.cpp)
    target_link_libraries(gallery_datagrid_runtime_tests PRIVATE gallery_pages)
    target_link_libraries(gallery_datagrid_runtime_tests PRIVATE tessera_scene tessera_behavior tessera_text_edit
        tessera_animation tessera_layout tessera_virtual)
    target_include_directories(gallery_datagrid_runtime_tests PRIVATE ${_gallery_gen})
    target_compile_features(gallery_datagrid_runtime_tests PRIVATE cxx_std_23)
    add_test(NAME gallery_datagrid_runtime COMMAND gallery_datagrid_runtime_tests)

    # TreeTable, PropertyGrid and Masonry through the generated `DataViewsPage`, laid out over the
    # gallery's own sheets with pointer and key input through the real InputRouter. No GPU.
    add_executable(gallery_data_views_runtime_tests data_views_runtime_tests.cpp)
    target_link_libraries(gallery_data_views_runtime_tests PRIVATE gallery_pages gallery_resources
        gallery_window_fixture)
    target_compile_definitions(gallery_data_views_runtime_tests PRIVATE ${_gallery_defs})
    target_link_libraries(gallery_data_views_runtime_tests PRIVATE tessera_scene tessera_behavior
        tessera_text_edit tessera_animation tessera_layout tessera_virtual tessera_appfw_core
        tessera_app_window tessera_style_stylesheet tessera_css_module tessera_accessibility)
    add_test(NAME gallery_data_views_runtime COMMAND gallery_data_views_runtime_tests)

    # Dropzone and FileInput through the generated `FilesPage`, with injected drops and scripted
    # file dialogs. No GPU.
    add_executable(gallery_files_runtime_tests files_runtime_tests.cpp)
    target_link_libraries(gallery_files_runtime_tests PRIVATE gallery_pages gallery_resources
        gallery_window_fixture)
    target_compile_definitions(gallery_files_runtime_tests PRIVATE ${_gallery_defs})
    target_link_libraries(gallery_files_runtime_tests PRIVATE tessera_scene tessera_behavior
        tessera_text_edit tessera_animation tessera_layout tessera_virtual tessera_appfw_core
        tessera_app_window tessera_style_stylesheet tessera_css_module tessera_accessibility)
    add_test(NAME gallery_files_runtime COMMAND gallery_files_runtime_tests)

    # Runtime proof of the wave C overlay and date components through the generated `WaveCPage`
    # over the window's AppHost, OverlayHost and OverlayService: open/close, focus, dismissal,
    # keyboard, the toast timer on the manual clock and calendar navigation. No GPU. The gallery's
    # own stylesheets are loaded (resources.cpp), so the placement and the CSS timer are the real ones.
    add_executable(gallery_wavec_runtime_tests wavec_runtime_tests.cpp wavec_overlay_tests.cpp
                   wavec_form_tests.cpp wavec_alert_tests.cpp wavec_selector_tests.cpp
                   wavec_sheet_tests.cpp wavec_partial_tests.cpp
                   wavec_selector_extra_tests.cpp)
    target_link_libraries(gallery_wavec_runtime_tests PRIVATE gallery_pages gallery_resources
        gallery_window_fixture)
    target_compile_definitions(gallery_wavec_runtime_tests PRIVATE ${_gallery_defs})
    target_link_libraries(gallery_wavec_runtime_tests PRIVATE tessera_scene tessera_behavior tessera_text_edit
        tessera_animation tessera_layout tessera_virtual tessera_appfw_core tessera_app_window
        tessera_style_stylesheet tessera_css_module)
    target_include_directories(gallery_wavec_runtime_tests PRIVATE ${_gallery_gen})
    target_compile_features(gallery_wavec_runtime_tests PRIVATE cxx_std_23)
    add_test(NAME gallery_wavec_runtime COMMAND gallery_wavec_runtime_tests)
    # The catalogue pages in the same fixture: roles, state and overlays of the components no other page
    # shows.
    add_executable(gallery_catalogue_runtime_tests catalogue_runtime_tests.cpp
                   catalogue_overlay_tests.cpp catalogue_picker_tests.cpp catalogue_form_tags_tests.cpp
                   catalogue_color_picker_tests.cpp)
    target_link_libraries(gallery_catalogue_runtime_tests PRIVATE gallery_pages gallery_resources
        gallery_window_fixture)
    target_compile_definitions(gallery_catalogue_runtime_tests PRIVATE ${_gallery_defs})
    target_link_libraries(gallery_catalogue_runtime_tests PRIVATE tessera_scene tessera_behavior
        tessera_text_edit tessera_animation tessera_layout tessera_virtual tessera_appfw_core
        tessera_app_window tessera_style_stylesheet tessera_css_module)
    target_include_directories(gallery_catalogue_runtime_tests PRIVATE ${_gallery_gen})
    target_compile_features(gallery_catalogue_runtime_tests PRIVATE cxx_std_23)
    add_test(NAME gallery_catalogue_runtime COMMAND gallery_catalogue_runtime_tests)
    # The library's drag surfaces in the same fixture: presses on the children of the handler node.
    add_executable(gallery_slider_pointer_tests slider_pointer_tests.cpp)
    target_link_libraries(gallery_slider_pointer_tests PRIVATE gallery_pages gallery_resources
        gallery_window_fixture)
    target_compile_definitions(gallery_slider_pointer_tests PRIVATE ${_gallery_defs})
    target_link_libraries(gallery_slider_pointer_tests PRIVATE tessera_scene tessera_behavior
        tessera_text_edit tessera_animation tessera_layout tessera_virtual tessera_appfw_core
        tessera_app_window tessera_style_stylesheet tessera_css_module)
    target_include_directories(gallery_slider_pointer_tests PRIVATE ${_gallery_gen})
    target_compile_features(gallery_slider_pointer_tests PRIVATE cxx_std_23)
    add_test(NAME gallery_slider_pointer COMMAND gallery_slider_pointer_tests)
    # The choices page in the same fixture: the string callbacks of the inputs and selectors.
    add_executable(gallery_choices_runtime_tests choices_runtime_tests.cpp)
    target_link_libraries(gallery_choices_runtime_tests PRIVATE gallery_pages gallery_resources
        gallery_window_fixture)
    target_compile_definitions(gallery_choices_runtime_tests PRIVATE ${_gallery_defs})
    target_link_libraries(gallery_choices_runtime_tests PRIVATE tessera_scene tessera_behavior
        tessera_text_edit tessera_animation tessera_layout tessera_virtual tessera_appfw_core
        tessera_app_window tessera_style_stylesheet tessera_css_module)
    target_include_directories(gallery_choices_runtime_tests PRIVATE ${_gallery_gen})
    target_compile_features(gallery_choices_runtime_tests PRIVATE cxx_std_23)
    add_test(NAME gallery_choices_runtime COMMAND gallery_choices_runtime_tests)
    # The shell page in the same fixture: MenuBar, SplitButton, FloatingActionButton and StatusBar.
    add_executable(gallery_shell_runtime_tests shell_runtime_tests.cpp)
    target_link_libraries(gallery_shell_runtime_tests PRIVATE gallery_pages gallery_resources
        gallery_window_fixture)
    target_compile_definitions(gallery_shell_runtime_tests PRIVATE ${_gallery_defs})
    target_link_libraries(gallery_shell_runtime_tests PRIVATE tessera_scene tessera_behavior
        tessera_text_edit tessera_animation tessera_layout tessera_virtual tessera_appfw_core
        tessera_app_window tessera_style_stylesheet tessera_css_module)
    target_include_directories(gallery_shell_runtime_tests PRIVATE ${_gallery_gen})
    target_compile_features(gallery_shell_runtime_tests PRIVATE cxx_std_23)
    add_test(NAME gallery_shell_runtime COMMAND gallery_shell_runtime_tests)

    # Headless contract of the foundations components (issue #240): heading levels, the visually
    # hidden text kept in the tree, and Stack parts, through the generated page.
    add_executable(gallery_foundations_runtime_tests foundations_runtime_tests.cpp)
    target_link_libraries(gallery_foundations_runtime_tests PRIVATE gallery_pages)
    target_link_libraries(gallery_foundations_runtime_tests PRIVATE tessera_scene tessera_behavior tessera_text_edit
        tessera_animation)
    target_include_directories(gallery_foundations_runtime_tests PRIVATE ${_gallery_gen})
    target_compile_features(gallery_foundations_runtime_tests PRIVATE cxx_std_23)
    add_test(NAME gallery_foundations_runtime COMMAND gallery_foundations_runtime_tests)

    # Options-object Chart component: group and surface img, attach_by_id with a real options
    # surface (null device), per-point text on the box.
    add_executable(gallery_chart_options_runtime_tests chart_options_runtime_tests.cpp)
    target_link_libraries(gallery_chart_options_runtime_tests PRIVATE gallery_pages)
    target_link_libraries(gallery_chart_options_runtime_tests PRIVATE tessera_scene tessera_behavior
        tessera_text_edit tessera_animation tessera_chart_host tessera_rhi_null tessera_accessibility)
    target_include_directories(gallery_chart_options_runtime_tests PRIVATE ${_gallery_gen})
    target_compile_features(gallery_chart_options_runtime_tests PRIVATE cxx_std_23)
    add_test(NAME gallery_chart_options_runtime COMMAND gallery_chart_options_runtime_tests)

    # Map Chart records on the gallery page (docs/design/chart-map-family.md section 10): the generated
    # ChartMapsPage, map_spec_from_records, real map surfaces on a null device and the host's
    # animating() wake rule. The TestApp form is codegen_chart_map_runtime.
    add_executable(gallery_chart_maps_runtime_tests chart_maps_runtime_tests.cpp)
    target_link_libraries(gallery_chart_maps_runtime_tests PRIVATE gallery_pages)
    target_link_libraries(gallery_chart_maps_runtime_tests PRIVATE tessera_scene tessera_behavior
        tessera_text_edit tessera_animation tessera_chart_host tessera_rhi_null tessera_accessibility)
    target_include_directories(gallery_chart_maps_runtime_tests PRIVATE ${_gallery_gen})
    target_compile_features(gallery_chart_maps_runtime_tests PRIVATE cxx_std_23)
    add_test(NAME gallery_chart_maps_runtime COMMAND gallery_chart_maps_runtime_tests)

    # Headless accessibility contract of the chart parts (issue #1076): group and img names, hidden
    # axis and grid, bar shares, through the generated charts page, no GPU.
    add_executable(gallery_charts_runtime_tests charts_runtime_tests.cpp)
    target_link_libraries(gallery_charts_runtime_tests PRIVATE gallery_pages)
    target_link_libraries(gallery_charts_runtime_tests PRIVATE tessera_scene tessera_behavior tessera_text_edit
        tessera_animation)
    target_include_directories(gallery_charts_runtime_tests PRIVATE ${_gallery_gen})
    target_compile_features(gallery_charts_runtime_tests PRIVATE cxx_std_23)
    add_test(NAME gallery_charts_runtime COMMAND gallery_charts_runtime_tests)

    # Smoke: one capture on any Vulkan device. No device: the tool prints its documented skip line.
    add_test(NAME gallery_capture
        COMMAND gallery --capture ${CMAKE_CURRENT_BINARY_DIR}/gallery_smoke.png)
    set_tests_properties(gallery_capture PROPERTIES SKIP_REGULAR_EXPRESSION "skipped")

    # Goldens (issue #239, ADR-009): every theme in every state, plus density, text scale and RTL
    # on the light theme. The committed baselines are lavapipe images under tests/golden/gallery/;
    # the test skips unless the loader selects only lavapipe. frame.png, the diff and the compare
    # report of every run land in the build tree (CI uploads them), so a missing or changed
    # baseline can be reviewed and committed. `gallery --golden FILE --update-goldens ...` rewrites.
    set(_gallery_golden_dir ${PROJECT_SOURCE_DIR}/tests/golden/gallery)
    set(_gallery_artifact_dir ${CMAKE_CURRENT_BINARY_DIR}/golden-artifacts)
    file(MAKE_DIRECTORY ${_gallery_artifact_dir})
    set(_gallery_cases
        "compact|--density compact"
        "scale_150|--text-scale 150"
        "rtl|--rtl"
        # A transition caught part-way: the form, click on `Yearly`, 100 ms later. It pins the whole
        # path (click, style stage, first sample, ticks, the one AppHost paint), not just the maths.
        "form_plan_mid|--page form --click seg:1 --advance-ms 100 --width 640 --height 720")
    foreach (_theme light dark high_contrast)
        string(REPLACE "_" "-" _theme_id "${_theme}")
        foreach (_state none hover active focus)
            list(APPEND _gallery_cases "${_theme}_${_state}|--theme instrument-${_theme_id} --state ${_state}")
        endforeach ()
    endforeach ()
    # SafeArea (issue #223): one screen per scripted device, in the light and dark themes. The
    # window size is the device's: a notched phone, a gesture-navigation phone, a tablet-width
    # window with a keyboard, and a book-mode foldable.
    # The tactile material page (#1152): every recipe of material.css with the material theme, per
    # theme.
    foreach (_theme light dark high_contrast dark_high_contrast)
        string(REPLACE "_" "-" _theme_id "${_theme}")
        list(APPEND _gallery_cases
            "material_${_theme}|--page material --theme instrument-${_theme_id} --width 640 --height 560 --font ${PROJECT_SOURCE_DIR}/packages/tessera-fonts/ibm-plex/fonts/IBMPlexSans-Regular.ttf --font ${PROJECT_SOURCE_DIR}/packages/tessera-fonts/ibm-plex/fonts/IBMPlexSans-SemiBold.ttf --font ${PROJECT_SOURCE_DIR}/packages/tessera-fonts/ibm-plex/fonts/IBMPlexSans-Bold.ttf")
    endforeach ()
    # The token swatch page (issue #280, #618): every colour token of each theme, including the
    # derived state, subtle and data roles (43 chips, 11 rows of four). Every case paints with the
    # font pack's Plex Sans Regular, the gallery's default face (#973).
    foreach (_theme light dark high_contrast dark_high_contrast)
        string(REPLACE "_" "-" _theme_id "${_theme}")
        list(APPEND _gallery_cases
            "swatch_${_theme}|--page swatch --theme instrument-${_theme_id} --width 560 --height 880")
    endforeach ()
    # The Icon page (issue #530): every icon in both sizes, per theme, plus the right-to-left flip of
    # the directional icon on the light theme.
    foreach (_theme light dark high_contrast)
        string(REPLACE "_" "-" _theme_id "${_theme}")
        list(APPEND _gallery_cases
            "icons_${_theme}|--page icons --theme instrument-${_theme_id} --width 480 --height 280")
    endforeach ()
    list(APPEND _gallery_cases "icons_rtl|--page icons --rtl --width 480 --height 280")
    # The list look page (issue #1006): the UA markers, nesting, start/reversed/value and the
    # alphabetic and roman types, per theme.
    foreach (_theme light dark)
        list(APPEND _gallery_cases
            "lists_${_theme}|--page lists --theme instrument-${_theme} --width 760 --height 540")
    endforeach ()
    # The table look page (issue #543): a data table with a caption and collapsed borders, spans,
    # the separate model, a fixed layout, vertical alignment, a caption outside a bordered table and
    # stray cells in an anonymous table (#1066), per theme.
    foreach (_theme light dark)
        list(APPEND _gallery_cases
            "tables_${_theme}|--page tables --theme instrument-${_theme} --width 760 --height 540")
    endforeach ()

    # The Settings starter template (issues #240, #527): per theme, plus compact, text scale 150 and
    # the right-to-left mirror on the light theme, and the screen after a toggle and a Save click.
    foreach (_theme light dark high_contrast)
        string(REPLACE "_" "-" _theme_id "${_theme}")
        list(APPEND _gallery_cases
            "settings_${_theme}|--page settings --theme instrument-${_theme_id} --width 480 --height 920")
    endforeach ()
    list(APPEND _gallery_cases
        "settings_compact|--page settings --density compact --width 480 --height 920"
        "settings_scale_150|--page settings --text-scale 150 --width 560 --height 1040"
        "settings_rtl|--page settings --rtl --width 480 --height 920")

    # The input controls page (issue #240): Switch, Checkbox and RadioGroup in every state, per theme,
    # plus the right-to-left mirror on the light theme.
    foreach (_theme light dark high_contrast)
        string(REPLACE "_" "-" _theme_id "${_theme}")
        list(APPEND _gallery_cases
            "controls_${_theme}|--page controls --theme instrument-${_theme_id} --width 640 --height 360")
    endforeach ()
    list(APPEND _gallery_cases "controls_rtl|--page controls --rtl --width 640 --height 360")
    # The Instrument Controls page (#1885): the material layer (a separate theme asset with the
    # proposed --mat-* recipes) and the Controls sections. The font pack's three faces are passed so
    # weight 600 selects the SemiBold face, as the Chrome twin declares it. Two frames are needed:
    # the Select and Range components settle their first layout on mount, and a one-frame capture
    # paints before the panel's height includes them.
    foreach (_theme light dark high_contrast dark_high_contrast)
        string(REPLACE "_" "-" _theme_id "${_theme}")
        list(APPEND _gallery_cases
            "instrument_${_theme}|--page instrument --theme instrument-${_theme_id} --width 1280 --height 2800 --frames 2 --font ${PROJECT_SOURCE_DIR}/packages/tessera-fonts/ibm-plex/fonts/IBMPlexSans-Regular.ttf --font ${PROJECT_SOURCE_DIR}/packages/tessera-fonts/ibm-plex/fonts/IBMPlexSans-SemiBold.ttf --font ${PROJECT_SOURCE_DIR}/packages/tessera-fonts/ibm-plex/fonts/IBMPlexSans-Bold.ttf")
    endforeach ()
    # The widgets page (issue #240): Tabs, IconButton, Link, Chip, Banner and EmptyState, per theme,
    # plus the right-to-left mirror on the light theme.
    foreach (_theme light dark high_contrast)
        string(REPLACE "_" "-" _theme_id "${_theme}")
        list(APPEND _gallery_cases
            "widgets_${_theme}|--page widgets --theme instrument-${_theme_id} --width 640 --height 760")
    endforeach ()
    list(APPEND _gallery_cases "widgets_rtl|--page widgets --rtl --width 640 --height 760")
    # The inputs page (issue #240): TextField, TextAreaField and List, per theme, plus the
    # right-to-left mirror on the light theme.
    foreach (_theme light dark high_contrast)
        string(REPLACE "_" "-" _theme_id "${_theme}")
        list(APPEND _gallery_cases
            "inputs_${_theme}|--page inputs --theme instrument-${_theme_id} --width 640 --height 640")
    endforeach ()
    list(APPEND _gallery_cases "inputs_rtl|--page inputs --rtl --width 640 --height 640")
    # The form tag page (issue #1041): input checkbox/radio/range, progress, meter and details,
    # written as lowercase tags, per theme, plus the right-to-left mirror on the light theme.
    foreach (_theme light dark high_contrast)
        string(REPLACE "_" "-" _theme_id "${_theme}")
        list(APPEND _gallery_cases
            "tags_${_theme}|--page tags --theme instrument-${_theme_id} --width 640 --height 760")
    endforeach ()
    # The dialog tag page (issue #1052): `<dialog>` lowered onto the library Dialog, opened by
    # its View trigger, per theme on lavapipe.
    foreach (_theme light dark high_contrast)
        string(REPLACE "_" "-" _theme_id "${_theme}")
        list(APPEND _gallery_cases
            "dialog_${_theme}|--page dialog --theme instrument-${_theme_id} --width 640 --height 480 --click dialog-open")
    endforeach ()
    # The display page (issue #240): Badge, Divider, Card, Avatar, Skeleton and Spinner, per theme,
    # plus the right-to-left mirror on the light theme.
    foreach (_theme light dark high_contrast)
        string(REPLACE "_" "-" _theme_id "${_theme}")
        list(APPEND _gallery_cases
            "display_${_theme}|--page display --theme instrument-${_theme_id} --width 640 --height 560")
    endforeach ()
    list(APPEND _gallery_cases "display_rtl|--page display --rtl --width 640 --height 560")
    # The foundations page (issue #240): Heading, VisuallyHidden and Stack, per theme, plus
    # the right-to-left mirror on the light theme.
    foreach (_theme light dark high_contrast)
        string(REPLACE "_" "-" _theme_id "${_theme}")
        list(APPEND _gallery_cases
            "foundations_${_theme}|--page foundations --theme instrument-${_theme_id} --width 520 --height 420")
    endforeach ()
    list(APPEND _gallery_cases "foundations_rtl|--page foundations --rtl --width 520 --height 420")
    # The looping Spinner and Skeleton at fixed times on the manual clock (issue #1068): 200 ms is a
    # quarter turn of the ring (800 ms linear), 600 ms the middle of the pulse (1200 ms alternate);
    # 0 ms is display_light itself. The dark theme at the quarter turn.
    foreach (_ms 200 600)
        list(APPEND _gallery_cases
            "display_light_${_ms}ms|--page display --width 640 --height 560 --advance-ms ${_ms}")
    endforeach ()
    list(APPEND _gallery_cases
        "display_dark_200ms|--page display --theme instrument-dark --width 640 --height 560 --advance-ms 200")
    # The charts page (issue #1076): BarChart with the shared axis, grid and legend, per theme.
    foreach (_theme light dark high_contrast)
        string(REPLACE "_" "-" _theme_id "${_theme}")
        list(APPEND _gallery_cases
            "charts_${_theme}|--page charts --theme instrument-${_theme_id} --width 640 --height 1200")
    endforeach ()
    list(APPEND _gallery_cases "charts_rtl|--page charts --rtl --width 640 --height 1200")
    # The wave A page carries the Gauge (meter) readout bar; pin it in the light theme.
    list(APPEND _gallery_cases "wavea_light|--page wavea --width 640 --height 2600")
    list(APPEND _gallery_cases "tags_rtl|--page tags --rtl --width 640 --height 760")
    foreach (_device notch gesture keyboard fold)
        foreach (_theme light dark)
            list(APPEND _gallery_cases
                "safe_area_${_device}_${_theme}|--page safe-area --device ${_device} --theme instrument-${_theme}")
        endforeach ()
    endforeach ()
    # The wave C page with one overlay open: the capture clicks the trigger (--click CLASS[:N], an
    # accessibility activation) and the host mounts the entry before the captured frame. Dialog and
    # Toast are not here: their triggers are library Buttons, which press through the behavior
    # binding the capture driver does not attach (the click would open nothing).
    foreach (_case "closed|" "popover|--click tpop-trigger" "menu|--click tmenu-trigger"
                   "select|--click tsel-trigger" "combobox|--click tcbx-toggle"
                   "datepicker|--click tdp-field")
        string(REPLACE "|" ";" _wc_parts "${_case}")
        list(GET _wc_parts 0 _wc_name)
        list(LENGTH _wc_parts _wc_len)
        set(_wc_click "")
        if (_wc_len GREATER 1)
            list(GET _wc_parts 1 _wc_click)
        endif ()
        list(APPEND _gallery_cases
            "wavec_${_wc_name}|--page wavec --width 560 --height 760 ${_wc_click}")
    endforeach ()
    # The date family pages (wave D and E), closed: the layout of every component in light.
    list(APPEND _gallery_cases
        "waved_closed|--page waved --width 640 --height 2600"
        # The banner stage fades in (BannerCalendar): 400 ms is past it, so the picture and caption show.
        "wavee_closed|--page wavee --width 640 --height 1500 --advance-ms 400")
    # The DataGrid page (issue #1531): the paged, sortable grid, the compact virtual list, the empty
    # and the loading grid, per theme.
    foreach (_theme light dark)
        list(APPEND _gallery_cases
            "datagrid_${_theme}|--page datagrid --theme instrument-${_theme} --width 760 --height 880")
    endforeach ()
    # The catalogue pages: light and dark, plus the states a click or a device shows.
    list(APPEND _gallery_cases
        "content_light|--page content --theme instrument-light --width 640 --height 940"
        "content_dark|--page content --theme instrument-dark --width 640 --height 940"
        "layout_light|--page layout --theme instrument-light --width 640 --height 1060"
        "layout_dark|--page layout --theme instrument-dark --width 640 --height 1060"
        "layout_rtl|--page layout --rtl --width 640 --height 1060"
        "layout_fold|--page layout --device fold --width 720 --height 1060"
        "fields_light|--page fields --theme instrument-light --width 680 --height 1264"
        "fields_dark|--page fields --theme instrument-dark --width 680 --height 1264"
        "navigation_light|--page navigation --theme instrument-light --width 640 --height 890"
        "navigation_dark|--page navigation --theme instrument-dark --width 640 --height 890"
        "navigation_drawer|--page navigation --width 640 --height 890 --click tmnav-toggle"
        "navigation_menu|--page navigation --width 640 --height 890 --click tnhm-trigger"
        "overlays_light|--page overlays --theme instrument-light --width 560 --height 480"
        "overlays_dark|--page overlays --theme instrument-dark --width 560 --height 480"
        "overlays_infotip|--page overlays --width 560 --height 480 --click tinf-trigger"
        "marks_light|--page marks --theme instrument-light --width 560 --height 930"
        "marks_dark|--page marks --theme instrument-dark --width 560 --height 930"
        "markdown_light|--page markdown --theme instrument-light --width 560 --height 660"
        "markdown_dark|--page markdown --theme instrument-dark --width 560 --height 660"
        "choices_light|--page choices --theme instrument-light --width 640 --height 1000"
        "choices_dark|--page choices --theme instrument-dark --width 640 --height 1000"
        "choices_high_contrast|--page choices --theme instrument-high-contrast --width 640 --height 1000"
        "choices_rtl|--page choices --rtl --width 640 --height 1000"
        "pickers_light|--page pickers --theme instrument-light --width 640 --height 900"
        "pickers_dark|--page pickers --theme instrument-dark --width 640 --height 900"
        "pickers_high_contrast|--page pickers --theme instrument-high-contrast --width 640 --height 900"
        "pickers_rtl|--page pickers --rtl --width 640 --height 900"
        "sortable_light|--page sortable --theme instrument-light --width 640 --height 720"
        "sortable_dark|--page sortable --theme instrument-dark --width 640 --height 720"
        "sortable_high_contrast|--page sortable --theme instrument-high-contrast --width 640 --height 720"
        "sortable_rtl|--page sortable --rtl --width 640 --height 720"
        "shell_light|--page shell --theme instrument-light --width 640 --height 640"
        "shell_dark|--page shell --theme instrument-dark --width 640 --height 640"
        "shell_high_contrast|--page shell --theme instrument-high-contrast --width 640 --height 640"
        "shell_rtl|--page shell --rtl --width 640 --height 640"
        "shell_menubar|--page shell --width 640 --height 640 --click tmenubar-title"
        "shell_splitbutton|--page shell --width 640 --height 640 --click tmenu-trigger"
        "feedback_light|--page feedback --theme instrument-light --width 560 --height 1100 --frames 2 --advance-ms 2000"
        "feedback_dark|--page feedback --theme instrument-dark --width 560 --height 1100 --frames 2 --advance-ms 2000"
        "feedback_high_contrast|--page feedback --theme instrument-high-contrast --width 560 --height 1100 --frames 2 --advance-ms 2000"
        "feedback_rtl|--page feedback --rtl --width 560 --height 1100 --frames 2 --advance-ms 2000"
        "files_light|--page files --theme instrument-light --width 560 --height 720"
        "files_dark|--page files --theme instrument-dark --width 560 --height 720"
        "files_high_contrast|--page files --theme instrument-high-contrast --width 560 --height 720"
        "files_rtl|--page files --rtl --width 560 --height 720")
    # The data views page: TreeTable, PropertyGrid and Masonry.
    foreach (_theme light dark high-contrast)
        string(REPLACE "-" "_" _golden "${_theme}")
        list(APPEND _gallery_cases
            "data_views_${_golden}|--page data-views --theme instrument-${_theme} --width 640 --height 920")
    endforeach ()
    foreach (_case IN LISTS _gallery_cases)
        string(REPLACE "|" ";" _parts "${_case}")
        list(GET _parts 0 _name)
        list(GET _parts 1 _flags)
        separate_arguments(_flag_list NATIVE_COMMAND "${_flags}")
        add_test(NAME gallery_golden_${_name}
            COMMAND gallery --golden ${_gallery_golden_dir}/${_name}.png
                    --artifacts ${_name} ${_flag_list}
            WORKING_DIRECTORY ${_gallery_artifact_dir})
        set_tests_properties(gallery_golden_${_name} PROPERTIES SKIP_REGULAR_EXPRESSION "skipped")
    endforeach ()
endif ()
