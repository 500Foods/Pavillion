# UI — FILTERS

A working reference, not a Lock. The locks that own filtering live in their letters:
- `docs/E-TREE.md` Lock controls the mailbox tree. Star and Heart are marks on the shared strip. Ghost stays out.
- `docs/D-UI.md` Lock controls the shared module-bar search field.
- `docs/Q-SEARCH.md` Lock controls mail search (local and server).
- `docs/H-LOGGING.md` Lock controls the log level, subsystem, and text filters.
- `docs/N-MAIL.md` Lock controls mail list rows and `$deleted`.

This page collects the conventions every module should follow when it lets the
user narrow a list of rows, so all tree views and all Tabulator views filter the
same way.

## Status

The shared strip and the radial menu are in place (2026-12-21) on the Mail list, the mailbox tree, Help, and Accounts. The Accounts search field still follows the substring pattern. Files will pick up both when it gets a search field.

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
- On a plain-DOM tree, the shared strip sits in a panel opened by a chevron
  on the module bar. Star and Heart on that strip are marks. Ghost is not
  on the strip.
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
- Mail list, mailbox tree, Help, and Accounts: rows that already carry every pressed mark. All clears those marks.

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

Help, Mail, the mailbox tree, and Accounts use the shared strip in `ui/src/common/filter-strip.js`. Help's panel is `#help-filter-panel`. Mail's list panel is `#mail-filter-panel`. The mailbox tree uses `#mail-tree-filter-panel`. Accounts uses `#accounts-filter-panel`. CSS is `pav-filter-*` in `ui/public/styles/theme.css`.

- **Toggle:** a chevron button (`fa-chevron-right`, `aria-pressed`, label "Toggle filter panel") is inserted before the module toolbar's `.pav-module-title`, followed by a 1px separator that matches the search field border. Closed, the glyph points right. Open, it turns 180° and points left. See the D Lock.
- **Panel:** a full-height column, inserted as the first child of the module's content flex row, before the index. Closed, it is `width: 0; opacity: 0` with `aria-hidden="true"`. Open, it is `width: var(--pav-help-filter-width)` with a right border, and width and opacity animate over `--pav-help-transition`. That width is the chevron's box times Filters zoom. The panel's right border lines up with the chevron separator when Filters and Button bars are the same scale.
- **Zoom:** the strip follows Button bars. Its width is the chevron's width. Ctrl+wheel over a strip changes Button bars. Settings → Zooms has no Filters row. Each chip keeps a 1em square in the line. Each icon is the chevron's size and sits in the horizontal center of the bar.
- **State:** Pressed marks live in memory only and are not persisted.

## Shared strip and radial menu (2026-12-21)

Andrew, 2026-12-21. Recorded in the D Lock. Built the same day.

The strip filters rows that already carry a mark. It does not write a mark.

Top to bottom:

1. **All** clears every filter on the attached view.
2. **Expand all** and **Collapse all** open or close the attached tree, or the groups of an attached table. A flat list has nothing to open, and those two do nothing there.
3. A thin horizontal line.
4. **Heart, Star, Bookmark, Tag, Clock, Briefcase.** Each icon is a Settings → Icons key. A pressed tag shows rows that already carry that mark. The tags combine. All clears them.

The chevron points right when the strip is closed and left when it is open, turning 180° between those. Icons: `filter.all`, `filter.expand`, `filter.collapse`, `filter.heart`, `filter.star`, `filter.bookmark`, `filter.tag`, `filter.clock`, `filter.briefcase`.

Applying a mark is a radial menu on the row, two clicks, with no mode to remember.

- There is no hover icon on the row.
- Right-click, Shift-click, or the Menu key opens the radial menu, centered on the pointer. Shift+F10 does the same as the Menu key.
- The twelve icons sit on a clock. The six marks sit at 9, 10, 11, 12, 1, and 2. The six actions sit at 3, 4, 5, 6, 7, and 8. Hovering an icon scales it 25% larger. The resting icons do not overlap. The radial menu has no tooltips. The menu fades in over about 200 ms and turns 60° clockwise into place. The icons stay upright while the ring turns. When the pointer leaves the outer edge of the circle, the menu fades out and unwinds those 60° back. Reduced motion skips the fade and the turn. A click inside the circle that is not on an icon closes it.
- Each mark toggles. The row shows the marks that are on.
- The placeholders are Move, Copy, Reply, Forward, Delete, and Reload (`row.move`, `row.copy`, `row.reply`, `row.forward`, `row.delete`, `row.reload`). A screen may put Export in one of those slots when that screen is built. The placeholders have no commands yet.
- A tab view or a tree view that shows at least one row always has a selected row. The Menu key opens the radial menu on that row. An empty view has no selection. When the view first has rows and none is stored, the first shown row is selected. When the selected row is filtered out or removed, the next shown row is selected, or the previous shown row when the missing row was last. A collapsed tree row is not shown: if the selected node is inside a closed branch, the nearest shown ancestor is selected. On the Mail list, that selection opens the message. Selecting the message already open in the reading pane does not load it again.

The mailbox tree's Star and Heart toolbar buttons move into this strip. Ghost stays out. Right-click on that tree opens the radial menu. Hide account waits for a later slot. E-5 still owns named presets. A mark lives on the row's own record: mail and mailbox `keywords`, the account object's `keywords`, and `help_mark` for a Help page. The write is local until M-6.

The strip is `ui/src/common/filter-strip.js`. The radial menu is `ui/src/common/radial-menu.js`.
