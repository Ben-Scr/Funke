// Shared by every page: theme, menus, copy buttons, search, table of contents, API filter.
(() => {
  const root = document.body.dataset.root;
  const page = document.documentElement;
  const store = (key, value) => { try { localStorage.setItem(key, value); } catch { /* private windows */ } };

  document.querySelector(".theme").addEventListener("click", () => {
    const dark = page.dataset.theme ? page.dataset.theme === "dark" : !matchMedia("(prefers-color-scheme: light)").matches;
    page.dataset.theme = dark ? "light" : "dark";
    store("funke-theme", page.dataset.theme);
  });

  function toggles(button, target) {
    if (!button || !target) return;
    button.addEventListener("click", () => {
      const open = button.getAttribute("aria-expanded") !== "true";
      button.setAttribute("aria-expanded", String(open));
      target.classList.toggle("open", open);
    });
  }
  toggles(document.querySelector(".nav-toggle"), document.querySelector(".nav"));
  toggles(document.querySelector(".side-toggle"), document.querySelector(".side"));

  const side = document.querySelector(".side");
  const current = side && side.querySelector("[aria-current]");
  if (current) side.scrollTop = Math.max(0, current.offsetTop - side.clientHeight / 2);

  document.addEventListener("click", async (event) => {
    const button = event.target.closest(".copy");
    if (!button) return;
    const text = button.closest("figure").querySelector("code").textContent;
    try { await navigator.clipboard.writeText(text); button.textContent = "Copied"; }
    catch {
      const range = document.createRange();
      range.selectNodeContents(button.closest("figure").querySelector("code"));
      getSelection().removeAllRanges();
      getSelection().addRange(range);
      button.textContent = "Selected";
    }
    setTimeout(() => { button.textContent = "Copy"; }, 1600);
  });

  // ---- table of contents ----
  const toc = document.querySelector(".toc");
  if (toc) {
    const links = new Map([...toc.querySelectorAll("a")].map((a) => [decodeURIComponent(a.hash.slice(1)), a]));
    const targets = [...links.keys()].map((id) => document.getElementById(id)).filter(Boolean);
    let active = null, waiting = false;
    const update = () => {
      waiting = false;
      let found = targets[0];
      for (const target of targets) if (target.getBoundingClientRect().top < 120) found = target;
      if (innerHeight + scrollY >= document.body.scrollHeight - 4) found = targets[targets.length - 1];
      const link = found && links.get(found.id);
      if (link === active) return;
      if (active) active.removeAttribute("aria-current");
      active = link;
      if (!link) return;
      link.setAttribute("aria-current", "location");
      const top = link.offsetTop, bottom = top + link.offsetHeight;
      if (top < toc.scrollTop + 40 || bottom > toc.scrollTop + toc.clientHeight - 40) toc.scrollTop = top - toc.clientHeight / 2;
    };
    addEventListener("scroll", () => { if (!waiting) { waiting = true; requestAnimationFrame(update); } }, { passive: true });
    update();
  }

  // ---- filter on the API index ----
  const filter = document.getElementById("api-filter");
  if (filter) {
    const rows = [...document.querySelectorAll(".api-list li")].map((row) => [row, row.textContent.toLowerCase()]);
    const none = document.getElementById("api-none");
    const apply = () => {
      const words = filter.value.toLowerCase().split(/\s+/).filter(Boolean);
      let count = 0;
      for (const [row, text] of rows) {
        const match = words.every((word) => text.includes(word));
        row.hidden = !match;
        count += match;
      }
      for (const group of document.querySelectorAll(".api-group, .api-category")) group.hidden = !group.querySelector("li:not([hidden])");
      none.hidden = count > 0;
    };
    filter.addEventListener("input", apply);
    if (filter.value) apply();
  }

  // ---- search ----
  let dialog, input, list, status, index, results = [], chosen = 0;
  const load = () => index ? Promise.resolve() : new Promise((done, failed) => {
    if (window.funkeSearch) { index = prepare(window.funkeSearch); done(); return; }
    const script = document.createElement("script");
    script.src = root + "static/search-index.js";
    script.onload = () => { index = prepare(window.funkeSearch); done(); };
    script.onerror = failed;
    document.head.append(script);
  });

  function prepare(data) {
    const entries = [];
    for (const [name, url, kind, summary, members] of data.types) {
      entries.push({ name, url, label: kind, kind, summary, weight: 3 });
      for (const member of members ? members.split("|") : [])
        entries.push({ name: `${name}.${member}`, short: member, url: `${url}#${member}`, label: "member", kind: "member", summary: "", weight: 0 });
    }
    for (const [title, url, label, summary, headings] of data.pages) {
      entries.push({ name: title, url, label, kind: "page", summary, weight: label === "Manual" ? 1 : 2 });
      for (const [heading, anchor] of headings)
        entries.push({ name: heading, url: `${url}#${anchor}`, label, kind: "page", summary: title, weight: -1 });
    }
    for (const entry of entries) {
      entry.key = (entry.short || entry.name).toLowerCase();
      entry.all = `${entry.name} ${entry.summary}`.toLowerCase();
      // Initials of CamelCase and spaced names, so "rb2" or "gk" find Rigidbody2D and GetKey.
      entry.initials = (entry.short || entry.name).replace(/[^A-Z0-9]/g, "").toLowerCase();
    }
    return entries;
  }

  function score(entry, words, query) {
    let total = entry.weight;
    const full = entry.name.toLowerCase();
    if (full === query || entry.key === query) total += entry.short && full !== query ? 52 : 100;    // a type or guide that starts with the word beats a member named exactly so
    else if (entry.key.startsWith(query)) total += 60 - Math.min(entry.key.length - query.length, 30) * 0.5;
    for (const word of words) {
      if (entry.key.startsWith(word)) total += 24;
      else if (entry.key.includes(word)) total += 14;
      else if (full.includes(word)) total += 10;
      else if (word.length > 1 && entry.initials.startsWith(word)) total += 9;
      else if (entry.kind !== "member" && entry.all.includes(word)) total += 4;
      else return 0;
    }
    return total;
  }

  const escape = (text) => text.replace(/[&<>"]/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" })[c]);

  function choose(next) {
    const rows = list.children;
    if (!rows.length) return;
    chosen = (next + rows.length) % rows.length;
    [...rows].forEach((row, i) => row.setAttribute("aria-selected", String(i === chosen)));
    rows[chosen].scrollIntoView({ block: "nearest" });
    input.setAttribute("aria-activedescendant", rows[chosen].id);
  }

  function search() {
    const query = input.value.trim().toLowerCase().replace(/\(\)$/, "");
    if (!index) return;
    const words = query.split(/[\s]+/).filter(Boolean);
    results = !words.length ? [] : index.map((entry) => [score(entry, words, query), entry]).filter(([points]) => points > 0)
      .sort((a, b) => b[0] - a[0] || a[1].name.length - b[1].name.length).slice(0, 40).map(([, entry]) => entry);
    list.innerHTML = results.map((entry, i) => `<li id="result-${i}" role="option"><a href="${root}${escape(entry.url)}" tabindex="-1">`
      + `<span class="name ${entry.kind}">${escape(entry.name)}</span><span class="about">${escape(entry.summary)}</span><span class="label">${escape(entry.label)}</span></a></li>`).join("");
    status.textContent = !words.length ? "Types, members, guides and examples" : results.length ? "" : `Nothing found for "${input.value.trim()}"`;
    input.removeAttribute("aria-activedescendant");
    choose(0);
  }

  function open() {
    if (!dialog) {
      dialog = document.createElement("dialog");
      dialog.className = "search";
      dialog.setAttribute("aria-label", "Search");
      dialog.innerHTML = `<div class="field"><input type="search" placeholder="Search the API and guides" autocomplete="off" spellcheck="false" role="combobox" aria-expanded="true" aria-controls="results" aria-label="Search"></div>`
        + `<ul id="results" role="listbox" aria-label="Results"></ul><p role="status"></p>`;
      document.body.append(dialog);
      [input, list, status] = [dialog.querySelector("input"), dialog.querySelector("ul"), dialog.querySelector("p")];
      input.addEventListener("input", search);
      dialog.addEventListener("click", (event) => { if (event.target === dialog || event.target.closest("a")) dialog.close(); });
      dialog.addEventListener("keydown", (event) => {
        if (event.key === "ArrowDown") { event.preventDefault(); choose(chosen + 1); }
        else if (event.key === "ArrowUp") { event.preventDefault(); choose(chosen - 1); }
        else if (event.key === "Enter" && results[chosen]) { event.preventDefault(); list.children[chosen].querySelector("a").click(); }
      });
    }
    if (!dialog.open) dialog.showModal();
    input.select();
    load().then(search, () => { status.textContent = "The search index could not be loaded."; });
  }
  document.querySelector(".find").addEventListener("click", open);
  document.addEventListener("keydown", (event) => {
    const typing = /^(INPUT|TEXTAREA|SELECT)$/.test(event.target.tagName);
    if ((event.key.toLowerCase() === "k" && (event.ctrlKey || event.metaKey)) || (event.key === "/" && !typing)) { event.preventDefault(); open(); }
  });
})();
