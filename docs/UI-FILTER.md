# UI — FILTERS

A working reference, not a Lock. The locks that own filtering live in their letters:
- `docs/E-TREE.md` Lock controls tree root filters (star, heart, ghost).
- `docs/D-UI.md` Lock controls the shared module-bar search field.
- `docs/Q-SEARCH.md` Lock controls mail search (local and server).
- `docs/H-LOGGING.md` Lock controls the log level, subsystem, and text filters.
- `docs/N-MAIL.md` Lock controls mail list rows and `$deleted`.

This page collects the conventions every module should follow when it lets the
user narrow a list of rows, so all tree views and all Tabulator views filter the
same way.

## Status

Partly in place (2026-12-21). The Accounts search field follows the pattern. The vertical filter panel (below) exists in Help. Mail has a Help-style placeholder strip on the workspace toolbar; the chips do not filter yet. The Accounts module does not have a strip yet. Files will pick up both when it gets a search field.

## The pattern

A filter narrows what renders, not what is stored. Clearing the filter restores
every row, and filtering never changes a row id, parentage, or backend data.
The filter text is a plain, case-insensitive substring over the columns a
module declares, set on the shared `FilterModule` (`table.setFilter(fn)`) or on
the tree renderer's `visibleNodes` predicate. An empty string or a cleared
field removes the filter. Escape clears it.

### Placement

- On a Tabulator table, the search field is the `.pav-module-search` input on
  the module toolbar, to the left of the column chooser (TABULATOR.md). It sets
  `table.setFilter(fn)` from the typed value. Empty groups disappear.
- On a plain-DOM tree, the filter buttons (Star, Heart, Ghost) sit in the
  `.tree-toolbar` above the tree, as in E-TREE.md. A future text filter joins
  them on the left of that bar.
- The keyboard focus matters: `/` focuses Mail search. Ctrl+K focuses the
  search of the active section. On Mail and Help that field is the shared
  search control. Typing searches. Escape clears it. On the other modules
  Escape clears the substring filter, and Enter is not swallowed.

### What is filtered

- Accounts: name, number, email, username, and the server label. (D-Q17)
- Mail list: sender/recipient name, subject, and preview text.
- Files: name and path.
- Activity: the Action column and the account label.
- Log: severity level, subsystem, and a text search over the UTC file line.
- Tree roots: favorites, heart set, and infrequent (preset buttons only).

### Persistence

A module search stays in memory while that tab is open and does not survive a
restart. The log filters persist in `preferences.ui.log` (H-4). A tree's filter
flags persist in `preferences.ui.trees.<treeId>` (E-TREE.md). Saved searches in
Mail live in `preferences.ui.savedSearches` (Q-2).

### Row identity under a filter

Filtering hides rows; it does not renumber them. The selected row stays
selected when it survives, and the keyboard navigator walks only the shown
rows. The module footer's Refresh, First, Previous, Next, and Last operate on
the shown rows, not the underlying data.

## Applying it to a table

```
import { createTable } from "../common/table.js";

const table = createTable(el, {
  columns: [...],
  data: rows,
  select: true,
});

setSearch(value) {
  if (value.trim() === "") {
    table.setFilter(null);
  } else {
    table.setFilter((row) => accountMatches(row, value));
  }
}
```

`setFilter(null)` removes the predicate so every row shows. A predicate returns
`true` to keep a row. The match is a case-insensitive `String(row.field)
  .toLowerCase().includes(value.toLowerCase())`.

## Applying it to a tree

The tree controller already re-evaluates root visibility on each toggle. A
text filter joins the preset buttons: call `render()` after updating the view
state, and `visibleNodes` checks visibility before it pushes a child.

## Notes

- Filter the rendered set, not the model.
- Empty groups must disappear (TABULATOR.md).
- The navigator and the footer counts walk only the shown rows.
- A filter change does not emit a core command unless the module decides to
  persist it.

## Vertical filter panel (2026-10-24, Help)

Help has the working strip: `ui/src/help/view.js` (`createHelpView`), markup in `ui/src/shell/template.js` (`#help-filter-panel`), and CSS in `ui/public/styles/theme.css` (`.help-filter-*`). Mail has a placeholder copy (`ui/src/mail/toolbar.js`, `#mail-filter-panel`, `.mail-filter-*`) whose chips do not filter yet. Help's chips are one category at a time (All, Pages, Dev, Settings, Mail). Those chips stay until the shared strip below replaces them.

- **Toggle:** a chevron button (`fa-chevron-right`, `aria-pressed`, label "Toggle filter panel") is inserted before the module toolbar's `.pav-module-title`, followed by a 1px separator that matches the search field border. Closed, the glyph points right. Help and Mail currently rotate it 90° when open, so it points down. The shared strip rotates it 180° so it points left. See the D Lock.
- **Panel:** a full-height column, inserted as the first child of the module's content flex row, before the index. Closed, it is `width: 0; opacity: 0` with `aria-hidden="true"`. Open, it is `width: var(--pav-help-filter-width)` with a right border, and width and opacity animate over `--pav-help-transition`. That width is the chevron's box times Filters zoom. The panel's right border lines up with the chevron separator when Filters and Button bars are the same scale.
- **Zoom:** `shell.js` maps `#help-filter-panel` and `#mail-filter-panel` to `filters` (`preferences.ui.zoom.filters`, labeled Filters, 5%–500%, Shell multiplies it). Later strips use the same key. The chevron stays on `navButtons`. Each chip keeps a 1em square in the line under the glyph.
- **State:** Help's chosen chip lives in memory only and is not persisted.

## Shared strip and radial menu (2026-12-21)

Andrew, 2026-12-21. Recorded in the D Lock. Not built.

The strip filters rows that already carry a mark. It does not write a mark.

Top to bottom:

1. **All** clears every filter on the attached view.
2. **Expand all** and **Collapse all** open or close the attached tree, or the groups of an attached table. A flat list has nothing to open, and those two do nothing there.
3. A thin horizontal line.
4. **Heart, Star, Bookmark, Tag, Clock, Briefcase.** Each icon is a Settings → Icons key. A pressed tag shows rows that already carry that mark. The tags combine. All clears them.

The chevron points right when the strip is closed and left when it is open, turning 180° between those. Icons: `filter.all`, `filter.expand`, `filter.collapse`, `filter.heart`, `filter.star`, `filter.bookmark`, `filter.tag`, `filter.clock`, `filter.briefcase`.

Applying a mark is a radial menu on the row, two clicks, with no mode to remember.

- Hovering a tree row or a table row shows an icon at the far right (`row.menu`).
- Clicking that icon, right-clicking the row, or the Menu key opens the radial menu.
- The left half is those six marks, laid out in a circle. Each one toggles. The row shows the marks that are on.
- The right half is six actions, also in a circle. The placeholders are Move, Copy, Reply, Forward, Delete, and Reload (`row.move`, `row.copy`, `row.reply`, `row.forward`, `row.delete`, `row.reload`). A screen may put Export in one of those slots when that screen is built. The placeholders have no commands yet.
- A tab view or a tree view that shows at least one row always has a selected row. The Menu key opens the radial menu on that row. An empty view has no selection. When the view first has rows and none is stored, the first shown row is selected. When the selected row is filtered out or removed, the next shown row is selected, or the previous shown row when the missing row was last. A collapsed tree row is not shown: if the selected node is inside a closed branch, the nearest shown ancestor is selected. On the Mail list, that selection opens the message. Selecting the message already open in the reading pane does not load it again.

The mailbox tree's Star, Heart, and Ghost toolbar buttons move into this strip when the strip is on that nav. Until then they stay on the toolbar. E-5 still owns named presets.

**To build it:** lift the strip into `ui/src/common/` with neutral `pav-filter-*` classes and `--pav-filter-*` variables in all four theme files. The radial menu is its own widget in that same directory. The D Lock is written. The widget is not.
