import { iconClass, iconNode, paintedKey } from "../common/icons/registry.js";
import { createFilterStrip, wrapFilterCaret } from "../common/filter-strip.js";
import { marksOf, toggleMark } from "../common/marks.js";
import { bindRowMenu } from "../common/radial-menu.js";
import { formatTokenTables } from "../formats.js";
import { helpPages } from "./pages.js";
import { moduleToolbar, moduleFooter, mountBar } from "../common/module-bar.js";
import { createSearch } from "../common/search.js";
import { clampSavedSearches, dropSavedSearch, editSavedSearchIcon, paintSavedSearchOptions, promptSavedName, putSavedSearch, savedByQuery } from "../common/saved-searches.js";
import { createTreeController } from "../tree/tree.js";

let tokenSearchText = "";

function tokensMatch(query) {
  if (!tokenSearchText) {
    tokenSearchText = formatTokenTables()
      .map((table) => [table.caption, ...table.columns, ...table.rows.flat()].join("\n"))
      .join("\n")
      .toLowerCase();
  }
  return tokenSearchText.includes(query);
}

/* A blank query keeps every page. A hit is one page: its title, its words,
   its sample, or the token tables. Ancestors are not hits. */
export function filterHelp(pages, query) {
  const q = String(query || "").trim().toLowerCase();
  if (!q) {
    return pages.slice();
  }
  return pages.filter((page) => {
    if (String(page.title || "").toLowerCase().includes(q)) {
      return true;
    }
    if (Array.isArray(page.paragraphs) && page.paragraphs.some((paragraph) => String(paragraph).toLowerCase().includes(q))) {
      return true;
    }
    if (Array.isArray(page.links) && page.links.some((link) => `${link.before || ""} ${link.label || ""} ${link.after || ""}`.toLowerCase().includes(q))) {
      return true;
    }
    if (typeof page.code === "string" && page.code.toLowerCase().includes(q)) {
      return true;
    }
    return page.tokens === true && tokensMatch(q);
  });
}

function paintTable(spec, doc) {
  const table = doc.createElement("table");
  const caption = doc.createElement("caption");
  caption.textContent = spec.caption;
  table.append(caption);
  const head = doc.createElement("thead");
  const headRow = doc.createElement("tr");
  for (const column of spec.columns) {
    const cell = doc.createElement("th");
    cell.scope = "col";
    cell.textContent = column;
    headRow.append(cell);
  }
  head.append(headRow);
  table.append(head);
  const body = doc.createElement("tbody");
  for (const cells of spec.rows) {
    const row = doc.createElement("tr");
    for (const value of cells) {
      const cell = doc.createElement("td");
      cell.textContent = value;
      row.append(cell);
    }
    body.append(row);
  }
  table.append(body);
  return table;
}

/* options.onBack: Back pressed (D-10). The toolbar is built into #help-toolbar
   by the shared module bar: title Help, search right, Back right of search.
   A chevron toggle to the left of the title opens a filter panel that slides
   in from the left and takes the full height of the help index.

   The index is TreeController (id help). Every row is one page. The arrow
   collapses that branch. Collapse, selection, and scroll are
   preferences.ui.trees.help, through options.state and options.onPersist.
   A search or a pressed mark shows the matching pages and the branches
   above them, and does not store that temporary expansion.

   options.icons: the override map, or a function that returns it, so a
   saved icon from Settings survives a re-render.
   options.tooltips: the tooltip host from shell.js. */
export function createHelpView(root, pages = helpPages, options = {}) {
  const doc = root.ownerDocument || document;
  const toolbarHost = root.querySelector("#help-toolbar");
  let helpSearch = null;
  if (toolbarHost && !toolbarHost.querySelector("#help-search")) {
    mountBar(toolbarHost, moduleToolbar({
      title: "Help",
      after: [{ id: "help-back", action: "back", icon: iconClass("help.back"), text: "Back", label: "Back", className: "pav-labeled-action", onClick: () => typeof options.onBack === "function" && options.onBack() }],
    }, doc));
    helpSearch = createSearch({
      id: "help-search",
      label: "Search help",
      placeholder: "Search help",
      history: true,
      entries: options.history,
      live: true,
      debounce: 0,
      runOnLive: false,
      onHistory(rows) {
        if (typeof options.onHistory === "function") {
          options.onHistory(rows);
        }
      },
      onRun(value) {
        if (helpSearch) {
          helpSearch.remember(value);
        }
      },
      paintOptions(menu, close) {
        paintSavedSearchOptions(menu, close, {
          saved: () => savedSearches,
          onSave() {
            return saveHelpSearch(helpSearch ? helpSearch.field.value : query);
          },
          onRun(item) {
            query = item.query;
            if (helpSearch) {
              helpSearch.setValue(item.query);
            }
            apply();
          },
          onIcon(item) {
            return editHelpSearchIcon(item.query);
          },
          onDrop(item) {
            savedSearches = dropSavedSearch(savedSearches, item.query);
            persistHelpSaved();
          },
        });
      },
    }, doc);
    const back = toolbarHost.querySelector("#help-back");
    if (back) {
      toolbarHost.insertBefore(helpSearch.root, back);
    } else {
      toolbarHost.append(helpSearch.root);
    }
  }
  const footerHost = root.querySelector("#help-toolbar-bottom");
  if (footerHost && !footerHost.querySelector("button")) {
    mountBar(footerHost, moduleFooter({
      label: "Help actions",
      onRefresh: () => { if (typeof options.onRefresh === "function") options.onRefresh(); },
      end: [
        { id: "help-copy", action: "copy", icon: iconClass("help.copy"), text: "Copy", label: "Copy topic", className: "pav-labeled-action", onClick: () => {} },
        { id: "help-save", action: "save", icon: iconClass("help.save"), text: "Save", label: "Save topic", className: "pav-labeled-action", onClick: () => {} },
        { id: "help-print", action: "print", icon: iconClass("help.print"), text: "Print", label: "Print topic", className: "pav-labeled-action", onClick: () => {} },
      ],
    }, doc));
  }
  const titleSpan = toolbarHost && toolbarHost.querySelector(".pav-module-title");
  const chevron = doc.createElement("button");
  chevron.type = "button";
  chevron.id = "help-filter-toggle";
  chevron.className = "help-filter-chevron pav-filter-chevron";
  chevron.setAttribute("aria-label", "Toggle filter panel");
  chevron.setAttribute("aria-pressed", "false");
  chevron.dataset.pavTip = "Toggle filter panel";
  chevron.dataset.pavTipSide = "left";
  const chevronIcon = iconNode("ui.disclosure", { icons: iconMap(), documentRef: doc });
  wrapFilterCaret(chevron, chevronIcon);
  if (titleSpan && titleSpan.parentNode) {
    titleSpan.parentNode.insertBefore(chevron, titleSpan);
  }
  if (titleSpan && titleSpan.parentNode && !titleSpan.parentNode.querySelector(".help-filter-separator")) {
    const separator = doc.createElement("div");
    separator.className = "help-filter-separator";
    separator.setAttribute("aria-hidden", "true");
    titleSpan.parentNode.insertBefore(separator, titleSpan);
  }
  paintTitleIcon();

  const split = root.querySelector(".help-content");
  const index = root.querySelector("#help-index");
  const article = root.querySelector("#help-article");
  let filterPanel = root.querySelector("#help-filter-panel");
  if (!filterPanel && split) {
    filterPanel = doc.createElement("div");
    filterPanel.id = "help-filter-panel";
    filterPanel.className = "help-filter-panel pav-filter-panel";
    filterPanel.setAttribute("aria-hidden", "true");
    split.insertBefore(filterPanel, index);
  }
  if (filterPanel) {
    filterPanel.classList.add("pav-filter-panel");
  }
  const backButton = root.querySelector("#help-back");
  if (backButton) {
    backButton.disabled = true;
  }

  const byId = new Map(pages.map((page) => [page.id, page]));
  const saved = options.state && typeof options.state === "object" ? options.state : {};
  const savedExpanded = Array.isArray(saved.expanded) ? saved.expanded.filter((id) => typeof id === "string") : [];
  const requested = typeof saved.selected === "string" ? saved.selected : "";
  const initialSelected = byId.has(requested) ? requested : (pages[0] ? pages[0].id : "");
  let selectedParent = byId.get(initialSelected)?.parentId || null;
  while (selectedParent) {
    if (!savedExpanded.includes(selectedParent)) {
      savedExpanded.push(selectedParent);
    }
    selectedParent = byId.get(selectedParent)?.parentId || null;
  }
  let savedScroll = typeof saved.scroll === "number" && Number.isFinite(saved.scroll) && saved.scroll >= 0 ? saved.scroll : 0;
  let query = "";
  let markPressed = [];
  const helpMarks = new Map();
  let filtering = false;
  let strip = null;
  let savedSearches = clampSavedSearches(options.savedSearches);
  let rowMenu = null;
  let snapshot = null;
  let showArticle = true;
  let ignoreScroll = false;
  let scrollTimer = 0;
  let pinRow = "";
  let emptyNote = null;

  function iconMap() {
    if (typeof options.icons === "function") {
      return options.icons() || {};
    }
    return options.icons && typeof options.icons === "object" ? options.icons : {};
  }

  function paintTitleIcon() {
    if (!titleSpan) {
      return;
    }
    const mark = iconNode("nav.help", { icons: iconMap(), documentRef: doc });
    if (!mark) {
      return;
    }
    const current = titleSpan.querySelector(".icon, svg, i, img");
    if (current) {
      current.replaceWith(mark);
    } else {
      titleSpan.prepend(mark);
    }
  }

  function wrappedPersist(treeId, patch) {
    if (typeof options.onPersist !== "function" || !patch) {
      return;
    }
    const next = { ...patch };
    if (filtering) {
      delete next.expanded;
      delete next.scroll;
    }
    if (Object.keys(next).length === 0) {
      return;
    }
    options.onPersist(treeId, next);
  }

  function toTreeNodes(list) {
    const ids = new Set(list.map((page) => page.id));
    return list.map((page) => {
      const cls = iconClass(page.iconKey) || "fa-solid fa-file-lines";
      return {
        id: page.id,
        parentId: page.parentId && ids.has(page.parentId) ? page.parentId : null,
        label: page.title,
        order: page.order,
        hasChildren: list.some((other) => other.parentId === page.id),
        icon: `${cls} icon`,
        iconKey: page.iconKey,
        marks: marksOf({ marks: helpMarks.get(page.id) || [] }),
      };
    });
  }

  let tree = null;
  if (index) {
    tree = createTreeController(index, {
      id: "help",
      label: "Help topics",
      nodes: toTreeNodes(pages),
      state: { expanded: savedExpanded, selected: initialSelected || null },
      regions: ["leading", "label"],
      onPersist: wrappedPersist,
      onRender: tagRows,
    });
    if (requested !== initialSelected && initialSelected) {
      wrappedPersist("help", { selected: initialSelected });
    }
  }

  function tagRows() {
    if (!tree) {
      return;
    }
    const icons = iconMap();
    for (const row of tree.container.querySelectorAll('[role="treeitem"]')) {
      const page = byId.get(row.dataset.nodeId || "");
      if (!page) {
        continue;
      }
      row.dataset.help = page.page;
      row.dataset.helpPage = page.page;
      if (page.section) {
        row.dataset.helpSection = page.section;
      } else {
        delete row.dataset.helpSection;
      }
      const region = row.querySelector("[data-region='leading']");
      const current = region && region.firstElementChild;
      if (!current || !page.iconKey || current.classList.contains("tree-row-disclosure")) {
        continue;
      }
      if (paintedKey(current) === page.iconKey) {
        continue;
      }
      const painted = iconNode(page.iconKey, { icons, documentRef: doc });
      if (painted) {
        current.replaceWith(painted);
      }
    }
  }

  function restoreScroll() {
    if (!index || filtering) {
      return;
    }
    ignoreScroll = true;
    index.scrollTop = savedScroll;
    ignoreScroll = false;
  }

  function paintArticle() {
    if (!article) {
      return;
    }
    article.replaceChildren();
    article.removeAttribute("aria-labelledby");
    article.removeAttribute("aria-label");
    article.scrollTop = 0;
    const selected = tree ? tree.viewState.selected : "";
    const page = showArticle && selected ? byId.get(selected) : null;
    if (!page) {
      const empty = doc.createElement("p");
      empty.className = "empty";
      empty.textContent = "No matching pages.";
      article.append(empty);
      return;
    }
    if (page.id === "license") {
      article.setAttribute("aria-label", page.title);
      const license = doc.createElement("pre");
      license.className = "help-license";
      license.textContent = page.code;
      article.append(license);
      return;
    }
    const title = doc.createElement("h2");
    title.id = "help-title";
    title.textContent = page.title;
    if (page.id === "app") {
      const lockup = doc.createElement("div");
      lockup.className = "pav-mark-lockup";
      const mark = doc.createElement("img");
      mark.src = "/mark.png";
      mark.alt = "";
      lockup.append(mark, title);
      article.append(lockup);
    } else {
      article.append(title);
    }
    article.setAttribute("aria-labelledby", "help-title");
    if (page.id === "app") {
      const facts = doc.createElement("div");
      facts.className = "help-build-facts";
      article.append(facts);
      void fillAppFacts(facts);
    }
    const linkAt = Number.isInteger(page.linksAfter) ? page.linksAfter : page.paragraphs.length - 1;
    page.paragraphs.forEach((paragraph, index) => {
      const p = doc.createElement("p");
      p.textContent = paragraph;
      article.append(p);
      if (index === linkAt) {
        paintLinks(page);
      }
    });
    if (page.paragraphs.length === 0 || linkAt >= page.paragraphs.length) {
      paintLinks(page);
    }
    if (typeof page.code === "string" && page.code !== "") {
      const sample = doc.createElement("pre");
      sample.className = "help-code";
      sample.textContent = page.code;
      article.append(sample);
    }
    if (page.tokens) {
      for (const spec of formatTokenTables()) {
        article.append(paintTable(spec, doc));
      }
    }
  }

  async function fillAppFacts(host) {
    if (!options.api || !options.api.system || typeof options.api.system.version !== "function") {
      return;
    }
    try {
      const info = await options.api.system.version();
      if (!host.isConnected || !info) {
        return;
      }
      const rows = [
        ["Architecture", info.arch],
        ["Operating system", info.os],
        ["Release date", info.releaseDate],
        ["API version", info.apiVersion],
      ];
      host.replaceChildren();
      for (const [label, value] of rows) {
        if (value === undefined || value === null || value === "") {
          continue;
        }
        const line = doc.createElement("p");
        line.textContent = `${label}: ${value}`;
        host.append(line);
      }
    } catch {
      /* The mark and version stay visible when the command is unavailable. */
    }
  }

  function paintLinks(page) {
    if (!Array.isArray(page.links)) {
      return;
    }
    for (const link of page.links) {
      const target = byId.get(link.id);
      if (!target || !link.label) {
        continue;
      }
      const line = doc.createElement("p");
      line.className = "help-links";
      if (link.before) {
        line.append(link.before);
      }
      const button = doc.createElement("button");
      button.type = "button";
      button.className = "help-page-link";
      button.textContent = link.label;
      button.addEventListener("click", () => {
        open(target.page, target.section);
      });
      line.append(button);
      if (link.after) {
        line.append(link.after);
      }
      article.append(line);
    }
  }

  function afterSelect() {
    paintArticle();
    if (pinRow) {
      const id = pinRow;
      pinRow = "";
      restoreScroll();
      const row = tree.getRow(id);
      if (row && typeof row.scrollIntoView === "function") {
        ignoreScroll = true;
        row.scrollIntoView({ block: "nearest" });
        ignoreScroll = false;
      }
      if (index && !filtering) {
        savedScroll = index.scrollTop;
        wrappedPersist("help", { scroll: savedScroll });
      }
      return;
    }
    restoreScroll();
  }

  if (tree) {
    tree.onSelect(afterSelect);
  }

  function wrappedSelect(id) {
    if (!tree) {
      return;
    }
    ignoreScroll = true;
    try {
      tree.select(id);
    } finally {
      ignoreScroll = false;
    }
  }

  function showEmpty(on) {
    if (!index) {
      return;
    }
    if (on) {
      if (!emptyNote) {
        emptyNote = doc.createElement("p");
        emptyNote.className = "empty";
        emptyNote.textContent = "No matching pages.";
        index.append(emptyNote);
      }
      return;
    }
    if (emptyNote) {
      emptyNote.remove();
      emptyNote = null;
    }
  }

  function replaceNodes(list) {
    if (!tree) {
      return;
    }
    ignoreScroll = true;
    try {
      tree.setNodes(toTreeNodes(list));
      if (filtering) {
        for (const page of list) {
          if (list.some((other) => other.parentId === page.id)) {
            tree.viewState.expand(page.id);
          }
        }
        tree.render();
      }
      tagRows();
      restoreScroll();
    } finally {
      ignoreScroll = false;
    }
  }

  function setFiltering(on) {
    if (!tree) {
      filtering = on;
      return;
    }
    if (on) {
      if (!filtering) {
        snapshot = [...tree.viewState.expanded];
        filtering = true;
      }
      return;
    }
    if (!filtering) {
      return;
    }
    filtering = false;
    if (snapshot) {
      tree.viewState.restoreAll(snapshot);
      snapshot = null;
    }
    let parent = byId.get(tree.viewState.selected || "")?.parentId || null;
    while (parent) {
      tree.viewState.expand(parent);
      parent = byId.get(parent)?.parentId || null;
    }
    wrappedPersist("help", { expanded: [...tree.viewState.expanded] });
  }

  function withAncestors(matches) {
    const seen = new Set();
    const out = [];
    function add(page) {
      if (!page || seen.has(page.id)) {
        return;
      }
      seen.add(page.id);
      if (page.parentId) {
        add(byId.get(page.parentId));
      }
      out.push(page);
    }
    for (const page of matches) {
      add(page);
    }
    out.sort((a, b) => a.order - b.order || (a.id < b.id ? -1 : 1));
    return out;
  }

  function visibleMatches() {
    return filterHelp(pages, query);
  }

  function apply() {
    const matches = visibleMatches();
    const active = String(query || "").trim() !== "" || markPressed.length > 0;
    setFiltering(active);
    showArticle = matches.length > 0;
    if (!tree) {
      paintArticle();
      return;
    }
    if (matches.length === 0) {
      replaceNodes([]);
      showEmpty(true);
      paintArticle();
      return;
    }
    showEmpty(false);
    const visible = withAncestors(matches);
    const visibleIds = new Set(visible.map((page) => page.id));
    replaceNodes(visible);
    if (tree && typeof tree.setMarkFilter === "function") {
      tree.setMarkFilter(markPressed);
    }
    if (!visibleIds.has(tree.viewState.selected)) {
      wrappedSelect(matches[0].id);
      return;
    }
    paintArticle();
  }

  function persistHelpSaved() {
    if (typeof options.onSavedSearches === "function") {
      options.onSavedSearches(savedSearches);
    }
    if (strip && typeof strip.setSaved === "function") {
      strip.setSaved(savedSearches);
    }
    if (helpSearch && typeof helpSearch.refreshHistory === "function") {
      helpSearch.refreshHistory();
    }
  }

  async function saveHelpSearch(queryText) {
    const text = typeof queryText === "string" ? queryText.trim() : "";
    if (text === "") {
      return;
    }
    if (savedByQuery(savedSearches, text)) {
      savedSearches = dropSavedSearch(savedSearches, text);
      persistHelpSaved();
      return;
    }
    const name = await promptSavedName(options.prompt, text);
    if (name === "") {
      return;
    }
    savedSearches = putSavedSearch(savedSearches, text, name);
    persistHelpSaved();
  }

  async function editHelpSearchIcon(queryText) {
    savedSearches = await editSavedSearchIcon({
      query: queryText,
      saved: savedSearches,
      prompt: options.prompt,
      parent: root,
      openIconWizard: options.openIconWizard,
      libraries: options.iconLibraries,
      recent: options.iconRecent,
      swatches: options.swatches,
      confirm: options.iconConfirm,
      search: options.iconSearch,
      storeSvg: options.storeSvg,
      storePng: options.storePng,
      pickFile: options.pickFile,
    });
    persistHelpSaved();
  }

  function onInput() {
    query = search.value;
    apply();
  }

  function onKey(event) {
    if (event.key === "Escape") {
      if (event.defaultPrevented) {
        return;
      }
      search.value = "";
      query = "";
      apply();
      if (helpSearch) {
        helpSearch.setValue("");
      }
      return;
    }
    if (event.key !== "Enter") {
      return;
    }
    if (helpSearch) {
      helpSearch.remember(search.value);
    }
    const hits = visibleMatches();
    if (hits.length === 0 || !tree) {
      return;
    }
    wrappedSelect(hits[0].id);
  }

  function onIndexClick(event) {
    const button = event.target instanceof Element ? event.target.closest('[role="treeitem"]') : null;
    if (!button || !tree || !tree.container.contains(button)) {
      return;
    }
    event.stopPropagation();
    const nodeId = button.dataset.nodeId;
    if (!nodeId) {
      return;
    }
    if (event.detail > 1) {
      wrappedSelect(nodeId);
      return;
    }
    const disclosure = button.querySelector(".tree-row-disclosure");
    if (disclosure) {
      const box = disclosure.getBoundingClientRect();
      const onArrow = box.width > 0 && box.height > 0
        && event.clientX >= box.left && event.clientX <= box.right
        && event.clientY >= box.top && event.clientY <= box.bottom;
      if (onArrow) {
        tree.toggleExpand(nodeId);
        return;
      }
    }
    wrappedSelect(nodeId);
  }

  function onToggle() {
    const expanded = chevron.getAttribute("aria-pressed") === "true";
    chevron.setAttribute("aria-pressed", String(!expanded));
    if (filterPanel) {
      filterPanel.setAttribute("aria-hidden", String(expanded));
    }
    if (split) {
      split.classList.toggle("help-filter-open", !expanded);
    }
  }

  function onChevronKey(event) {
    if (event.key === "Enter" || event.key === " ") {
      event.preventDefault();
      onToggle();
    }
  }

  function onScroll() {
    if (filtering || ignoreScroll || !index) {
      return;
    }
    window.clearTimeout(scrollTimer);
    scrollTimer = window.setTimeout(() => {
      if (filtering || ignoreScroll || !index) {
        return;
      }
      savedScroll = index.scrollTop;
      wrappedPersist("help", { scroll: savedScroll });
    }, 200);
  }

  const search = root.querySelector("#help-search");
  if (search) {
    search.addEventListener("input", onInput);
    search.addEventListener("keydown", onKey);
  }
  if (index) {
    index.addEventListener("click", onIndexClick);
    index.addEventListener("scroll", onScroll);
  }
  if (chevron && filterPanel) {
    chevron.addEventListener("click", onToggle);
    chevron.addEventListener("keydown", onChevronKey);
  }
  if (filterPanel) {
    strip = createFilterStrip(filterPanel, {
      tooltips: options.tooltips,
      savedSearches: () => savedSearches,
      onSaved(item) {
        query = item.query;
        if (helpSearch) {
          helpSearch.setValue(item.query);
        } else if (search) {
          search.value = item.query;
        }
        apply();
      },
      onChange(pressed, action) {
        if (action === "all") {
          if (!query && !markPressed.length) {
            return;
          }
          query = "";
          if (helpSearch) {
            helpSearch.setValue("");
          } else if (search) {
            search.value = "";
          }
        }
        markPressed = pressed;
        apply();
      },
      onExpand() {
        if (tree && typeof tree.expandAll === "function") {
          tree.expandAll();
        }
      },
      onCollapse() {
        if (tree && typeof tree.collapseAllReset === "function") {
          tree.collapseAllReset();
        }
      },
    });
  }
  if (tree) {
    rowMenu = bindRowMenu(tree.container, {
      rowData(row) {
        const page = byId.get(row.dataset.nodeId || "");
        if (!page) {
          return null;
        }
        return { id: page.id, marks: helpMarks.get(page.id) || [] };
      },
      onSelect(row) {
        const nodeId = row.dataset.nodeId || "";
        if (nodeId) {
          wrappedSelect(nodeId);
        }
      },
      selectedRow() {
        const id = tree.viewState.selected;
        return id ? tree.getRow(id) : null;
      },
      onMark(data, name, on) {
        void setHelpMark(data.id, name, on);
      },
    });
  }
  void loadHelpMarks();
  apply();

  async function loadHelpMarks() {
    if (!options.api || !options.api.mark || typeof options.api.mark.list !== "function") {
      return;
    }
    try {
      const reply = await options.api.mark.list();
      const rows = reply && Array.isArray(reply.help) ? reply.help : [];
      helpMarks.clear();
      for (const row of rows) {
        if (row && typeof row.id === "string") {
          helpMarks.set(row.id, marksOf(row));
        }
      }
      apply();
    } catch {
      /* Marks stay as they are. */
    }
  }

  async function setHelpMark(id, name, on) {
    const next = on ? [...new Set([...(helpMarks.get(id) || []), name])] : (helpMarks.get(id) || []).filter((item) => item !== name);
    helpMarks.set(id, next);
    if (options.api && options.api.mark && typeof options.api.mark.set === "function") {
      try {
        const reply = await options.api.mark.set({ kind: "help", id, mark: name, on });
        if (reply && Array.isArray(reply.marks)) {
          helpMarks.set(id, marksOf(reply));
        }
      } catch {
        helpMarks.set(id, toggleMark(next, name));
      }
    }
    apply();
  }

  function open(pageId, sectionId) {
    const node = findNode(pageId, sectionId);
    if (!node || !tree) {
      return false;
    }
    const rebuild = filtering || query !== "" || markPressed.length > 0;
    query = "";
    if (search) {
      search.value = "";
    }
    if (markPressed.length > 0 && strip) {
      strip.clear();
      markPressed = [];
    }
    setFiltering(false);
    showArticle = true;
    showEmpty(false);
    if (rebuild) {
      replaceNodes(pages);
    }
    const chain = [];
    let parent = node.parentId;
    while (parent) {
      chain.push(parent);
      parent = byId.get(parent)?.parentId || null;
    }
    for (let i = chain.length - 1; i >= 0; i -= 1) {
      tree.expand(chain[i]);
    }
    pinRow = node.id;
    wrappedSelect(node.id);
    return true;
  }

  function findNode(pageId, sectionId) {
    if (sectionId) {
      const hit = pages.find((page) => page.page === pageId && page.section === sectionId);
      if (hit) {
        return hit;
      }
    }
    return pages.find((page) => page.id === pageId) || null;
  }

  return {
    open,
    setBackEnabled(on) {
      if (backButton) {
        backButton.disabled = !on;
      }
    },
    destroy() {
      window.clearTimeout(scrollTimer);
      if (index && !filtering) {
        savedScroll = index.scrollTop;
        wrappedPersist("help", { scroll: savedScroll });
      }
      if (search) {
        search.removeEventListener("input", onInput);
        search.removeEventListener("keydown", onKey);
      }
      if (helpSearch) {
        helpSearch.stop();
      }
      if (index) {
        index.removeEventListener("click", onIndexClick);
        index.removeEventListener("scroll", onScroll);
      }
      if (chevron) {
        chevron.removeEventListener("click", onToggle);
        chevron.removeEventListener("keydown", onChevronKey);
      }
      if (strip) {
        strip.stop();
      }
      if (rowMenu) {
        rowMenu.stop();
      }
      if (tree) {
        tree.destroy();
      }
    },
  };
}
