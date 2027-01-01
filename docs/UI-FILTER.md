# UI — FILTERS

A working reference, not a Lock. The locks that own filtering live in their letters:
- `docs/E-TREE.md` Lock controls the mailbox tree. Star and Heart are marks on the shared strip. Ghost stays out.
- `docs/D-UI.md` Lock controls the shared module-bar search field, the filter strip, and the radial menu.
- `docs/Q-SEARCH.md` Lock controls mail search (local and server).
- `docs/H-LOGGING.md` Lock controls the log level, subsystem, and text filters.
- `docs/N-MAIL.md` Lock controls mail list rows and `$deleted`.

This page collects the conventions every module should follow when it lets the
user narrow a list of rows, so all tree views and all Tabulator views filter the
same way. A later tab view or tree view copies this page. It does not invent a
second search field, a second filter strip, or a second footer layout.

## Status

The shared strip and the radial menu are on the Mail list, the mailbox tree, Help, Accounts, and Icons. From I-3 they are also on Activities, Logs, and Watchdogs. From S-2 they are also on the Contacts nav and the Contacts list. The Contacts list strip has Domain, which groups by the first email address domain. Mail, Help, Accounts, Icons, Libraries, Assets, and from I-3 Activities, Logs, and Watchdogs use the shared search control, with history and options. Libraries and Assets have that search and do not yet have the filter strip. Files will pick up both when it gets a search field. The Icon Wizard catalog search uses the field alone, with the same glass, placeholder size, and clear icon as the shared search.

## The pattern

A filter narrows what renders, not what is stored. Clearing the filter restores
every row, and filtering never changes a row id, parentage, or backend data.
The filter text is a plain, case-insensitive substring over the columns a
module declares, set on the shared `FilterModule` (`table.setFilter(fn)`) or on
the tree renderer's `visibleNodes` predicate. An empty string or a cleared
field removes the filter. Escape clears it. Mail search is the query syntax in
the Q Lock, not that substring.

### Placement

- On a Tabulator table, the search field is the shared search control on the
  module toolbar. The column chooser opens from the row-indicator header, not
  from a second toolbar button. From I-3, Activities, Logs, and Watchdogs use
  that same first column and chooser. The field sets `table.setFilter(fn)` from the
  typed value. Empty groups disappear.
- On a plain-DOM tree, the shared strip sits in a panel opened by a chevron
  on the module bar, or on the mailbox Button bars header. Star and Heart on
  that strip are marks. Ghost is not on the strip.
- The keyboard focus matters: `/` focuses Mail search. Ctrl+K focuses the
  search of the active section. On Mail, Help, Accounts, Icons, Libraries, and
  Assets that field is the shared search control. Typing searches. Escape
  clears it. On the other modules Escape clears the substring filter, and Enter
  is not swallowed.

### What is filtered

- Accounts: name, number, email, username, and the server label. (D-Q17)
- Mail list: sender/recipient name, subject, and preview text. Mail search uses the Q syntax.
- Icons: name, label, key, set, or Icon Format.
- Libraries and Assets: the columns that view already matches.
- Files: name and path.
- Activities: Action, account number, account name, title, detail, and error. Pressed marks also apply.
- Logs: severity level, subsystem, and a text search over the display line. Pressed marks also apply.
- Watchdogs: side, name, last JS operation, and the other shown columns. Pressed marks also apply.
- Mail list, mailbox tree, Help, Accounts, and Icons: rows that already carry every pressed mark. All clears those marks.

### Persistence

A module search stays in memory while that tab is open. History and saved
searches survive a restart in `preferences.ui`. The core does not read those
keys. The page clamps them. A new view that stores history or saved searches
needs its own keys in the F Lock and the B Lock first.

| View | History | Saved searches |
| --- | --- | --- |
| Mail | `preferences.ui.searchHistory` | `preferences.ui.savedSearches` |
| Help | `preferences.ui.helpSearchHistory` | `preferences.ui.helpSavedSearches` |
| Accounts | `preferences.ui.accountsSearchHistory` | `preferences.ui.accountsSavedSearches` |
| Icons | `preferences.ui.iconsSearchHistory` | `preferences.ui.iconsSavedSearches` |
| Libraries | `preferences.ui.librariesSearchHistory` | `preferences.ui.librariesSavedSearches` |
| Assets | `preferences.ui.assetsSearchHistory` | `preferences.ui.assetsSavedSearches` |
| Activities | `preferences.ui.activitySearchHistory` | `preferences.ui.activitySavedSearches` |
| Logs | `preferences.ui.logSearchHistory` | `preferences.ui.logSavedSearches` |
| Watchdogs | `preferences.ui.watchdogSearchHistory` | `preferences.ui.watchdogSavedSearches` |
| Contacts | `preferences.ui.contactsSearchHistory` | `preferences.ui.contactsSavedSearches` |

A history entry is `{query, at, pinned}`, at most 20, newest first. A saved
search is `{ id, name, query, icon? }`. A missing icon means `ui.search.glass`.
The log filters persist in `preferences.ui.log` (H-4). A tree's filter flags
persist in `preferences.ui.trees.<treeId>` (E-TREE.md). Pressed strip marks
live in memory only. The Contacts letter lives in memory only. A restart
starts with no letter pressed.

### Row identity under a filter

Filtering hides rows; it does not renumber them. The selected row stays
selected when it survives, and the keyboard navigator walks only the shown
rows. The module footer's navigator operates on
the shown rows, not the underlying data.

## Adding a new tab view or tree view

Copy an existing view. Accounts and Icons are the table examples. Help is the
tree example. Do not draw a private search field or a private chip row.

1. **Toolbar and footer.** Build them with `moduleToolbar` and `dbNavigator` in `ui/src/common/module-bar.js`. A split table view copies the footer layout below. Every Button bars toolbar has the same height. A single-icon button is one Button bars cell wide, the bar height. A Font Awesome glyph on that button carries `fa-fw`. A line sits on a side that has neither a line nor the window edge, and adjacent icon buttons share one line. The search field fills the bar and does not grow it.
2. **Shared search.** Call `createSearch` in `ui/src/common/search.js`, then `mountSearchOnBar`. A module-wide search paired with a tab view or a tree view uses history and options. Pass `history: true`, the stored entries, `onHistory`, `onRun`, and `paintOptions`. The Wizard catalog search passes `history: false` and no options. That field uses the same glass, placeholder size, and clear icon as the shared search. From I-3, Activities, Logs, and Watchdogs use the shared field. A vertical line sits to the left of the magnifying glass, including on the Activity tab row.
3. **Options menu.** For every view except Mail, call `paintSavedSearchOptions` in `ui/src/common/saved-searches.js`. That paints Save this search, then the saved-search rows. A row shows the icon, the name, a Wizard button, and remove. A click on the name runs the search. The Wizard popup is the same one Accounts opens: `openIconWizard` on the module, filled by the shell. Mail keeps the Q Lock options, then the same saved-search rows at the bottom.
4. **History.** Each history row is the query. Clear history sits at the bottom. Write history when a search runs. Clamp with `clampSearchHistory`.
5. **Filter strip, when the view has marks or groups.** Put a chevron on the left of the toolbar (`pav-filter-chevron help-filter-chevron`, `ui.disclosure`). Wrap the glyph with `wrapFilterCaret`. Put a 1px separator after the chevron. Put the panel as the first child of the content flex row, id `#<view>-filter-panel`, class `pav-filter-panel`, `aria-hidden="true"` while closed. Call `createFilterStrip(panel, options)` and `bindFilterToggle(chevron, panel)`. Tooltip side is left, except the mailbox nav, which uses right.
6. **Strip callbacks.** `onChange(pressed, action)` receives the selected marks and the clicked filter id. All sends `([], "all")` before calling the optional `onAll`. If the same function filters both marks and text, clear the search when `action === "all"` and redraw once, as Help does. Otherwise use `onAll` to clear the linked search. The mailbox strip also clears the Mail search. Calling `strip.clear()` resets only the mark filters and sends no action id. `onExpand` and `onCollapse` call the tree or `table.expandAll` / `table.collapseAll`. `savedSearches` returns that view's list. `onSaved(item)` runs that query. After the saved list changes, call `strip.setSaved(next)`.
7. **Marks.** The strip reads marks. It does not write them. `bindRowMenu` in `ui/src/common/radial-menu.js` opens the radial menu. Right-click, double-click, and Shift-click first select the row. On the Mail list, Shift-click selects a range. A mark write goes through the owning record: mail and mailbox `keywords`, account `keywords`, Help `help_mark`, Icons `preferences.ui.iconMarks`, and from I-3 activity `keywords`, log `keywords`, and watchdog `keywords`.
8. **Settings tables.** Icons, Libraries, and Assets use `mountModuleTable` in `ui/src/settings/split-table.js`. Pass `searchShared: true`, `searchHistory`, `onSearchHistory`, and `paintSearchOptions`. Accounts still builds its own table and uses the same search and strip pieces. All four split the footer the same way.
9. **Prefs.** Clamp the new history and saved-search keys in `ui/src/prefs.js`. Load and save them from the shell. A new key is a Lock change first.
10. **Help and tests.** Update the user Help page and the Developer pages. Add a Vitest that mounts the view, types in the shared field, opens history and options, and, when the strip is present, presses a mark and Collapse all.

### Shared search call

```
import { createSearch, mountSearchOnBar, clampSearchHistory } from "../common/search.js";
import { paintSavedSearchOptions } from "../common/saved-searches.js";

const search = createSearch({
  id: "files-search",
  label: "Search files",
  placeholder: "Search files",
  history: true,
  entries: history,
  live: true,
  debounce: 0,
  runOnLive: false,
  onInput: applySearch,
  onHistory(rows) {
    history = clampSearchHistory(rows);
    saveHistory(history);
  },
  onRun(value) {
    search.remember(value);
    applySearch(value);
  },
  paintOptions(menu, close) {
    paintSavedSearchOptions(menu, close, {
      saved: () => saved,
      onSave() { return saveThisSearch(search.field.value); },
      onRun(item) { runSaved(item); },
      onIcon(item) { return editSavedIcon(item); },
      onDrop(item) { dropSaved(item); },
    });
  },
});
mountSearchOnBar(toolbar, search);
```

`setFilter(null)` removes the predicate so every row shows. A predicate returns
`true` to keep a row. The match is a case-insensitive `String(row.field)
.toLowerCase().includes(value.toLowerCase())`. A pressed mark is a second
predicate: the row must carry every pressed mark.

### Shared strip call

```
import { createFilterStrip, wrapFilterCaret, bindFilterToggle } from "../common/filter-strip.js";

wrapFilterCaret(chevron, iconNode("ui.disclosure", { icons: appliedIcons(), documentRef: document }));
bindFilterToggle(chevron, panel);
const strip = createFilterStrip(panel, {
  tooltips,
  tipSide: "left",
  savedSearches: () => saved,
  onSaved(item) { runSaved(item); },
  onChange(pressed) { applyMarks(pressed); },
  onAll() { clearSearch(); },
  onExpand() { table.expandAll(); },
  onCollapse() { table.collapseAll(); },
});
```

On a tree, `onExpand` and `onCollapse` call the tree controller. A flat list
leaves those two as no-ops.

The All button starts its flip after the synchronous clear callbacks return.
The flip is stepped on the glyph for `--pav-refresh-spin-duration`. Each frame
moves at most 32 ms of that duration, so a long redraw on the same click cannot
skip the turn. Replacing the glyph keeps the current scale on the next frame.
A click during the flip restarts it.

## Split table footer

A Tabulator split shares one full-width toolbar and splits the solid footer at the pane divider. Copy Accounts, or Icons for a settings table. Do not put one full-width footer under the whole split.

```
toolbar
split
  left pane (column)
    list (table, and the filter strip when that view has one)
    navigator footer
  split-resize
  right pane (column)
    detail
    detail footer
```

- The left footer is `dbNavigator`. Order: First record, Previous page, Previous record, a blank space, Reload, Add, Clone, Delete, Export, Settings, a blank space, Next record, Next page, Last record. The two blanks share the spare width equally. A navigator action that this table will never run is hidden. An action that depends on the current selection stays visible and disables when it cannot run. Activities, Logs, and Watchdogs hide Add, Clone, and Delete. Settings → Shortcuts is a full-width table, not a split. Its navigator keeps First, Previous page, Previous, Next, Next page, and Last, hides the other middle actions, and puts labeled Defaults in the middle. Defaults has no divider line before it and none after it (Andrew, 2026-12-24).
- The right footer is `detailFooter`. It belongs to the selected record: status, Save, Delete, Print, Import, Export, or the other actions that record owns. An empty solid bar is allowed when that pane has no actions.
- Record and module actions that are not the navigator leave the list footer and the form. Icons Import, Export, and Revert all sit on the Icons right footer. Libraries Save sits on the Libraries right footer. Assets Delete sits on the Assets right footer, and also stays on the navigator.
- Mail is the list-and-reader split: the navigator under the list, status and statistics under the reader. Mail Attachments is the exception: that table lives in the reader, so the same navigator sits under that table while the tab is selected. That footer is the navigator alone. Its middle is Reload, Save, Open, Save All, Export, and Settings. Add, Clone, and Delete are hidden (Andrew, 2026-12-25).
- Both footers are `.button-bar` rows with the solid `--pav-surface-canvas` ground. The divider meets the toolbar and both footers. Tables keep `fitColumns` and never show a horizontal bar.
- Every Tabulator table has a summary row under the rows. Unless the table already names `bottomCalc`, the first titled data column after the row indicator shows the count of currently shown rows, with thousands separators.
- Contacts (S-2), Files (U-1), Tasks (X-2), and Notes (Y-2) copy this split when those screens land. Calendar grids stay plain DOM.

## Applying it to a table

A settings table that already uses `mountModuleTable` passes `searchShared: true` and the history and options callbacks. A table that builds itself still uses `createTable` and `table.setFilter`. Pass `id`, the short table name. `createTable` uses it for the watchdog breadcrumb `table <id> <rows>` and the table TRACE lines. A missing id becomes `table`. Do not paint a hidden table: keep the rows in memory, and paint once when the view is shown. Several paints in the same turn become one `replaceData`.

```
import { createTable } from "../common/table.js";

const table = createTable(el, {
  id: "files",
  columns: [...],
  data: rows,
  select: true,
  groupBy: "set",
});

function applySearch(value) {
  const text = value.trim();
  table.setFilter((row) => (text === "" || matches(row, text)) && hasMarks(row, pressed));
}
```

## Applying it to a tree

The tree controller already re-evaluates root visibility on each toggle. A
text filter joins the preset buttons: call `render()` after updating the view
state, and `visibleNodes` checks visibility before it pushes a child. Help
does that in `ui/src/help/view.js`. The mailbox tree does it from the shell.

## Notes

- Filter the rendered set, not the model.
- Empty groups must disappear (TABULATOR.md).
- The navigator and the footer counts walk only the shown rows.
- A filter change does not emit a core command unless the module decides to
  persist it.
- Outside data is `textContent`. A saved-search name, a history query, and a
  chip tooltip are outside data.

## Vertical filter panel (2026-10-24, Help)

Help, Mail, the mailbox tree, Accounts, and Icons use the shared strip in `ui/src/common/filter-strip.js`. Help's panel is `#help-filter-panel`. Mail's list panel is `#mail-filter-panel`. The mailbox tree uses `#mail-tree-filter-panel`. Accounts uses `#accounts-filter-panel`. Icons uses `#icons-filter-panel`. CSS is `pav-filter-*` in `ui/public/styles/theme.css`.

- **Toggle:** a chevron button (`fa-chevron-right`, `aria-pressed`, label "Toggle filter panel") is inserted before the module toolbar's `.pav-module-title`, followed by a 1px separator that matches the search field border. On the mailbox nav the chevron and separator sit on a Button bars header, and the strip sits under that header, flush with the left edge and the bottom of the nav. Closed, the glyph points right. Open, it turns 180° and points left. See the D Lock.
- **Panel:** a full-height column, inserted as the first child of the module's content flex row, before the index. Closed, it is `width: 0; opacity: 0` with `aria-hidden="true"`. Open, its width is the chevron's box plus the 1px right border, and width and opacity animate over `--pav-motion`. The box is `border-box`, so the content box equals the chevron and the border sits outside it, on the same line as the separator beside the chevron (Andrew, 2026-12-29). The chevron's box is Button bars zoom.
- **Zoom:** the strip follows Button bars. The open strip's content box is the chevron's width, and the 1px divider sits outside that width. Ctrl+wheel over a strip changes Button bars. Settings → Zooms has no Filters row. Each chip keeps a 1em square in the line. Each chip glyph is 4 px smaller than the bar icon size and sits in the horizontal center of the bar. The chevron uses that same glyph size. The strip has no vertical padding, and there is no gap between chips. Each chip has 8 px of padding above and below the glyph. The glyph is centered in the chip, so Collapse all keeps no padding under the glyph and Expand all keeps no padding above it. That brings the pair 8 px closer. All keeps 12 px above and below the glyph. Every other chip stays at 8 px (Andrew, 2026-12-29). The chips touch. Each divider keeps 4 px above and below the line.
- **State:** Pressed marks live in memory only and are not persisted.

## Shared strip and radial menu (2026-12-21)

Andrew, 2026-12-21. Recorded in the D Lock. Built the same day.

The strip filters rows that already carry a mark. It does not write a mark.

Top to bottom:

1. **All** clears every filter on the attached view, including the search on that view. On the mailbox tree, All also clears the Mail search. A click flips that glyph left to right and back. Reduced motion skips the flip.
2. **Collapse all** and **Expand all** close or open the attached tree, or the groups of an attached table. A flat list has nothing to open, and those two do nothing there. A grouped table has one owner of open state. A collapsing group is treated as closed. Expand all cancels a pending collapse. With `keepGroupSelection: true` (Accounts), both actions keep the selected group open and center the row, or return to the top if there is no matching selection. Leave the timing and scroll to `createTable`; do not refilter or reload from either handler.
3. A thin horizontal line.
4. **Heart, Star, Bookmark, Tag, Clock, Briefcase.** Each icon is a Settings → Icons key. A pressed tag shows rows that already carry that mark. The tags combine. All clears them.
5. A second horizontal line.
6. **Saved searches** for that tree or table. Each chip uses `fa-magnifying-glass` unless that search has its own icon. The tooltip is the search term. A click runs that search. The same list also sits at the bottom of that view's search options.

The chevron points right when the strip is closed and left when it is open, turning 180° between those, over the Motion duration. Icons: `filter.all`, `filter.collapse`, `filter.expand`, `filter.heart`, `filter.star`, `filter.bookmark`, `filter.tag`, `filter.clock`, `filter.briefcase`. Each icon's label is the Settings → Icons label, or the shipped name when that label is empty. The strip tooltip and the radial center hint use that label. A chip or chevron tooltip sits on the left, except on the mailbox nav, where it sits on the right.

Applying a mark is a radial menu on the row, two clicks, with no mode to remember.

- There is no hover icon on the row.
- Right-click, double-click, Shift-click, or the Menu key opens the radial menu, centered on the pointer. Shift+F10 does the same as the Menu key. Right-click, double-click, and Shift-click first select that row. On the Mail list, Shift-click selects a range and does not open the menu (Andrew, 2026-12-23).
- The twelve icons sit on a clock. The six marks sit at 9, 10, 11, 12, 1, and 2. The six actions sit at 3, 4, 5, 6, 7, and 8. An unused slot keeps the empty circle, with no icon and no hint. Hovering or focusing an enabled icon scales it 25% larger. An unused slot and a disabled action do not scale. The resting icon circles touch, and their borders are tangent. Each icon circle is opaque, including a disabled action. An opaque disc of the same color sits under the ring and passes through the center of each icon circle. The radial menu has no tooltips. Hovering or focusing an icon writes that icon's name in the center of the ring, as plain text about 2 px smaller than the body text. A long name wraps inside the open center and stays centered. A disabled assigned action keeps its dimmed icon and shows its name the same way. Radial zoom scales the whole menu, including the icon glyphs. The menu starts at opacity 0, rotated 90° counterclockwise, and scaled to 10%. After that pose is drawn, it fades in, rotates to 0, and scales to 100% over the Motion duration. When the pointer leaves the outer edge, it spins back, shrinks, and fades out over that same duration, and it stays in the page until that time has passed. Reduced motion skips the fade, the turn, and the scale. A click inside the circle that is not on an icon closes it.
- Each mark toggles. A mark that is on has a highlighted ring inside its circle border, so the resting borders stay tangent. Opening the menu again on that row shows the same rings. The row shows the marks that are on.
- On Help, Accounts, and Icons, the right half stays Move, Copy, Reply, Forward, Delete, and Reload (`row.move`, `row.copy`, `row.reply`, `row.forward`, `row.delete`, `row.reload`) until that screen supplies commands. A screen may put Export in one of those slots when that screen is built. On the Mail list, 3 Move, 4 Archive, 5 Unread, 6 Delete, 7 Read, and 8 Flag (Andrew, 2026-12-23). Unread uses `mail.list.unread` (`fa-eye`). On the mailbox tree, 3 New folder (`mail.nav.newFolder`), 4 New smart folder (`mail.nav.newSmart`, enabled on an account), 5 Rename folder (`mail.tree.rename`), 6 Move (`row.move`), 7 Delete (`row.delete`), and 8 Subscribe (`mail.tree.subscribe` or `mail.tree.unsubscribe`). The center shows that icon's name.
- A tab view or a tree view that shows at least one row always has a selected row. The Menu key opens the radial menu on that row. An empty view has no selection. When the view first has rows and none is stored, the first shown row is selected. When the selected row is filtered out or removed, the next shown row is selected, or the previous shown row when the missing row was last. A collapsed tree row is not shown: if the selected node is inside a closed branch, the nearest shown ancestor is selected. On the Mail list, that selection opens the message. Selecting the message already open in the reading pane does not load it again.

The mailbox tree's Star and Heart toolbar buttons move into this strip. Ghost stays out. Right-click or double-click on that tree selects the row and opens the radial menu. Hide account waits for a later slot. E-5 still owns named presets. A mark lives on the row's own record: mail and mailbox `keywords`, the account object's `keywords`, and `help_mark` for a Help page. The write is local until M-6.

The strip is `ui/src/common/filter-strip.js`. The radial menu is `ui/src/common/radial-menu.js`. The search control is `ui/src/common/search.js`. Saved searches are `ui/src/common/saved-searches.js`.

## Lessons learned (2026-12-21 to 2026-12-22)

- One search control and one strip. A later view that draws its own field or its own chips drifts: history, options, saved searches, caret turn, and chip size then have to be fixed twice.
- History is the query list. Saved searches belong in options, and on the strip when that view has one. Mixing pin, save, and icon buttons into history made the list hard to read.
- A saved-search chip paints through `paintSavedChipIcon`. Skipping the `.icon` / `fa-fw` classes left four dots.
- The saved-search Wizard is the Accounts popup. A private Wizard mount missed history, zoom, and search.
- Chip padding settled at 8 px above and below the glyph. 0 px was too tight. 2 px and 4 px were still short. The glyph is centered in the chip, so Collapse all and Expand all keep no padding on the sides that face each other. That is what brings the pair 8 px closer. All keeps 12 px above and below the glyph. Each divider keeps 4 px above and below the line. Every other chip stays at 8 px (Andrew, 2026-12-29).
- Filter glyphs are 4 px smaller than the bar icon. The chevron uses that same size, including Icons and Accounts. A toolbar rule that sized every toolbar button was winning over the chevron until the more specific rule landed.
- The caret turns on `.pav-filter-caret`. Rotating both the `<i>` and the kit `<svg>` made a 180° turn look like 360°.
- Every Button bars toolbar shares one height. A search field with `height: 0` hid the Icons field. Pin the bar height, and let the field fill it.
- Grouped-table open state has one owner: the closed-group set, and `groupStartOpen` reads that set. Tabulator already has `groupToggleElement: "header"`. Extra restore loops, a delayed `hide()`, and uncancelled Motion timers fought each other. A collapsing group is treated as closed. Expand all cancels leftover timers. After a redraw, a closed group is hidden immediately. The rows still animate. Mock tests hid this because hide/show was synchronous and Motion was 0.
- `mountModuleTable` already mounts the shared search when `searchShared` is true. The filter strip is still mounted by the view, the same way Accounts and Icons do it. Libraries and Assets have the search and not the strip.

## Lessons learned (2026-12-23)

- A Tabulator split has two footers. One full-width footer under the whole split left Icons, Libraries, and Assets unlike Mail and Accounts. The navigator belongs under the table. The right footer belongs to the selected record.
- Actions that belong to the record or the module leave the list footer and the form. A later view that leaves Save or Delete on the form, or Import on the navigator bar, drifts.
- `ensureSplit` and the page template have to build the same two panes. A test host with no template still needs the list footer and the detail footer.
- Mail Attachments is the exception: that table is in the reader, so its navigator replaces the reader footer while that tab is selected.

## Lessons learned (2026-12-23 cleanup after I-3)

- Pass `id` to `createTable`. The watchdog breadcrumb and the table TRACE lines use that name. A later table that omits it is recorded as `table`.
- A hidden table does not need a live `replaceData`. Activities keeps the rows while that tab is hidden and paints once when it is shown. Several `activity.changed` events in the same turn paint once.
