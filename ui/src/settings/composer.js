/* Settings → Composer. Default From is preferences.defaultIdentity.
   Default format is preferences.mail.composeFormat. A new draft copies
   both. An open draft keeps its format. */

function messageOf(err) {
  return err instanceof Error ? err.message : String(err);
}

export function createComposerSettings(api, root, options = {}) {
  const select = root.querySelector("#composer-identity");
  const format = root.querySelector("#composer-format");
  if (!select) {
    return {
      refresh: () => Promise.resolve(),
      destroy() {},
    };
  }

  let ticket = 0;

  function report(err) {
    if (typeof options.onError === "function") {
      options.onError(messageOf(err));
    }
  }

  function paint(identities, chosen) {
    select.replaceChildren();
    const empty = select.ownerDocument.createElement("option");
    empty.value = "";
    empty.textContent = "First identity";
    select.append(empty);
    for (const row of Array.isArray(identities) ? identities : []) {
      if (!row || typeof row.id !== "string" || typeof row.raId !== "string") {
        continue;
      }
      const option = select.ownerDocument.createElement("option");
      option.value = `${row.accountId || ""}\t${row.raId}\t${row.id}`;
      option.textContent = typeof row.email === "string" && row.email !== "" ? row.email : row.id;
      select.append(option);
    }
    if (chosen && typeof chosen.raId === "string" && typeof chosen.id === "string") {
      select.value = `${chosen.accountId || ""}\t${chosen.raId}\t${chosen.id}`;
    } else {
      select.value = "";
    }
  }

  function refresh() {
    const mine = ticket + 1;
    ticket = mine;
    return Promise.all([api.identity.list(), api.prefs.get()]).then(([listed, prefs]) => {
      if (mine !== ticket) {
        return null;
      }
      paint(listed && listed.identities, prefs && prefs.defaultIdentity);
      if (format) {
        format.value = prefs && prefs.mail && prefs.mail.composeFormat === "plain" ? "plain" : "html";
      }
      return prefs;
    }).catch((err) => {
      if (mine === ticket) {
        report(err);
      }
      return null;
    });
  }

  select.addEventListener("change", () => {
    const value = select.value;
    const patch = { defaultIdentity: null };
    if (value !== "") {
      const [accountId, raId, id] = value.split("\t");
      patch.defaultIdentity = { accountId, raId, id };
    }
    api.prefs.set(patch).catch(report);
  });

  if (format) {
    format.addEventListener("change", () => {
      const value = format.value === "plain" ? "plain" : "html";
      api.prefs.set({ mail: { composeFormat: value } }).catch(report);
    });
  }

  return { refresh, destroy() { ticket += 1; } };
}
