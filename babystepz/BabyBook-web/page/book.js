"use strict";

async function ask(what, args) {
  const r = await fetch("/api/" + what, args ? { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(args) } : {});
  const d = await r.json();
  if (!r.ok) throw new Error(d.error);
  return d;
}
const photoUrl = p => "/photo/" + p.path.split("/").map(encodeURIComponent).join("/") + "?t=" + p.time + "-" + p.bytes;

const $ = s => document.querySelector(s);
const el = (tag, props, ...kids) => { const e = Object.assign(document.createElement(tag), props); e.append(...kids); return e; };
const collator = new Intl.Collator(undefined, { numeric: true, sensitivity: "base" });
const base = p => p.slice(p.lastIndexOf("/") + 1), dirOf = p => p.slice(0, Math.max(0, p.lastIndexOf("/")));
const stem = p => base(p).replace(/\.[^.]+$/, "");
const noKind = p => p.replace(/\.[^.\/]+$/, "").toLowerCase();
let twice = new Set();
const label = p => /\.(bmp|png)$/i.test(p) && !twice.has(noKind(p)) ? stem(p) : base(p);
const many = (n, one) => n.toLocaleString() + " " + one + (n === 1 ? "" : "s");
const SECTION_NAMES = { "Baby Book": "Baby books", "BabyPix": "Camera photos" };
const folderName = p => SECTION_NAMES[p] || base(p);

let lib = { sections: [], folders: [], photos: [], babies: [] }, byFolder = new Map(), faces = new Map(), here = "", shown = [], sel = new Set(), anchor = null, viewing = -1;
const keep = (k, v) => { try { if (v === undefined) return localStorage.getItem(k); localStorage.setItem(k, v); } catch { return null; } };

function take(list) {
  lib = list;
  byFolder = new Map(lib.folders.map(f => [f.path, { ...f, photos: [], subs: [], total: 0 }]));
  const once = new Set(); twice = new Set();
  for (const p of lib.photos) { byFolder.get(dirOf(p.path)).photos.push(p); const k = noKind(p.path); (once.has(k) ? twice : once).add(k); }
  const kept = new Map(lib.photos.map(p => [p.bytes + " " + p.time, p]));
  faces = new Map(lib.babies.filter(b => b.photo && kept.has(b.photo.join(" "))).map(b => [b.name, kept.get(b.photo.join(" "))]));
  for (const f of byFolder.values()) { f.photos.sort((a, b) => collator.compare(base(a.path), base(b.path))); byFolder.get(dirOf(f.path))?.subs.push(f); }
  for (const f of byFolder.values()) for (let q = f.path; byFolder.has(q); q = dirOf(q)) byFolder.get(q).total += f.photos.length;
  while (here && !byFolder.has(here)) here = dirOf(here);
  if (!here) here = [...byFolder.values()].find(f => f.photos.length)?.path || lib.sections[0];
}
const babyOf = path => path.split("/").slice(1).map(x => lib.babies.find(b => b.name.toLowerCase() === x.toLowerCase())).findLast(Boolean)?.name;
const faceOf = p => [...faces].filter(([, x]) => x === p).map(([name]) => name);
const cover = f => faces.get(lib.babies.find(b => b.name.toLowerCase() === base(f.path).toLowerCase())?.name) || f.photos[0] || f.subs.map(cover).find(Boolean);

function sorted(photos) {
  const how = $("#sort").value, list = [...photos];
  if (how === "new") list.sort((a, b) => b.time - a.time || collator.compare(a.path, b.path));
  else if (how === "old") list.sort((a, b) => a.time - b.time || collator.compare(a.path, b.path));
  else if (how === "book") {
    const at = new Map((byFolder.get(here).book?.pages || []).map((n, i) => [(here + "/" + n.replaceAll("\\", "/")).toLowerCase(), i]));
    const n = p => at.get(p.path.toLowerCase()) ?? 1e9;
    list.sort((a, b) => n(a) - n(b) || collator.compare(a.path, b.path));
  }
  return list;
}

function drawTree() {
  const row = (f, depth) => {
    const c = depth && cover(f);
    const b = el("button", { className: "row" + (f.path === here && !$("#find").value ? " on" : ""), title: folderName(f.path) });
    b.dataset.folder = f.path; b.style.paddingLeft = 8 + Math.max(0, depth - 1) * 16 + "px";
    if (c) b.append(el("img", { className: "face", src: photoUrl(c), alt: "", draggable: false }));
    b.append(el("span", { className: "nm" }, folderName(f.path)), el("span", { className: "n" }, String(f.total)));
    b.draggable = depth > 0;
    return b;
  };
  const top = $("#tree").scrollTop, out = [];
  const walk = (f, depth) => { out.push(row(f, depth)); f.subs.forEach(s => walk(s, depth + 1)); };
  for (const s of lib.sections) {
    const f = byFolder.get(s);
    out.push(el("div", { className: "sect" }, row(f, 0)));
    f.subs.forEach(x => walk(x, 1));
  }
  $("#tree").replaceChildren(...out); $("#tree").scrollTop = top;
}

const BOX = { small: [1, 70, 100], actual: [1, 128, 196], large: [2, 254, 384] };
function tile(p, i, finding) {
  const t = el("div", { className: "photo" + (sel.has(p.path) ? " sel" : ""), tabIndex: i ? -1 : 0 });
  t.dataset.i = i; t.setAttribute("role", "option"); t.setAttribute("aria-selected", sel.has(p.path));
  const img = el("img", { src: photoUrl(p), alt: "", loading: "lazy", draggable: true });
  const [most, w, h] = BOX[document.body.dataset.size], x = Math.min(most, w / p.w, h / p.h);
  if (p.w) { img.width = Math.round(p.w * x); img.height = Math.round(p.h * x); if (x === 2) img.className = "x2"; }
  t.append(el("div", { className: "pic" }, img), el("button", { className: "tick", tabIndex: -1, ariaLabel: "Select " + stem(p.path) }, "✔"), el("div", { className: "nm", draggable: true, title: label(p.path) + " (click to rename)" }, label(p.path)));
  const whose = faceOf(p);
  if (whose.length) t.append(el("div", { className: "pin", title: "Profile photo of " + whose.join(" and ") }, "\u2605"));
  if (finding) t.append(el("div", { className: "nm in" }, "in " + folderName(dirOf(p.path))));
  return t;
}

function draw() {
  const f = byFolder.get(here), find = $("#find").value.trim().toLowerCase();
  document.title = folderName(here) + " - Baby Book";
  $("#sort").querySelector("[value=book]").disabled = !f.book?.pages.length;
  if (!f.book?.pages.length && $("#sort").value === "book") $("#sort").value = "name";
  shown = sorted(find ? lib.photos.filter(p => stem(p.path).toLowerCase().includes(find)) : f.photos);
  if (find && $("#sort").value === "name") shown.sort((a, b) => collator.compare(a.path, b.path));
  const there = new Set(shown.map(p => p.path));
  sel = new Set([...sel].filter(p => there.has(p)));

  const crumbs = [];
  if (find) crumbs.push(el("span", {}, "Photos with “" + $("#find").value.trim() + "” in the name"), el("small", {}, String(shown.length)));
  else {
    for (let q = dirOf(here); q; q = dirOf(q)) { const b = el("button", {}, folderName(q)); b.dataset.folder = q; crumbs.unshift(b, "›"); }
    crumbs.push(el("span", {}, folderName(here)), el("small", {}, many(f.photos.length, "photo")));
    if (!lib.sections.includes(here)) crumbs.push(el("button", { id: "foldermenu", title: "Rename or delete this folder", style: "font-size:13px" }, "Edit folder…"));
  }
  $("#crumbs").replaceChildren(...crumbs);

  $("#folders").replaceChildren(...(find ? [] : [...f.subs.map(s => {
    const c = cover(s), b = el("button", { className: "folder", draggable: true });
    b.dataset.folder = s.path;
    b.append(c ? el("img", { src: photoUrl(c), alt: "", draggable: false }) : el("span", { className: "none" }),
      el("span", {}, el("b", {}, base(s.path)), el("small", {}, many(s.total, "photo") + (s.book?.pages.length ? ", old baby book" : ""))));
    return b;
  }), el("button", { className: "folder add", id: "newfolder" }, "New folder…")]));

  $("#grid").replaceChildren(...shown.map((p, i) => tile(p, i, find)));
  $("#empty").hidden = shown.length > 0 || (!find && f.subs.length > 0);
  $("#empty").textContent = find ? "No photo has that in its name." : "No photos here yet. Drag some in from another folder, or take one with the game's camera.";
  drawTree(); drawSel();
  if (viewing >= 0) shown.length ? view(Math.min(viewing, shown.length - 1)) : shut();
}

function drawSel() {
  for (const t of $("#grid").children) { const on = sel.has(shown[t.dataset.i].path); t.classList.toggle("sel", on); t.setAttribute("aria-selected", on); }
  $("#grid").classList.toggle("picking", sel.size > 0);
  $("#bar").hidden = !sel.size; document.body.classList.toggle("barred", sel.size > 0);
  $("#count").textContent = many(sel.size, "photo") + " selected";
  $("#bar [data-do=profile]").hidden = sel.size !== 1;
  $("#all").textContent = shown.length && sel.size === shown.length ? "Select none" : "Select all";
  $("#all").disabled = !shown.length;
}

function go(folder) { here = folder; keep("here", here); $("#find").value = ""; sel.clear(); anchor = null; draw(); $("#sheet").scrollTop = 0; }

let toastTimer;
function toast(text, undo) {
  $("#toast span").textContent = text; $("#toast button").hidden = !undo; $("#toast").hidden = false;
  clearTimeout(toastTimer); toastTimer = setTimeout(() => $("#toast").hidden = true, undo ? 9000 : 6000);
}
let jobs = 0;
async function act(what, args, say) {
  jobs++;
  const d = await ask(what, args);
  jobs++;
  take(d.list);
  const text = say && say(d.result);
  draw();
  if (text) toast(text, what !== "undo");
  return d.result;
}
const complain = e => { toast(e.message || "The book lost touch with the game. Close it and open it again."); refresh(); };
async function refresh() {
  const n = jobs, busy = () => n !== jobs || dragging || $("#dlg").open || document.activeElement.matches("#grid input") || !lib.sections.length;
  if (busy()) return;
  const l = await ask("list").catch(() => null);
  if (!l || busy() || JSON.stringify(l) === JSON.stringify(lib)) return;
  const big = viewing >= 0 && shown[viewing].path;
  take(l); draw();
  if (big) { const i = shown.findIndex(p => p.path === big); i >= 0 ? view(i) : shut(); }
}
addEventListener("focus", refresh);
async function showNewest(folder) {
  if ($("#dlg").open) return;
  jobs++;
  const l = await ask("list").catch(() => null);
  jobs++;
  if (!l?.folders.some(f => f.path === folder)) return;
  if (viewing >= 0) shut();
  take(l); go(folder); focusNewest();
}
const focusNewest = () => { if (shown.length) focusTile(shown.reduce((best, p, i) => p.time >= shown[best].time ? i : best, 0)); };
const undo = () => act("undo", {}, r => "Undone: " + r.undone.toLowerCase()).catch(complain);
const move = (paths, to) => act("move", { paths, to }, r => {
  if (!r.moved) return "Already in " + folderName(to);
  sel.clear();
  return (paths.every(p => byFolder.has(to + "/" + base(p))) ? folderName(paths[0]) : many(r.moved, "photo")) + " moved to " + folderName(to)
    + (r.renamed ? ". " + many(r.renamed, "photo") + " got a new number, because the name was taken." : "");
}).catch(complain);
const remove = paths => act("delete", { paths }, () => { sel.clear(); return (paths.length === 1 ? "“" + stem(paths[0]) + "”" : many(paths.length, "photo")) + " deleted"; }).catch(complain);

function dialog(title, okText, build) {
  const d = $("#dlg"), form = d.querySelector("form"), err = el("p", { className: "err", role: "alert" });
  const ok = el("button", { className: "main", type: "submit" }, okText), no = el("button", { type: "button" }, "Cancel"), foot = el("footer", {}, no, ok);
  form.replaceChildren(el("h2", {}, title));
  const run = build(form, ok, foot);
  form.append(err, foot);
  no.onclick = () => d.close();
  form.onsubmit = async e => { e.preventDefault(); if (ok.disabled) return; ok.disabled = true; try { await run(); d.close(); } catch (x) { err.textContent = x.message; } ok.disabled = false; };
  d.showModal();
  form.querySelector("input")?.select();
}
function askNewFolder(parent, then) {
  dialog("New folder in " + folderName(parent), "Make folder", form => {
    const i = el("input", { type: "text", ariaLabel: "Folder name", placeholder: "Summer, Halloween, With Grandma…" });
    form.append(i);
    return async () => { const r = await act("newFolder", { parent, name: i.value }); then ? setTimeout(() => then(r.path)) : toast("Folder made", true); };
  });
}
function askMove(paths, start) {
  dialog("Move " + (paths.length === 1 ? "“" + stem(paths[0]) + "”" : many(paths.length, "photo")) + " to…", "Move here", (form, ok, foot) => {
    let to = start || null;
    const list = el("div", { className: "pick" }), fresh = el("button", { type: "button", className: "left" }, "New folder…");
    const walk = (f, d) => {
      const b = el("button", { type: "button", className: "row" + (f.path === to ? " on" : ""), style: "padding-left:" + (8 + d * 18) + "px" }, el("span", { className: "nm" }, folderName(f.path)), el("span", { className: "n" }, String(f.total)));
      b.onclick = () => { list.querySelector(".on")?.classList.remove("on"); b.classList.add("on"); to = f.path; ok.disabled = false; };
      b.ondblclick = () => form.requestSubmit();
      list.append(b); f.subs.forEach(s => walk(s, d + 1));
    };
    lib.sections.forEach(s => walk(byFolder.get(s), 0));
    ok.disabled = !to; foot.prepend(fresh); form.append(list);
    fresh.onclick = () => { const parent = to || here; $("#dlg").close(); askNewFolder(parent, p => askMove(paths, p)); };
    setTimeout(() => list.querySelector(".on")?.scrollIntoView({ block: "center" }));
    return async () => { await move(paths, to); };
  });
}
function askProfile(path) {
  const p = lib.photos.find(x => x.path === path);
  let who = faceOf(p)[0] || babyOf(dirOf(path));
  if (!lib.babies.length) return toast("There are no babyz in Adopted Babyz or Grandma's House.");
  dialog("Whose profile photo?", "Use this photo", (form, ok, foot) => {
    const list = el("div", { className: "pick" }), none = el("button", { type: "button", className: "left" }, "No photo"), baby = () => lib.babies.find(b => b.name === who);
    const show = () => { for (const b of list.children) b.classList.toggle("on", b.dataset.baby === who); ok.disabled = !who || faces.get(who) === p; none.hidden = !baby()?.photo; };
    for (const b of lib.babies) {
      const face = faces.get(b.name), row = el("button", { type: "button", className: "row" }, face ? el("img", { className: "face", src: photoUrl(face), alt: "" }) : el("span", { className: "face" }),
        el("span", { className: "nm" }, b.name), el("span", { className: "n" }, face === p ? "this photo" : b.photo ? "has one" : ""));
      row.dataset.baby = b.name; row.onclick = () => { who = b.name; show(); }; row.ondblclick = () => form.requestSubmit();
      list.append(row);
    }
    none.onclick = () => { $("#dlg").close(); act("profile", { path: "", baby: who }, r => r.baby + " has no profile photo any more").catch(complain); };
    form.append(el("p", {}, "It shows beside the baby's name in the game's list of babyz. It's a copy, so this photo can still be moved or deleted."), list);
    foot.prepend(none); show();
    setTimeout(() => list.querySelector(".on")?.scrollIntoView({ block: "center" }));
    return () => act("profile", { path, baby: who }, r => "Profile photo of " + r.baby);
  });
}
function numbered(paths, name) {
  const going = new Set(paths), used = new Map();
  return paths.map(p => {
    const d = dirOf(p);
    if (!used.has(d)) used.set(d, { n: 0, names: new Set(byFolder.get(d).photos.filter(x => !going.has(x.path)).map(x => stem(x.path).toLowerCase())) });
    const u = used.get(d); let s;
    do s = name.trim() + " - " + ++u.n; while (u.names.has(s.toLowerCase()));
    return { path: p, name: s };
  });
}
function askRename(paths) {
  if (paths.length === 1) return renameInPlace(paths[0]);
  dialog("Rename " + many(paths.length, "photo"), "Rename", (form, ok) => {
    const i = el("input", { type: "text", ariaLabel: "New name", placeholder: "Beach day" }), ol = el("ol");
    const show = () => {
      const l = i.value.trim() ? numbered(paths, i.value) : []; ok.disabled = !l.length;
      ol.replaceChildren(...(l.length ? [...l.slice(0, 3), l.length > 4 ? null : l[3], l.length > 4 ? l.at(-1) : null].filter(Boolean).map((x, n, a) =>
        el("li", {}, (n === a.length - 1 && l.length > 4 ? "…  " : "") + stem(x.path) + "  →  " + x.name)) : [el("li", {}, "They'll be numbered in the order they're shown.")]));
    };
    i.oninput = show; form.append(i, ol); show();
    return async () => { await act("rename", { items: numbered(paths, i.value) }, r => { sel.clear(); return many(r.renamed, "photo") + " renamed"; }); };
  });
}
function renameInPlace(path) {
  if (viewing >= 0) return dialog("Rename photo", "Rename", form => {
    const i = el("input", { type: "text", value: stem(path), ariaLabel: "Photo name" }); form.append(i);
    return () => rename1(path, i.value);
  });
  const t = $("#grid").children[shown.findIndex(p => p.path === path)], nm = t?.querySelector(".nm");
  if (!nm) return;
  const i = el("input", { type: "text", value: stem(path), ariaLabel: "Photo name" }); let over = false;
  const end = async save => {
    if (over) return; over = true;
    if (save && i.value.trim() !== stem(path)) { try { await rename1(path, i.value); return; } catch (e) { complain(e); } }
    i.replaceWith(nm);
  };
  i.onkeydown = e => { e.stopPropagation(); if (e.key === "Enter") end(true); if (e.key === "Escape") end(false); };
  i.onblur = () => end(true);
  nm.replaceWith(i); i.focus(); i.select();
}
const rename1 = (path, name) => act("rename", { items: [{ path, name }] }, () => { sel.clear(); const at = shown.findIndex(p => p.path === path); if (viewing >= 0) queueMicrotask(() => { const n = shown.findIndex(p => stem(p.path) === name.trim() && dirOf(p.path) === dirOf(path)); view(n >= 0 ? n : at); }); return "Renamed to “" + name.trim() + "”"; });

function askFolder(path) {
  dialog("Folder " + base(path), "Rename", (form, ok, foot) => {
    const f = byFolder.get(path), i = el("input", { type: "text", value: base(path), ariaLabel: "Folder name" });
    const del = el("button", { type: "button", className: "danger left" }, f.total ? "Delete with " + many(f.total, "photo") : "Delete folder");
    form.append(i); foot.prepend(del);
    del.onclick = () => { $("#dlg").close(); act("delete", { paths: [path] }, () => "Folder " + base(path) + " deleted").catch(complain); };
    return async () => { if (i.value.trim() === base(path)) return; const to = dirOf(path) + "/" + i.value.trim(); await act("rename", { items: [{ path, name: i.value }] }, () => { here = to; keep("here", here); return "Folder renamed"; }); };
  });
}

function view(i) {
  viewing = i; const p = shown[i], box = $("#viewer"), img = $("#big"); box.hidden = false;
  const maxW = innerWidth - 190, maxH = innerHeight - 130, fit = Math.min(maxW / (p.w || 1), maxH / (p.h || 1)), x = fit >= 1 ? Math.min(4, Math.floor(fit)) : fit;
  img.src = photoUrl(p); img.alt = stem(p.path); img.className = x >= 1 ? "sharp" : "";
  if (p.w) { img.width = Math.round(p.w * x); img.height = Math.round(p.h * x); }
  $("#bigname").textContent = label(p.path);
  $("#bigmeta").textContent = [folderName(dirOf(p.path)), ...faceOf(p).map(n => "profile photo of " + n), new Date(p.time * 1000).toLocaleDateString(undefined, { dateStyle: "medium" }), p.w + " × " + p.h, (i + 1) + " of " + shown.length].join("   ·   ");
  $("#prev").disabled = i === 0; $("#next").disabled = i === shown.length - 1;
}
function shut() { const i = viewing; viewing = -1; $("#viewer").hidden = true; focusTile(i); }
function focusTile(i) { const t = $("#grid").children[i]; if (t) { t.focus({ preventScroll: true }); t.scrollIntoView({ block: "nearest" }); } }

function pick(i, e) {
  const p = shown[i].path;
  if (e.shiftKey && anchor !== null) { const [a, b] = [Math.min(anchor, i), Math.max(anchor, i)]; for (let k = a; k <= b; k++) sel.add(shown[k].path); }
  else { sel.has(p) ? sel.delete(p) : sel.add(p); anchor = i; }
  drawSel();
}
$("#grid").addEventListener("click", e => {
  const t = e.target.closest(".photo"); if (!t || e.target.matches("input")) return;
  const i = +t.dataset.i;
  if (e.target.closest(".tick") || e.ctrlKey || e.metaKey || e.shiftKey || sel.size) pick(i, e);
  else if (e.target.matches(".nm:not(.in)")) renameInPlace(shown[i].path); else view(i);
});

$("#sheet").addEventListener("pointerdown", e => {
  if (e.button || e.target.closest("img, .nm, button:not(.tick), input") || e.offsetX > $("#sheet").clientWidth) return;
  const sheet = $("#sheet"), box = $("#lasso"), r = sheet.getBoundingClientRect(), at = ev => [ev.clientX - r.left, ev.clientY - r.top + sheet.scrollTop];
  const [x0, y0] = at(e), before = new Set(e.ctrlKey || e.shiftKey ? sel : []); let last = e, timer = 0, moved = false;
  const tiles = [...$("#grid").children].map(t => [t.offsetLeft, t.offsetTop, t.offsetLeft + t.offsetWidth, t.offsetTop + t.offsetHeight]);
  const update = () => {
    const [x, y] = at(last), L = Math.min(x, x0), T = Math.min(y, y0), R = Math.max(x, x0), B = Math.max(y, y0);
    if (!moved && R - L + B - T < 8) return; moved = true;
    Object.assign(box.style, { left: L + "px", top: T + "px", width: R - L + "px", height: B - T + "px" }); box.hidden = false;
    sel = new Set(before); tiles.forEach((t, i) => { if (t[0] < R && t[2] > L && t[1] < B && t[3] > T) sel.add(shown[i].path); });
    drawSel();
  };
  const tick = () => { const d = last.clientY > r.bottom - 30 ? 14 : last.clientY < r.top + 30 ? -14 : 0; if (d && moved) { sheet.scrollTop += d; update(); } timer = requestAnimationFrame(tick); };
  const onMove = ev => { last = ev; update(); };
  const stop = () => { cancelAnimationFrame(timer); box.hidden = true; removeEventListener("pointermove", onMove); removeEventListener("pointerup", stop); removeEventListener("pointercancel", stop);
    if (moved) { const eat = ev => ev.stopPropagation(); addEventListener("click", eat, true); setTimeout(() => removeEventListener("click", eat, true)); }
    else if (!e.target.closest(".photo")) { sel = before; drawSel(); } };
  addEventListener("pointermove", onMove); addEventListener("pointerup", stop); addEventListener("pointercancel", stop); tick();
});

let dragging = null;
addEventListener("dragstart", e => {
  const t = e.target.closest?.(".photo"), f = e.target.closest?.("[data-folder]");
  if (t) { const p = shown[t.dataset.i].path; if (!sel.has(p)) { sel = new Set([p]); drawSel(); } dragging = shown.filter(x => sel.has(x.path)).map(x => x.path); }
  else if (f) dragging = [f.dataset.folder]; else return;
  $("#dragcard").textContent = t ? many(dragging.length, "photo") : folderName(dragging[0]);
  e.dataTransfer.setDragImage($("#dragcard"), -12, -8); e.dataTransfer.effectAllowed = "move"; e.dataTransfer.setData("text/plain", "");
});
const target = e => { const f = e.target.closest?.("[data-folder]"); return dragging && f && !dragging.some(p => p === f.dataset.folder || f.dataset.folder.startsWith(p + "/")) ? f : null; };
addEventListener("dragover", e => { const f = target(e); document.querySelectorAll(".drop").forEach(x => x !== f && x.classList.remove("drop")); if (f) { e.preventDefault(); f.classList.add("drop"); } });
addEventListener("drop", e => { const f = target(e); if (f) { e.preventDefault(); move(dragging, f.dataset.folder); } });
addEventListener("dragend", () => { dragging = null; document.querySelectorAll(".drop").forEach(x => x.classList.remove("drop")); });

const current = () => viewing >= 0 ? [shown[viewing].path] : shown.filter(p => sel.has(p.path)).map(p => p.path);
const DO = { move: () => askMove(current()), rename: () => askRename(current()), delete: () => remove(current()), profile: () => askProfile(current()[0]), clear: () => { sel.clear(); drawSel(); } };
addEventListener("click", e => {
  const b = e.target.closest("button, #viewer"); if (!b) return;
  if (b.dataset.do) DO[b.dataset.do]();
  else if (b.dataset.folder) go(b.dataset.folder);
  else if (b.dataset.size) { setSize(b.dataset.size); }
  else if (b.id === "viewer" ? e.target === b : b.id === "shut") shut();
  else if (b.id === "prev") view(viewing - 1);
  else if (b.id === "next") view(viewing + 1);
  else if (b.id === "bigname") askRename(current());
  else if (b.id === "newfolder") askNewFolder(here);
  else if (b.id === "foldermenu") askFolder(here);
  else if (b.id === "all") { sel = sel.size === shown.length ? new Set() : new Set(shown.map(p => p.path)); drawSel(); }
  else if (b.parentElement.id === "toast") undo();
});
addEventListener("keydown", e => {
  if ($("#dlg").open || e.target.matches("input, select")) { if (e.key === "Escape" && e.target.id === "find") { e.target.value = ""; draw(); } return; }
  const ctrl = e.ctrlKey || e.metaKey, k = e.key;
  if (ctrl && k === "z") undo();
  else if (viewing >= 0) {
    if (k === "ArrowLeft" && viewing > 0) view(viewing - 1); else if (k === "ArrowRight" && viewing < shown.length - 1) view(viewing + 1);
    else if (k === "Escape") shut(); else if (k === "Delete") DO.delete(); else if (k === "F2") DO.rename(); else return;
  }
  else if (ctrl && k === "a") { sel = new Set(shown.map(p => p.path)); drawSel(); }
  else if (k === "Escape") DO.clear();
  else if (k === "Delete" && sel.size) DO.delete();
  else if (k === "F2" && (sel.size || document.activeElement.matches(".photo"))) sel.size ? DO.rename() : renameInPlace(shown[document.activeElement.dataset.i].path);
  else if (k.startsWith("Arrow") && shown.length && !document.activeElement.closest("#cover, header")) {
    const on = document.activeElement.closest(".photo"), across = getComputedStyle($("#grid")).gridTemplateColumns.split(" ").length;
    const i = on ? +on.dataset.i + { ArrowLeft: -1, ArrowRight: 1, ArrowUp: -across, ArrowDown: across }[k] : 0;
    if (i >= 0 && i < shown.length) { focusTile(i); if (e.shiftKey) { anchor ??= i; sel.add(shown[i].path); if (on) sel.add(shown[on.dataset.i].path); drawSel(); } }
  }
  else if ((k === " " || k === "Enter") && document.activeElement.matches(".photo")) k === " " ? pick(+document.activeElement.dataset.i, e) : view(+document.activeElement.dataset.i);
  else return;
  e.preventDefault();
});
function setSize(s) { document.body.dataset.size = s; keep("size", s); for (const b of $("#size").children) { b.classList.toggle("on", b.dataset.size === s); b.ariaPressed = b.dataset.size === s; } if (lib.photos.length) draw(); }
$("#find").oninput = () => { sel.clear(); draw(); };
$("#sort").onchange = () => { keep("sort", $("#sort").value); draw(); };
$("#skin").onchange = () => ask("skin", { skin: $("#skin").value }).then(wear, e => { wear(worn); complain(e); });
addEventListener("resize", () => { if (viewing >= 0) view(viewing); });

let worn;
function wear(s) {
  if (JSON.stringify(s.skins) !== JSON.stringify(worn?.skins)) $("#skin").replaceChildren(new Option("Same as Skinz", ""), ...s.skins.map(k => new Option(k.name, k.id)));
  worn = s; dress(s.skin);
  $("#skin").options[0].hidden = !s.skinz; $("#skin").value = s.skinz ? s.own : s.skin;
}
window.chrome?.webview?.addEventListener("message", e => e.data.show ? showNewest(e.data.show) : wear(e.data));

setSize(keep("size") || "actual");
wear(JSON.parse(document.documentElement.dataset.wear));
$("#sort").value = keep("sort") || "name";
ask("list").then(l => {
  const { show } = document.documentElement.dataset;
  here = show || keep("here") || ""; take(l); draw();
  if (show && here === show) { keep("here", here); focusNewest(); }
}).catch(complain);
