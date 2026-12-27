"use strict";

async function ask(what, args) {
  const r = await fetch("/api/" + what, args ? { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(args) } : {});
  const d = await r.json();
  if (!r.ok) throw new Error(d.error);
  return d;
}
const picUrl = t => "/picture/" + t.id.split("/").map(encodeURIComponent).join("/") + "?t=" + t.stamp;

const $ = s => document.querySelector(s);
const el = (tag, props, ...kids) => { const e = Object.assign(document.createElement(tag), props); e.append(...kids.flat().filter(k => k || k === 0)); return e; };
const collator = new Intl.Collator(undefined, { numeric: true, sensitivity: "base" });
const many = (n, one) => n.toLocaleString() + " " + one + (n === 1 ? "" : "s");
const listed = a => a.length < 2 ? a.join("") : a.slice(0, -1).join(", ") + " and " + a.at(-1);
const low = s => s.toLowerCase();
const keep = (k, v) => { try { if (v === undefined) return localStorage.getItem("planner " + k); localStorage.setItem("planner " + k, v); } catch { return null; } };

const KINDS = { Clothes: "Clothes", Toyz: "Toyz", Area: "Playscenes" };
const SHELVES = { Clothes: ["Tops", "Bottoms", "Socks", "Diapers", "Everything else"], Toyz: ["Playroom", "Kitchen", "Medicine cabinet", "Bookshelf", "Records", "Attic"] };
const COLORS = { black: "#1c1c1c", gray: "#8e8e8e", white: "#fff", red: "#d21f1f", orange: "#f08a1c", yellow: "#f7d92e", green: "#3a9a3a", blue: "#2f62c9", purple: "#8347b5", pink: "#f58fbd", tan: "#d9b98c", brown: "#7b4a22" };
const WEATHER = { cloudy: "Cloudy", rain: "Rain", thunder: "Thunderstorm", snow: "Snow", blizzard: "Blizzard" };
const HAS_WEATHER = false;
const MONTHS = [...Array(12)].map((_, i) => new Date(2000, i, 1).toLocaleDateString(undefined, { month: "long" }));
const day = md => { const [m, d] = md.split("-"); return new Date(2000, m - 1, d).toLocaleDateString(undefined, { month: "long", day: "numeric" }); };

let lib = null, byId = new Map(), here = "game", kind = "Clothes", shown = [], sel = new Set(), anchor = null, viewing = -1, edited = false;
let sameId = new Map(), folders = [], counts = new Map(), cats = [];
let f = { shelf: "", color: "", cat: "", state: "" };

function take(l) {
  lib = l;
  byId = new Map(lib.things.map(t => [t.id, t]));
  const own = id => /^lib\/(Before Babystepz|Taken out)( \d+)?\/$/.test(id);
  folders = [...lib.folders.filter(own), ...lib.folders.filter(id => !own(id)), ...["seasonal/", "original/"].filter(x => lib.things.some(t => t.folder === x))];
  counts = new Map(); sameId = new Map();
  const words = new Map();
  for (const t of lib.things) {
    counts.set(t.folder, (counts.get(t.folder) || 0) + 1);
    for (const c of t.cats || []) words.has(low(c)) || words.set(low(c), c);
  }
  for (const w of lib.waiting) byId.get(w.id).later = w.in ? "in" : "out";
  cats = [...words.values()].sort(collator.compare);
  for (const c of lib.clashes) { const l = [c.keeps, ...c.change.map(x => x.id)].map(i => byId.get(i)); for (const t of l) sameId.set(t.id, [...(sameId.get(t.id) || []), ...l]); }
  if (isPlan(here) ? !planOf(here) || here.startsWith("base:") && planOf(here).kind !== "baseline" : here.endsWith("/") && !folders.includes(here)) here = "game";
}
const isPlan = at => /^(plan|base):/.test(at);
const planOf = at => isPlan(at) ? lib.plans.find(p => p.id === at.slice(5)) : null;
const houses = () => lib.plans.filter(p => p.kind === "baseline");
const homeOf = p => p ? p.kind === "baseline" ? p : lib.plans.find(q => q.id === p.of) : houses().find(h => h.on);
const partsOf = (h, kind) => lib.plans.filter(p => p.of === h.id && p.kind === kind);
const fullName = p => p.of && houses().length > 1 ? p.name + " (" + homeOf(p).name + ")" : p.name;
const folderName = id => id === "original/" ? "Original game" : id === "seasonal/" ? "EZ Loader's seasons" : id === "game/" ? "Only in the game" : id.slice(4, -1);
const roomName = t => t.room.replace(/\d+$/, "").replace(/([a-z])([A-Z])/g, "$1 $2");
const clash = t => t.in ? (sameId.get(t.id) || []).filter(x => x.in && x !== t) : [];
function holds(p) {
  const has = new Set(p.has), but = new Set(p.but || []);
  return lib.things.filter(t => has.has(t.id) || has.has(t.folder) && !t.loose && !but.has(t.id));
}
function roomOf(p, slot) {
  const rank = t => { const i = p.has.indexOf(t.id); return i >= 0 ? 1e6 + i : p.has.indexOf(t.folder); };
  return holds(p).filter(t => roomKey(t, p) === slot).reverse().sort((a, b) => rank(b) - rank(a))[0];
}
const keyOf = name => Object.keys(lib.rooms).find(k => lib.rooms[k].name === name) || "house/" + name;
const ownRoom = (t, p) => p ? homeOf(p).inRoom["area/" + low(t.file)] : t.house;
const roomKey = (t, p) => { const n = !t.slot && ownRoom(t, p); return t.slot || (n ? keyOf(n) : ""); };
const allRooms = p => [...Object.entries(lib.rooms), ...(p ? homeOf(p).house.map(name => ["house/" + name, { name, own: true }]) : lib.house.map(h => ["house/" + h.name, { ...h, own: true }]))];
const seasonless = (slot, p) => lib.things.find(t => t.always && roomKey(t, p) === slot);
const nightOf = (t, p) => p?.nights[t.id] || t.night;
const place = () => here === "game" ? lib.game.map(id => byId.get(id)) : here === "all" ? lib.things : here === "plans" ? [] : planOf(here) ? holds(planOf(here)) : lib.things.filter(t => t.folder === here);
const title = at => at === "game" ? "In the game" : at === "all" ? "Everything" : at === "plans" ? "Plans" : at.startsWith("base:") ? "Baseline of " + planOf(at).name : planOf(at) ? planOf(at).name : folderName(at);

function drawTree() {
  const row = (at, n, mark) => {
    const b = el("button", { className: "row" + (at === here ? " on" : ""), title: title(at) + (mark?.title ? " (" + mark.title + ")" : ""), draggable: at.endsWith("/") }, mark, el("span", { className: "nm" }, title(at)), n !== undefined && el("span", { className: "n" }, n.toLocaleString()));
    b.dataset.at = at; return b;
  };
  const sect = (name, id, text) => el("div", { className: "sect" }, el("h2", {}, name), el("button", { className: "plus", id, title: text, ariaLabel: text }, "+"));
  const top = $("#tree").scrollTop, plan = (p, at = "plan:") => { const b = row(at + p.id, undefined, el("span", { className: "now" + (p.now ? " yes" : ""), title: p.now ? "on now" : "" })); if (p.of || at === "base:") b.classList.add("sub"); return b; };
  const base = h => { const b = plan(h, "base:"); b.querySelector(".nm").textContent = "Baseline"; return b; };
  $("#tree").replaceChildren(row("game", lib.game.length), row("all", lib.things.length), row("plans"),
    sect("My plans", "newplan", "New plan"), ...houses().flatMap(h => [plan(h), base(h), ...partsOf(h, "season").map(p => plan(p)), ...partsOf(h, "set").map(p => plan(p))]),
    sect("Folders", "newfolder", "New folder"), ...folders.map(id => row(id, counts.get(id) || 0)));
  $("#tree").scrollTop = top;
}

const BOX = { small: [1, 70, 66], actual: [1, 98, 112], large: [2, 168, 220] }, SCENE = { small: [128, 96], actual: [196, 147], large: [388, 291] };
function tile(t, i) {
  const size = document.body.dataset.size, dup = clash(t).length;
  const plan = planOf(here);
  const d = el("div", { className: "photo" + (plan ? "" : t.in ? " have" : "") + (t.later && !plan ? " later" : ""), tabIndex: i ? -1 : 0, title: t.name + (dup ? "\nIts ID, " + t.number + ", is used twice in the game" : "") });
  d.dataset.i = i; d.setAttribute("role", "option");
  const img = el("img", { src: picUrl(t), alt: "", loading: "lazy", draggable: true });
  if (t.kind === "Area") [img.width, img.height] = SCENE[size];
  else if (t.w) { const [most, w, h] = BOX[size], x = Math.min(most, w / t.w, h / t.h); img.width = Math.round(t.w * x); img.height = Math.round(t.h * x); }
  if (img.height) d.style.containIntrinsicSize = "auto " + (Math.max(img.height, 44) + 58) + "px";
  d.append(el("div", { className: "pic" }, img), el("button", { className: "tick", tabIndex: -1, ariaLabel: "Select " + t.name }, "✔"),
    plan ? el("button", { className: "io", tabIndex: -1, title: "Take it out of " + plan.name }, "Take out") : el("button", { className: "io", tabIndex: -1, title: (t.later ? (t.in ? "It goes in" : "It leaves") + " the next time Babyz starts. " : "") + (t.in ? "Take it out of the game" : "Put it in the game") }, t.later ? (t.in ? "Next start" : "Leaving") : t.in ? "In" : "Put in"),
    el("div", { className: "nm" }, dup > 0 && el("span", { className: "warn" }, "! "), t.name.split(/(?<=_)/).flatMap(x => [x, el("wbr")])));
  if (t.always || t.house) d.append(el("div", { className: "says" }, [t.house, t.always && "Seasonless"].filter(Boolean).join(", ")));
  if (t.kind === "Clothes") d.append(el("div", { className: "marks" }, (t.colors || []).map(c => colored(el("i", { title: c }), c))));
  return d;
}
const colored = (e, c) => { e.style.setProperty("--c", COLORS[c]); return e; };
const dots = (on, pick, some = () => false) => el("div", { className: "dots" }, Object.keys(COLORS).map(c =>
  colored(el("button", { type: "button", className: "dot" + (on(c) ? " on" : some(c) ? " some" : ""), title: c, ariaLabel: c, ariaPressed: String(on(c)), onclick: () => pick(c) }), c)));

function drawFilters(inKind) {
  const set = (k, v) => { f[k] = f[k] === v ? "" : v; sel.clear(); draw(); };
  const chip = (s, n) => el("button", { className: "chip" + (f.shelf === s ? " on" : ""), ariaPressed: String(f.shelf === s), onclick: () => set("shelf", s) }, s + " ", el("small", {}, String(n)));
  const pick = (label, key, opts) => { const s = el("select", { ariaLabel: label, onchange: () => { f[key] = s.value; sel.clear(); draw(); } }, opts.map(([value, n]) => el("option", { value }, n))); s.value = f[key]; return s; };
  const shelves = SHELVES[kind] || [...new Set(inKind.map(roomName))].sort(collator.compare), out = [];
  const n = s => inKind.filter(t => kind === "Area" ? roomName(t) === s : t.shelf?.includes(s)).length, have = shelves.filter(n);
  if (have.length > 1 || f.shelf) out.push(el("div", { className: "chips" }, have.map(s => chip(s, n(s)))));
  if (kind === "Clothes" && inKind.length) {
    const bare = inKind.filter(t => !t.colors && !t.untaggable).length;
    out.push(bare < inKind.length && dots(c => f.color === c, c => set("color", c)), (bare > 0 || f.color === "-") && el("button", { className: "chip" + (f.color === "-" ? " on" : ""), id: "bare", title: "Clothes that have no color tag yet", ariaPressed: String(f.color === "-"), onclick: () => set("color", "-") }, "Untagged ", el("small", {}, bare.toLocaleString())),
      pick("Category", "cat", [["", "Any category"], ["-", "No category"], ...cats.map(c => [c, c])]));
  }
  if (here !== "game" && !planOf(here) && inKind.length) out.push(pick("In or out", "state", [["", "In and out of the game"], ["in", "In the game"], ["out", "Not in the game"]]));
  $("#filters").replaceChildren(...out.filter(Boolean));
}

function draw() {
  const all = place(), p = planOf(here), per = k => all.filter(t => t.kind === k).length;
  if (!p && all.length && !per(kind)) kind = Object.keys(KINDS).find(per);
  document.body.dataset.kind = kind;
  document.title = title(here) + " - Planner";
  const find = low($("#find").value.trim()), inKind = all.filter(t => t.kind === kind);
  if (f.cat && f.cat !== "-" && !cats.includes(f.cat)) f.cat = "";
  if (f.color && f.color !== "-" && !inKind.some(t => t.colors)) f.color = "";
  shown = inKind.filter(t => (!find || low([t.name, t.inside, ...(t.cats || [])].join(" ")).includes(find))
    && (!f.shelf || (kind === "Area" ? roomName(t) === f.shelf : t.shelf?.includes(f.shelf)))
    && (kind !== "Clothes" || (!f.color || (f.color === "-" ? !t.colors && !t.untaggable : t.colors?.includes(f.color))) && (!f.cat || (f.cat === "-" ? !t.cats : t.cats?.some(c => low(c) === low(f.cat)))))
    && (here === "game" || p || !f.state || (f.state === "in") === t.in)).sort((a, b) => collator.compare(a.name, b.name) || collator.compare(a.id, b.id));
  const cards = p && kind === "Area";
  if (cards) shown = [];
  const there = new Set(shown.map(t => t.id));
  sel = new Set([...sel].filter(id => there.has(id)));

  $("#crumbs").replaceChildren(el("span", {}, title(here)), here === "plans" ? "" : el("small", {}, many(all.length, "thing")),
    here.startsWith("lib/") ? el("button", { id: "foldermenu", style: "font-size:13px" }, "Rename…") : "", p ? el("button", { id: "planmenu", style: "font-size:13px" }, "Edit plan…") : "",
    p ? el("button", { id: "planids", className: p.twice ? "main" : "", style: "font-size:13px", title: "Babyz loads only one thing with each ID. This gives the others in this plan a new one. How much your babyz like a toy with a new ID starts over." }, "Auto-fix all conflicting IDs in this plan" + (p.twice ? " (" + p.twice.toLocaleString() + ")" : "")) : "");
  for (const s of ["#kinds", "#find", "#size", "#all", "#filters"]) $(s).hidden = here === "plans" || cards && s !== "#kinds";
  $("#kinds").replaceChildren(...Object.entries(KINDS).map(([k, n]) => { const b = el("button", { className: k === kind ? "on" : "", ariaPressed: String(k === kind) }, n + " ", el("small", {}, per(k).toLocaleString())); b.dataset.kindto = k; return b; }));
  drawFilters(inKind);
  $("#top").replaceChildren(...(here === "plans" ? plansTop() : p ? planTop(p) : placeTop()).filter(Boolean));
  $("#grid").replaceChildren();
  grow(400);
  $("#empty").hidden = shown.length > 0 || here === "plans" || cards;
  $("#empty").textContent = inKind.length ? "Nothing here fits what you picked above." : p ? "This plan has no " + low(KINDS[kind]) + " yet. Drag things or whole folders onto its name at the left, or pick some and choose “Add to a plan…”."
    : here.endsWith("/") ? "Nothing in this folder yet. Drag things onto its name at the left." : "No " + low(KINDS[kind]) + " here.";
  const q = lib.pending, go = (n, one, more) => n ? [many(n, "thing") + (n === 1 ? one : more)] : [];
  $("#later").hidden = !lib.waiting.length;
  $("#later").textContent = many(lib.waiting.length, "change") + (lib.waiting.length === 1 ? " happens" : " happen") + " the next time Babyz starts.";
  $("#behind").hidden = !q.in.length && !q.out.length;
  $("#behind span").textContent = "The game doesn't follow your plans yet: " + listed([...go(q.in.length, " goes in", " go in"), ...go(q.out.length, " comes out", " come out")]) + "." +
    (lib.early ? " " + (lib.early === 1 ? "One of them was" : lib.early.toLocaleString() + " of them were") + " there before your plans, and " + (lib.early === 1 ? "moves" : "move") + " to the folder “Before Babystepz”." : "");
  drawTree(); drawSel();
  if (viewing >= 0) shown.length ? view(Math.min(viewing, shown.length - 1)) : shut();
}
function grow(n) {
  const grid = $("#grid"), from = grid.children.length;
  if (from >= shown.length) return;
  grid.append(...shown.slice(from, from + n).map((t, i) => tile(t, from + i)));
  markSel(from);
}
$("#sheet").addEventListener("scroll", () => { const s = $("#sheet"); if (s.scrollTop + s.clientHeight * 3 > s.scrollHeight) grow(400); }, { passive: true });

function markSel(from = 0) {
  const g = $("#grid").children;
  for (let i = from; i < g.length; i++) { const on = sel.has(shown[i].id); g[i].classList.toggle("sel", on); g[i].setAttribute("aria-selected", on); }
}
function drawSel() {
  markSel();
  const l = picked(), p = planOf(here), show = (k, on) => $(`#bar [data-do=${k}]`).hidden = !on;
  $("#grid").classList.toggle("picking", sel.size > 0);
  $("#bar").hidden = !sel.size; document.body.classList.toggle("barred", sel.size > 0);
  $("#count").textContent = sel.size.toLocaleString() + " selected";
  show("put", !p && l.some(t => !t.in)); show("out", !p && l.some(t => t.in)); show("tags", kind === "Clothes"); show("autotag", kind === "Clothes"); show("always", kind === "Area" && l.some(t => !t.always)); show("notalways", l.some(t => t.always)); show("unplan", p); show("plan", !p);
  $("#all").textContent = shown.length && sel.size === shown.length ? "Select none" : "Select all";
  $("#all").disabled = !shown.length;
}
const picked = () => shown.filter(t => sel.has(t.id));
function go(at) { here = at; keep("here", at); $("#find").value = ""; f = { shelf: "", color: "", cat: "", state: "" }; sel.clear(); anchor = null; draw(); $("#sheet").scrollTop = 0; }

const shot = (t, none) => t ? el("img", { className: "shot", src: picUrl(t), alt: "", loading: "lazy", draggable: false }) : el("span", { className: "shot none" }, none);
const nightName = (t, p) => { const n = nightOf(t, p); return !lib.dayNight ? "Always day" : n.how === "other" ? "Night: " + byId.get(n.id).name : n.how === "auto" ? "Has its own night" : n.how === "day" ? "Always day" : "Night colors"; };
const skyName = (t, p) => !HAS_WEATHER ? "" : Object.keys(p.weather[t.id] || {}).map(k => WEATHER[k]).join(", ");
const sceneShows = (t, p) => t.seasons && p && p.kind === "season" ? "Shows its " + (((homeOf(p).sceneSeasons || {})[low(t.file)] || {})[p.id] || sceneSummer(t)) : "";
const seasonsButton = (t, p, cls = "") => { const h = homeOf(p); return t.seasons && h && el("button", { className: cls, title: "Which of its own seasons it shows in each season of " + h.name, onclick: () => askSceneSeasons(t, h, p) }, "Its seasons…"); };
function roomCards(p) {
  return el("div", { className: "strip" }, allRooms(p).map(([slot, r]) => {
    const t = p ? roomOf(p, slot) : byId.get(r.id), held = p && seasonless(slot, p), by = held && held !== t ? held.name + " is seasonless, so it stays in this room" : r.by === "hand" ? "Picked by hand" : r.by === "always" ? "Seasonless" : r.by ? "From " + planOf("plan:" + r.by).name : "";
    return el("div", { className: "card" },
      el("button", { className: "go", onclick: () => askRoom(slot, p) }, shot(t, !p ? "Nothing" : p.kind === "baseline" ? "Left out" : "As usual"), el("b", {}, r.name), t && el("small", {}, t.name === r.name ? folderName(t.folder) : t.name), t && el("small", {}, nightName(t, p)), t && sceneShows(t, p) && el("small", {}, sceneShows(t, p)), p && t && skyName(t, p) && el("small", {}, skyName(t, p)), (!p || held && held !== t) && by && el("small", {}, by)),
      el("div", { className: "foot" }, el("button", { onclick: () => askRoom(slot, p) }, t ? "Change…" : "Choose…"), t && seasonsButton(t, p), t && el("button", { onclick: () => askNight(t, p || planOf("plan:" + t.by)) }, "Night…"), HAS_WEATHER && p && t && el("button", { onclick: () => askWeather(t, p) }, "Weather…"), t && el("button", { onclick: () => askMenuPic(t, r.name) }, "Menu picture…"), t && el("button", { onclick: () => askCrop(t) }, "Crop…"), r.own && el("button", { onclick: () => askHouse(r.name, p) }, "Room…"),
        !p && r.by === "hand" && el("button", { title: "Forget what was picked by hand", onclick: () => act("out", { ids: [r.id] }, () => "Your plans choose the " + r.name + " again").catch(complain) }, "Follow plans")));
  }), el("button", { className: "card add", onclick: () => askHouse("", p) }, "New room…"));
}
function houseTable(h) {
  const seasons = partsOf(h, "season"), cols = [h, ...seasons];
  const cell = (p, slot, r) => {
    const t = roomOf(p, slot), pick = () => askRoom(slot, p), where = r.name + ", " + (p === h ? "baseline" : p.name);
    if (!t) return el("td", { className: p.now && p !== h ? "now" : "" }, el("button", { className: "empty", onclick: pick, ariaLabel: where + ": choose a playscene" }, p === h ? "Choose…" : "As usual"));
    const n = nightOf(t, p), dark = n.how === "other" ? byId.get(n.id) : t, sky = skyName(t, p);
    const half = (pic, text, label, fn, cls = "") => el("button", { className: "half " + cls, title: label, ariaLabel: where + ", " + label, onclick: fn }, pic, el("span", {}, text));
    return el("td", { className: p.now && p !== h ? "now" : "" }, el("div", { className: "pair" },
      half(shot(t), "Day", "by day: " + t.name, pick),
      lib.dayNight && half(n.how === "day" ? el("span", { className: "shot none" }, "Always day") : shot(dark), n.how === "auto" ? "Own night" : "Night", "at night: " + nightName(t, p), () => askNight(t, p), n.how === "tint" || n.how === "other" && n.tint ? "tint" : "")),
      el("div", { className: "nm", title: t.name }, t.name), HAS_WEATHER && el("button", { className: "sky", onclick: () => askWeather(t, p) }, sky ? "Weather: " + sky : "Weather…"),
      seasonsButton(t, p, "sky"));
  };
  return el("div", { className: "house" }, el("table", {}, el("thead", {}, el("tr", {}, el("th", {}, "Room"), cols.map(p => el("th", { scope: "col", className: p.now && p !== h ? "now" : "" }, el("button", { className: "quiet", title: "Open " + (p === h ? "the baseline" : p.name), onclick: () => go((p === h ? "base:" : "plan:") + p.id) }, p === h ? "Baseline" : p.name), p !== h && el("small", {}, dates(p) + (p.now ? ", now" : "")))),
    el("th", { className: "more" }, el("button", { onclick: () => askNewPlan("season", null, h) }, "New season…"), !seasons.length && el("button", { onclick: () => act("seasons", { of: h.id }, () => "Spring, summer, fall and winter are ready to fill").catch(complain) }, "Add the four seasons")))),
    el("tbody", {}, allRooms(h).map(([slot, r]) => { const held = seasonless(slot, h); return el("tr", {}, el("th", { scope: "row" }, r.name, held && h.on && el("small", {}, held.name + " is seasonless, so it stays here all year"), r.own && el("button", { onclick: () => askHouse(r.name, h) }, "Room…")), cols.map(p => cell(p, slot, r)), el("td", { className: "more" })); }),
      el("tr", {}, el("th", { scope: "row" }, el("button", { onclick: () => askHouse("", h) }, "New room…"))))));
}
function toHouse() {
  const h = homeOf();
  if (h) return go("plan:" + h.id);
  if (houses().length) { go("plans"); return toast("Use a baseline first. Its rooms can have a playscene for every season"); }
  askNewPlan("baseline");
}
const always = (ids, on) => { const n = nameOf(ids); return act("always", { ids, on }, r => { sel.clear(); return n + (ids.length === 1 ? " is " : " are ") + (on ? "seasonless: in the game all year" : "not seasonless any more") + wornToo(r); }).catch(complain); };
function alwaysCards(but = new Set()) {
  return el("div", { className: "strip" }, lib.things.filter(t => t.always && !but.has(low(t.file))).filter((t, i, l) => l.findIndex(x => low(x.file) === low(t.file) && roomKey(x) === roomKey(t)) === i).map(t => el("div", { className: "card" },
    shot(t), el("b", {}, t.name), el("small", {}, t.house || (t.slot ? lib.rooms[t.slot].name : roomName(t))), el("div", { className: "foot" }, el("button", { onclick: () => always([t.id], false) }, "Not seasonless")))));
}
const more = (p, ids, on) => p.kind === "season" ? extras(p, ids, on) : change(p, on ? ids : [], on ? [] : ids);
const canBeExtra = (t, p) => t.kind === "Area" && !t.slot && !ownRoom(t, p);
const extras = (p, ids, on) => { const n = nameOf(ids); return act("extras", { id: p.id, ids, on }, r => { sel.clear(); return n + (on ? (ids.length === 1 ? " shows up in " : " show up in ") : (ids.length === 1 ? " isn't in " : " aren't in ")) + p.name + (on ? "" : " any more") + did(r); }); };
function extraCards(p) {
  return el("div", { className: "strip" }, holds(p).filter(t => canBeExtra(t, p)).map(t => el("div", { className: "card" }, shot(t), el("b", {}, t.name), el("small", {}, nightName(t, p)), sceneShows(t, p) && el("small", {}, sceneShows(t, p)), skyName(t, p) && el("small", {}, skyName(t, p)),
    el("div", { className: "foot" }, el("button", { onclick: () => more(p, [t.id], false).catch(complain) }, "Take out"), seasonsButton(t, p), el("button", { onclick: () => askNight(t, p) }, "Night…"), HAS_WEATHER && el("button", { onclick: () => askWeather(t, p) }, "Weather…")))), el("button", { className: "card add", onclick: () => askExtras(p) }, "Add scenes…"));
}
function askExtras(p) {
  const has = new Set(holds(p).map(t => low(t.file))), l = lib.things.filter(t => canBeExtra(t, p) && !has.has(low(t.file))).filter((t, i, a) => a.findIndex(x => low(x.file) === low(t.file)) === i).sort((a, b) => collator.compare(a.name, b.name)), on = new Set();
  dialog("More playscenes in " + p.name, l.length ? "Add" : "", (form, ok) => {
    ok.disabled = true;
    form.append(el("p", {}, l.length ? "They show up beside the rooms while " + p.name + (p.kind === "season" ? " is on, and only then." : " is used.") + " Pick as many as you like." : "You have no more playscenes with an ID of their own. One that is made as a Kitchen, for example, can only take the Kitchen's place."));
    const box = el("div", { className: "scenes" }, l.map(t => el("button", { type: "button", className: "card", ariaPressed: "false", onclick: e => { const b = e.currentTarget, yes = !on.has(t.id); yes ? on.add(t.id) : on.delete(t.id); b.classList.toggle("on", yes); b.ariaPressed = String(yes); ok.disabled = !on.size; } },
      shot(t), el("b", {}, t.name), el("small", {}, folderName(t.folder) + (t.sub ? ", " + t.sub : "")), t.always && p.kind === "season" && el("small", {}, "Seasonless until now"))));
    form.append(box);
    return () => more(p, [...on], true);
  }, true);
}
function placeTop() {
  const out = [];
  if (here === "game") {
    const twice = lib.clashes.filter(c => c.now).length;
    if (twice) out.push(el("div", { className: "note" }, el("span", {}, (twice === 1 ? "Two or more things in the game have the same ID" : many(twice, "ID") + " in the game are used more than once") + ". Babyz loads only one thing with each, so the others are missing."), el("button", { onclick: askIds }, "Fix…")));
    if (kind === "Toyz" && !lib.guard) out.push(el("div", { className: "note" }, el("span", {}, "Babystepz isn't in this game. Without it, Babyz can crash when a toy that was left lying in a room is taken out, so put it away in the game first.")));
    if (kind === "Area") out.push(el("h2", {}, "Rooms ", el("small", {}, "What is there now. Seasons and nights are planned in your baseline."), el("button", { onclick: toHouse }, homeOf() ? "Open " + homeOf().name : "Plan the rooms…"), el("button", { onclick: () => askMenuOrder(homeOf()) }, "Menu order…")), roomCards(null), lib.things.some(t => t.always) && el("h2", {}, "Seasonless ", el("small", {}, "In the game all year, whatever your plans say.")), lib.things.some(t => t.always) && alwaysCards(), el("h2", {}, "Every playscene in the game"));
  } else if (here === "all" && lib.clashes.length) {
    out.push(el("div", { className: "chips" }, el("small", {}, many(lib.clashes.length, "ID") + (lib.clashes.length === 1 ? " is" : " are") + " used by more than one thing. Those can't be in the game together."), el("button", { className: "chip", onclick: askIds }, "Fix…")));
  } else if (here.endsWith("/") && here !== "original/") {
    const plans = lib.plans.filter(p => p.has.includes(here)).map(fullName);
    out.push(el("div", { className: "chips" }, el("button", { className: "chip", onclick: () => askPlan([here], "all of " + title(here)) }, "Add the whole folder to a plan…"), plans.length > 0 && el("small", {}, "In " + listed(plans))));
  }
  return out;
}
function did(r) {
  const moved = [r.in && many(r.in, "thing") + " went in", r.out && many(r.out, "thing") + " came out"].filter(Boolean);
  return (moved.length ? ": " + listed(moved) : "") + wornToo(r);
}
const wornToo = r => stayed(r) + (r.later ? ". " + (r.later === 1 ? "One of these changes happens" : many(r.later, "change") + " of these happen").replace(/^(\S+) changes of these/, "$1 of these changes") + " the next time Babyz starts" : "");
const stayed = r => r.stay?.length ? ". " + (r.stay.length > 3 ? many(r.stay.length, "thing") : listed(r.stay.map(x => x.replace(/\.[^.]+$/, "")))) + " stayed, because a baby is wearing " + (r.stay.length === 1 ? "it" : "them") : "";
const use = (p, on) => act("planSwitch", { id: p.id, on }, r => (p.kind === "baseline" ? (on ? "Using " : "No longer using ") + p.name : p.kind === "season" ? (on ? p.name + " stays on, whatever the date" : "Seasons follow the calendar") : p.name + (on ? " is on" : " is off")) + did(r)).catch(complain);
function useButtons(p) {
  if (p.kind === "baseline") return p.now ? [el("span", { className: "badge" }, "In use"), el("button", { onclick: () => use(p, false) }, "Stop using")] : [el("button", { className: "main", onclick: () => use(p, true) }, "Use this baseline")];
  if (p.kind === "season") return !lib.useSeasons || !homeOf(p).on ? [] : [p.now && el("span", { className: "badge" }, "Now"),
    lib.season === p.id ? el("button", { onclick: () => use(p, false) }, "Follow the calendar") : el("button", { onclick: () => use(p, true) }, p.now ? "Keep it on" : "Use now")];
  return [switched(p.on, p.on ? "On" : "Off", "", on => use(p, on))];
}
const switched = (checked, name, text, fn) => { const i = el("input", { type: "checkbox", checked, onchange: () => fn(i.checked) }); return el("label", { className: "switch" }, i, el("span", {}, name, text && el("small", {}, text))); };
function what(p) {
  const l = holds(p), n = k => l.filter(t => t.kind === k).length;
  return listed([n("Clothes") && n("Clothes") + " clothes", n("Toyz") && n("Toyz") + " toyz", n("Area") && many(n("Area"), "playscene")].filter(Boolean)) || "Empty";
}
const dates = p => day(p.from) + " to " + day(p.to);
function besides(p) {
  const held = new Set(holds(p).map(t => low(t.file))), hand = p.now ? lib.handIn.map(i => byId.get(i)).filter(t => t?.kind === kind && !held.has(low(t.file))) : [];
  const kept = new Set(lib.keptOut), left = p.now ? holds(p).filter(t => kept.has(t.id) && !t.in && t.kind === kind) : [];
  return [left.length > 0 && el("div", { className: "chips", id: "left" }, el("small", {}, many(left.length, "thing") + " of this plan " + (left.length === 1 ? "was" : "were") + " taken out by hand, and " + (left.length === 1 ? "stays" : "stay") + " out."), el("button", { className: "chip", onclick: () => put(idsOf(left)) }, "Put " + (left.length === 1 ? "it" : "them") + " back in")),
    hand.length > 0 && el("div", { className: "chips" }, el("small", {}, many(hand.length, "thing") + " that you put in by hand " + (hand.length === 1 ? "is" : "are") + " in the game too."), el("button", { className: "chip", onclick: () => out(idsOf(hand)) }, "Take out")),
    ...(p.now && kind === "Area" && lib.things.some(t => t.always && !held.has(low(t.file))) ? [el("h2", {}, "Seasonless ", el("small", {}, "Not in this plan, but in the game all year, whatever your plans say.")), alwaysCards(held)] : [])];
}
function planTop(p) {
  return [el("div", { className: "chips", style: "gap:12px" }, useButtons(p), el("span", {}, p.kind === "season" ? "A season of " + homeOf(p).name + ", " + dates(p) + (!homeOf(p).on ? ". It counts while " + homeOf(p).name + " is used." : !lib.useSeasons ? ". Seasons are switched off." : lib.season === p.id ? ". It stays on, whatever the date." : lib.season ? ". It waits while " + planOf("plan:" + lib.season).name + " is kept on." : "") : p.kind === "set" ? "A set of " + homeOf(p).name + ". Switch it on and off whenever you like." + (homeOf(p).on ? "" : " It counts while " + homeOf(p).name + " is used.") : here.startsWith("base:") ? "The baseline of " + p.name + ": what the house has before its seasons and sets go over the top." : "A house: its baseline, its seasons and its sets. It is in the game while you use it.")),
    ...(kind === "Area" ? p.kind === "baseline" && !here.startsWith("base:") ? [el("h2", {}, "Rooms ", el("small", {}, "By day and at night, in the baseline and in each season. Click a picture to change it."), el("button", { onclick: () => askMenuOrder(p) }, "Menu order…")), houseTable(p)]
      : [el("h2", {}, "Rooms ", el("small", {}, p.kind === "baseline" ? "A room that is empty here is left out of " + p.name + "." : "A room that is empty here looks as it usually does in " + homeOf(p).name + "."), el("button", { onclick: () => askMenuOrder(homeOf(p)) }, "Menu order…")), roomCards(p)] : []),
    ...(kind === "Area" ? [el("h2", {}, "More playscenes ", el("small", {}, "They are there beside the rooms, " + (p.kind === "season" ? "only in this season." : "as long as this plan is used."))), extraCards(p)] : []),
    ...besides(p),
    el("h2", {}, "Whole folders ", el("small", {}, "Things you add to these folders later come along by themselves.")),
    el("div", { className: "chips" }, p.has.filter(h => h.endsWith("/")).map(h => el("span", { className: "chip" }, folderName(h), el("button", { className: "quiet", title: "Take " + folderName(h) + " out of this plan", ariaLabel: "Take " + folderName(h) + " out of this plan", onclick: () => change(p, [], [h]) }, "✖"))),
      el("button", { className: "chip", onclick: () => askFolders(p) }, "Add folders…")),
    kind !== "Area" && el("h2", {}, KINDS[kind] + " in it")];
}
function plansTop() {
  const cards = (h, k) => el("div", { className: "cards" }, partsOf(h, k).map(p => {
    const c = el("div", { className: "card" + (p.now ? " now" : "") }, el("button", { className: "go", onclick: () => go("plan:" + p.id) }, el("b", {}, p.name), k === "season" && el("small", {}, dates(p)), el("small", {}, what(p))), el("div", { className: "foot" }, useButtons(p)));
    c.dataset.at = "plan:" + p.id; return c;
  }), el("button", { className: "card add", onclick: () => askNewPlan(k, null, h) }, { set: "New set…", season: "New season…" }[k]),
    k === "season" && !partsOf(h, k).length && el("button", { className: "card add", onclick: () => act("seasons", { of: h.id }, () => "Spring, summer, fall and winter are ready to fill").catch(complain) }, "Add the four seasons"));
  const baseCard = h => { const c = el("div", { className: "card" + (h.now ? " now" : "") }, el("button", { className: "go", onclick: () => go("base:" + h.id) }, el("b", {}, "Baseline"), el("small", {}, what(h)))); c.dataset.at = "base:" + h.id; return el("div", { className: "cards" }, c); };
  return [el("div", { className: "switches" },
    switched(lib.useSeasons, "Seasons", "Off: only your baseline and your sets count.", on => act("useSeasons", { on }, r => "Seasons are " + (on ? "on" : "off") + did(r)).catch(complain)),
    switched(lib.dayNight, "Day and night", "Off: it is always day, in every playscene.", on => act("dayNight", { on }, () => "Day and night is " + (on ? "on" : "off")).catch(complain)),
    lib.dayNight && switched(lib.nightAll, "Night for everything", "Off: only the playscenes turn to night. Babies, clothes and toys keep their daytime colors.", on => act("nightAll", { on }, () => on ? "Everything turns to night" : "Only the playscenes turn to night").catch(complain)),
    lib.dayNight && el("p", {}, "The color and the amount, indoors and outdoors, are in Babystepz's Settings, on the Seasons and Time tab."),
    HAS_WEATHER && switched(lib.weather, "Weather", "Off: good weather and clear skies in every playscene. There is no weather in the game yet, so for now this only keeps your choice.", on => act("weather", { on }, () => "Weather is " + (on ? "on" : "off")).catch(complain)),
    el("p", {}, "Seasons, and day and night, are switched on and off in Babystepz's Settings too, on the Seasons and Time tab. It is the same switch in both places.")),
    el("h2", {}, "Your houses ", el("small", {}, "Each baseline is a house with its own rooms, seasons and sets. You use one at a time, and what it doesn't have comes out of the game.")),
    ...houses().map(h => {
      const s = el("section", { className: "plan" + (h.now ? " now" : "") }, el("div", { className: "chips" }, el("h2", {}, h.name), el("small", {}, what(h)), useButtons(h), el("button", { onclick: () => go("plan:" + h.id) }, "Open")),
        el("h3", {}, "Baseline ", el("small", {}, "What " + h.name + " has before its seasons and sets go over the top.")), baseCard(h),
        el("h3", {}, "Seasons ", el("small", {}, !lib.useSeasons ? "Switched off." : h.on && lib.season ? planOf("plan:" + lib.season).name + " stays on, whatever the date." : "Each goes over the top of " + h.name + " between its days.")), cards(h, "season"),
        el("h3", {}, "Sets ", el("small", {}, "Switch them on and off whenever you like, apart from the seasons.")), cards(h, "set"));
      s.dataset.at = "plan:" + h.id; return s;
    }), el("div", { className: "cards" }, el("button", { className: "card add", onclick: () => askNewPlan("baseline") }, "New baseline…"))];
}

let toastTimer;
function toast(text, undo) {
  $("#toast span").textContent = text + (/[.!?…]$/.test(text) ? "" : "."); $("#toast button").hidden = !undo; $("#toast").hidden = false;
  clearTimeout(toastTimer); toastTimer = setTimeout(() => $("#toast").hidden = true, undo ? 9000 : 6000);
}
let jobs = 0, doing = null;
function act(what, args, say) {
  const key = JSON.stringify([what, args]);
  if (what !== "undo" && doing?.key === key) return doing.done;
  if (doing && Date.now() - doing.since > 700) return Promise.reject(new Error("The Planner is still busy with the last change"));
  const me = doing = { key, since: Date.now() };
  return me.done = run(what, args, say).finally(() => { if (doing === me) doing = null; });
}
async function run(what, args, say) {
  jobs++; document.body.classList.add("busy");
  let d, told = false;
  const began = Date.now(), far = setInterval(async () => {
    const [n, of] = Date.now() - began > 900 ? await ask("progress").catch(() => [0, 0]) : [0, -1];
    if (of >= 0 && !d && document.body.classList.contains("busy")) { told = true; toast("Working" + (of ? ": " + n.toLocaleString() + " of " + of.toLocaleString() : "") + "…"); }
  }, 500);
  try { d = await ask(what, args); } finally { clearInterval(far); jobs++; document.body.classList.remove("busy"); if (told) $("#toast").hidden = true; }
  take(d.list);
  const text = say && say(d.result);
  draw();
  if (text) toast(text, what !== "undo" && what !== "menuPic" && what !== "crop");
  return d.result;
}
const complain = e => { toast(e.message || "The planner lost touch with the game. Close it and open it again."); if (lib) draw(); refresh(); };
async function refresh() {
  const n = jobs, busy = () => n !== jobs || dragging || $("#dlg").open || !lib || edited;
  if (busy()) return;
  const l = await ask("list").catch(() => null), same = x => JSON.stringify({ ...x, news: null });
  if (!l || l.reading || busy() || same(l) === same(lib)) return;
  const big = viewing >= 0 && shown[viewing].id;
  take(l); draw();
  if (big) { const i = shown.findIndex(t => t.id === big); i >= 0 ? view(i) : shut(); }
}
addEventListener("focus", refresh);
const undo = () => act("undo", {}, r => "Undone: " + r.undone + wornToo(r)).catch(complain);
const nameOf = ids => ids.length === 1 ? byId.get(ids[0])?.name || "It" : many(ids.length, "thing");
const isAre = (name, ids, n, is = " is", are = " are") => ids.length === 1 ? name + is : many(n, "thing") + (n === 1 ? is : are);
const NEXT = " the next time Babyz starts";
const put = (ids, room) => { const n = nameOf(ids); return act("put", { ids, ...room }, r => { sel.clear(); return (r.in && r.later >= r.in ? isAre(n, ids, r.in, " goes", " go") + " in the game" + NEXT : r.in ? isAre(n, ids, r.in) + " in the game" : r.stay.length ? "Nothing was changed" : "Already in the game") + (r.later >= r.in ? stayed : wornToo)(r); }).catch(complain); };
const out = (ids, more = () => "") => { const n = nameOf(ids); return act("out", { ids }, r => { sel.clear(); return (r.out && r.later >= r.out ? isAre(n, ids, r.out, " leaves", " leave") + " the game" + NEXT : isAre(n, ids, r.out) + " out of the game") + (r.locked ? ". " + many(r.locked, "thing") + " stayed, because Babyz itself needs " + (r.locked === 1 ? "it" : "them") : "") + (r.later >= r.out ? stayed : wornToo)(r) + more(r); }).catch(complain); };
const TAKEN = /^lib\/Taken out( \d+)?\/$/;
const move = async (ids, folder) => {
  const l = ids.map(i => byId.get(i)).filter(Boolean), inside = l.filter(t => t.in).map(t => t.id), n = nameOf(ids);
  if (TAKEN.test(folder) && inside.length) {
    await out(inside, r => { const kept = [...new Set(inside.filter(i => i.startsWith("lib/")).map(i => i.slice(0, i.indexOf("/", 4) + 1)))].filter(f => !TAKEN.test(f)); return r.out && kept.length ? ". Kept in " + listed(kept.map(folderName)) : ""; });
    ids = ids.filter(i => !inside.includes(i) && !i.startsWith(folder)); if (!ids.length) return;
    return move(ids, folder);
  }
  return act("move", { ids, folder }, r => { sel.clear(); return (r.moved ? n + " moved to " : "Already in ") + folderName(folder) + (!inside.length ? "" : ids.length === 1 ? ". It stays in the game" : ". " + many(inside.length, "thing") + (inside.length === 1 ? " stays" : " stay") + " in the game"); }).catch(complain);
};
const change = (p, add, drop, say, room) => act("planChange", { id: p.id, add, drop, ...room }, () => { sel.clear(); return say || (add.length ? "Added to " : "Taken out of ") + p.name; }).catch(complain);

function dialog(titleText, okText, build, wide) {
  const d = $("#dlg"), form = d.querySelector("form"), err = el("p", { className: "err", role: "alert" });
  const ok = el("button", { className: "main", type: "submit", hidden: !okText }, okText), no = el("button", { type: "button", onclick: () => d.close() }, okText ? "Cancel" : "Close"), foot = el("footer", {}, no, ok);
  d.className = wide ? "wide" : "";
  form.replaceChildren(el("h2", {}, titleText));
  const run = build(form, ok, foot);
  form.append(err, foot);
  form.onsubmit = async e => { e.preventDefault(); if (ok.disabled || !run) return; ok.disabled = true; try { await run(); d.close(); } catch (x) { err.textContent = x.message; } ok.disabled = false; };
  if (d.open) d.close();
  d.showModal();
  form.querySelector("input[type=text]")?.select();
}
function radios(name, opts, first, changed) {
  const box = el("div", { className: "opts" }, opts.map(([value, text, small, off]) => el("label", { className: off ? "off" : "" }, el("input", { type: "radio", name, value, checked: value === first, disabled: !!off }), el("span", {}, text, small && el("small", {}, small)))));
  box.onchange = changed;
  return { box, get: () => box.querySelector(":checked")?.value, set: v => box.querySelector(`[value=${v}]`).checked = true };
}
function chooser(rows, ok, several) {
  const on = new Set(); ok.disabled = true;
  const box = el("div", { className: "pick" }, rows.map(r => typeof r === "string" ? el("h4", {}, r) : el("button", { type: "button", className: "row", ariaPressed: "false", onclick: e => {
    const b = e.currentTarget;
    if (!several) { on.clear(); box.querySelector(".on")?.classList.remove("on"); }
    on.has(r[0]) ? on.delete(r[0]) : on.add(r[0]); b.classList.toggle("on", on.has(r[0])); b.ariaPressed = String(on.has(r[0])); ok.disabled = !on.size;
  }, ondblclick: e => { if (!several) e.currentTarget.form.requestSubmit(); } }, el("span", { className: "nm" }, r[1]), r[2] !== undefined && el("span", { className: "n" }, String(r[2])))));
  return { box, get: () => [...on] };
}
function askNewFolder() {
  dialog("New folder", "Make folder", form => {
    const i = el("input", { type: "text", ariaLabel: "Folder name", placeholder: "Beach things, Best of Lacey…" }); form.append(i, el("p", {}, "It is made next to EZ Loader's own folders."));
    return () => act("newFolder", { name: i.value }, r => { here = r.folder; return "Folder made"; });
  });
}
function askRenameFolder(folder) {
  dialog("Rename folder", "Rename", form => {
    const i = el("input", { type: "text", value: folderName(folder), ariaLabel: "Folder name" }); form.append(i, el("p", {}, "Your plans follow along. EZ Loader doesn't: if it uses this folder, pick it again there."));
    return () => act("renameFolder", { folder, name: i.value }, r => { here = r.folder; return "Folder renamed"; });
  });
}
function askMove(ids) {
  dialog("Move " + nameOf(ids) + " to…", "Move here", (form, ok) => {
    const c = chooser(lib.folders.map(id => [id, folderName(id), counts.get(id) || 0]), ok); form.append(c.box);
    return () => move(ids, c.get()[0]);
  });
}
function datePick(md) {
  const [m, d] = md.split("-").map(Number), mo = el("select", { ariaLabel: "Month" }, MONTHS.map((n, i) => el("option", { value: i + 1 }, n))), da = el("select", { ariaLabel: "Day" });
  const fill = v => { const n = new Date(2000, mo.value, 0).getDate(); da.replaceChildren(...[...Array(n)].map((_, i) => el("option", { value: i + 1 }, String(i + 1)))); da.value = Math.min(v, n); };
  mo.value = m; fill(d); mo.onchange = () => fill(+da.value);
  return { box: el("div", {}, mo, " ", da), get: () => mo.value.padStart(2, "0") + "-" + da.value.padStart(2, "0") };
}
function season(p) {
  const a = datePick(p?.from || lib.today.slice(5)), b = datePick(p?.to || lib.today.slice(5));
  return { box: el("div", { className: "two" }, el("div", {}, "First day", a.box), el("div", {}, "Last day", b.box)), get: () => ({ from: a.get(), to: b.get() }) };
}
function askPlanKind() {
  if (!houses().length) return askNewPlan("baseline");
  dialog("New plan", "Next…", form => {
    const r = radios("kind", [["baseline", "Baseline", "A house: its rooms, clothes and toyz. You use one at a time."], ["season", "Season", "Goes over the top of a baseline between two days of the year."], ["set", "Set", "Goes over a baseline whenever you switch it on."]], "baseline"); form.append(r.box);
    return () => { setTimeout(() => askNewPlan(r.get())); };
  });
}
function askNewPlan(k, has, of) {
  if (k !== "baseline" && !houses().length) return toast("Make a baseline first. Seasons and sets belong to one");
  dialog({ baseline: "New baseline", set: "New set", season: "New season" }[k], "Make it", form => {
    const i = el("input", { type: "text", ariaLabel: "Name", placeholder: { baseline: "Everyday", set: "Beach day, Sleepover…", season: "Halloween, Christmas, Easter…" }[k] }), s = k === "season" && season();
    const now = lib.game, spot = t => t.kind + "/" + (t.slot || low(t.file)), full = new Set(lib.things.filter(t => lib.loader.include.includes(t.folder) && !t.loose).map(spot));
    const ez = lib.loader.include, own = now.filter(id => id.startsWith("original/") && !full.has(spot(byId.get(id))));
    const from = k === "baseline" && !has && radios("from", [["none", "Start empty"], ["game", "Start with what is in the game now", many(now.length, "thing")], ...(ez.length ? [["ez", "Start with EZ Loader's list", "The " + many(ez.length, "folder") + " that EZ Loader puts in, and the original game"]] : [])], "none");
    const home = k !== "baseline" && !of && el("select", { ariaLabel: "Baseline" }, houses().map(h => el("option", { value: h.id }, h.name)));
    if (home) home.value = (homeOf() || houses()[0]).id;
    form.append(i, ...[s && s.box, from && from.box, home && el("label", {}, "Belongs to ", home), of && el("p", {}, "It belongs to " + of.name + ".")].filter(Boolean));
    return () => act("planSave", { kind: k, ...(k === "baseline" ? {} : { of: of ? of.id : home.value }), name: i.value, has: has || { game: now, ez: [...ez, ...own] }[from && from.get()] || [], ...(s ? s.get() : {}) }, r => { if (!has && !(of && here === "plan:" + of.id)) here = "plan:" + r.id; sel.clear(); return i.value.trim() + " is made"; });
  });
}
function askPlanEdit(p) {
  dialog("Edit " + p.name, "Save", (form, ok, foot) => {
    const i = el("input", { type: "text", value: p.name, ariaLabel: "Name" }), s = p.kind === "season" && season(p);
    form.append(i, ...(s ? [s.box] : []), el("p", {}, (p.kind === "baseline" && lib.plans.some(q => q.of === p.id) ? "Deleting it deletes its seasons and sets too: " + listed(lib.plans.filter(q => q.of === p.id).map(q => q.name)) + ". " : "") + "Deleting a plan never deletes clothes, toyz or playscenes."));
    foot.prepend(el("button", { type: "button", className: "danger left", onclick: () => { $("#dlg").close(); act("planDelete", { id: p.id }, r => { here = "plans"; return p.name + " is deleted" + did(r); }).catch(complain); } }, "Delete plan"));
    return () => act("planSave", { id: p.id, name: i.value, ...(s ? s.get() : {}) }, () => "Saved");
  });
}
function askPlan(ids, label) {
  dialog("Add " + (label || nameOf(ids)) + " to…", lib.plans.length ? "Add" : "", (form, ok, foot) => {
    const c = chooser(houses().flatMap(h => [h.name, [h.id, "Always, in " + h.name], ...partsOf(h, "season").map(p => [p.id, "Season: " + p.name]), ...partsOf(h, "set").map(p => [p.id, "Set: " + p.name])]), ok);
    form.append(lib.plans.length ? c.box : el("p", {}, "You have no plans yet. Make one to put this in."));
    foot.prepend(el("button", { type: "button", onclick: () => askNewPlan("baseline", ids) }, "New baseline…"), ...(houses().length ? [el("button", { type: "button", onclick: () => askNewPlan("season", ids) }, "New season…"), el("button", { type: "button", className: "left", onclick: () => askNewPlan("set", ids) }, "New set…")] : []));
    return () => change(planOf("plan:" + c.get()[0]), ids, []);
  }, true);
}
function askFolders(p) {
  dialog("Add whole folders to " + p.name, "Add", (form, ok) => {
    const c = chooser([...lib.folders, "original/"].filter(id => !p.has.includes(id) && counts.get(id)).map(id => [id, folderName(id), counts.get(id)]), ok, true); form.append(c.box);
    return () => change(p, c.get(), []);
  });
}
function scenes(l, now, picked, room, kind, p) {
  const box = el("div", { className: "scenes" }, l.map(t => el("button", { type: "button", className: "card" + (t.id === now ? " on" : ""), onclick: e => { box.querySelector(".on")?.classList.remove("on"); e.currentTarget.classList.add("on"); picked(t); } },
    shot(t), el("b", {}, t.name), el("small", {}, folderName(t.folder) + (t.sub ? ", " + t.sub : "")), kind && t.room !== kind && el("small", {}, "Made as: " + roomName(t)), ownRoom(t, p) && el("small", {}, "In the " + ownRoom(t, p) + (room && ownRoom(t, p) !== room ? " until now" : "")), t.auto && el("small", {}, "Has its own night"), t.seasons && el("small", {}, "Has its own seasons: " + t.seasons.join(", ")))));
  return box;
}
function askRoom(slot, p) {
  const r = allRooms(p).find(x => x[0] === slot)[1], now = p ? roomOf(p, slot) : byId.get(r.id), key = r.name.replace(/ /g, "");
  const rank = t => t.slot ? 0 : ownRoom(t, p) === r.name ? 1 : t.room.replace(/\d+$/, "") === key ? 2 : 3;
  const l = lib.things.filter(t => t.kind === "Area" && (!t.slot || t.slot === slot)).sort((a, b) => rank(a) - rank(b) || collator.compare(a.name, b.name));
  dialog(r.name + (p ? p.kind === "season" ? " in " + fullName(p) : ", " + fullName(p) : ""), p ? "Use it in this plan" : "Use it now", (form, ok, foot) => {
    let to = null; ok.disabled = true;
    form.append(el("p", {}, (r.own ? "One of them is this room at a time, so each season can have another." : "The house's buttons go to the one you pick, and the room's own playscene makes way for it.") + " Not in this list: playscenes made with the ID of another room of the game. They are with that room."));
    form.append(scenes(l, now?.id, t => { to = t; ok.disabled = t === now; }, r.name, undefined, p));
    if (!p) form.append(el("p", {}, "Picked here, it stays until you choose something else. To give the room a playscene for each season, open your house under My plans."));
    if (p && now) foot.prepend(el("button", { type: "button", className: "left", onclick: () => { $("#dlg").close(); change(p, [], [now.id], p.kind === "baseline" ? r.name + " isn't in " + p.name + " any more" : r.name + " looks as usual in " + p.name).catch(complain); } }, p.kind === "baseline" ? "Leave this room out" : "As usual"));
    if (!p && now) foot.prepend(el("button", { type: "button", className: "left", onclick: () => { $("#dlg").close(); out([now.id]); } }, r.own || now.slot ? "Leave it empty" : "Back to the room's own"));
    return async () => { const room = to.slot ? {} : { room: r.name }; await (p ? change(p, [to.id], [], to.name + " is in " + p.name, room) : put([to.id], room)); };
  }, true);
}
function askIds() {
  const now = lib.clashes.filter(c => c.now), rest = lib.clashes.filter(c => !c.now);
  const can = l => l.flatMap(c => c.change).filter(x => x.to).map(x => x.id), all = [...new Set(can(lib.clashes))], inGame = [...new Set(can(now))];
  dialog("Things with the same ID", all.length ? "Give new IDs" : "", (form, ok) => {
    const name = id => byId.get(id)?.name || id, row = c => el("li", {}, el("b", {}, name(c.keeps)), " keeps " + c.number + ". ", c.change.map(x => x.to ? name(x.id) + " gets " + x.to + ". " : name(x.id) + " can't be changed. "));
    const list = (title, l) => l.length ? [el("h3", {}, title + " (" + l.length.toLocaleString() + ")"), el("ul", { className: "ids" }, l.map(row))] : [];
    form.append(el("p", {}, "Babyz loads only one thing with each ID. With new IDs, all of these can be in the game together."));
    const some = inGame.length && inGame.length < all.length && radios("ids", [["all", "All of them", many(all.length, "thing") + " to change, so anything can go with anything"], ["now", "Only what is in the game now", many(inGame.length, "thing") + " to change"]], "all");
    if (some) form.append(some.box);
    form.append(...list("In the game now", now), ...list("Not in the game together", rest),
      el("p", {}, "Only the ID inside the file changes. The original is copied to Resource\\Planner\\Originals first. Things in the game change the next time Babyz starts, and clothes that a baby wears once they are off. How much your babyz like a toy with a new ID starts over."));
    return () => act("newIds", { ids: some && some.get() === "now" ? inGame : all }, r => many(r.fixed, "thing") + (r.fixed === 1 ? " has" : " have") + " a new ID" + (r.later ? ". " + many(r.later, "change") + " in the game when Babyz starts again" : ""));
  }, true);
}
function fixPlan(p) {
  const left = p.stuck ? many(p.stuck, "ID") + (p.stuck === 1 ? " is" : " are") + " still used twice, because Babyz's own files and EZ Loader's seasons can't be changed" : "";
  if (!p.fix.length) return toast(left || "No IDs in " + p.name + " are in conflict");
  return act("newIds", { ids: p.fix }, r => many(r.fixed, "thing") + (r.fixed === 1 ? " has" : " have") + " a new ID" + (r.later ? ". " + many(r.later, "change") + " in the game when Babyz starts again" : "") + (left && ". " + left)).catch(complain);
}
function askHouse(name, p) {
  const of = p ? { of: homeOf(p).id } : {};
  dialog(name ? "Edit " + name : "New room", name ? "Save" : "Make it", (form, ok, foot) => {
    const i = el("input", { type: "text", value: name, maxLength: 60, ariaLabel: "Name", placeholder: "Sunroom, Garden, Library…" });
    form.append(i, el("p", {}, "It works like the rooms of the game: a playscene from your baseline, others for the seasons, and day and night. In the game, Babyz shows the playscene's own name."));
    if (name) foot.prepend(el("button", { type: "button", className: "danger left", onclick: () => { $("#dlg").close(); act("houseDelete", { name, ...of }, r => name + " is not a room any more. Its playscenes are still there" + wornToo(r)).catch(complain); } }, "Delete room"));
    return async () => { const r = await act("houseSave", { name: i.value, old: name, ...of }, () => name ? "Saved" : i.value.trim() + " is made"); if (!name) setTimeout(() => askRoom("house/" + r.name, p && planOf("plan:" + p.id))); };
  });
}
function menuSpots(h) {
  const out = new Map(), add = (spot, name, small) => { if (spot && !out.has(spot)) out.set(spot, { spot, name, small }); };
  for (const [slot, r] of allRooms(h)) { const t = h ? roomOf(h, slot) : byId.get(r.id); add(r.name, r.name, t ? (t.name === r.name ? "" : t.name) : h ? "Nothing in the baseline" : "Nothing in the game now"); }
  const beside = (t, where) => { if (t && canBeExtra(t, h)) add("area/" + low(t.file), t.name, where); };
  if (h) for (const q of [h, ...partsOf(h, "season"), ...partsOf(h, "set")]) for (const t of holds(q)) beside(t, q === h ? "Beside the rooms" : "Only in " + q.name);
  for (const t of lib.things) if (t.always) beside(t, "Seasonless");
  if (!h || h.on) for (const id of lib.game) beside(byId.get(id), "In the game now");
  return out;
}
function askMenuOrder(h) {
  const saved = (h ? h.menuOrder : lib.menuOrder) || [], spots = menuSpots(h), rest = [...spots.values()].filter(x => !saved.includes(x.spot)).sort((a, b) => collator.compare(a.name, b.name));
  let l = [...saved.filter(s => spots.has(s)).map(s => spots.get(s)), ...rest], dragged = null;
  const others = saved.filter(s => !spots.has(s));
  dialog("Order of the house menu" + (h && houses().length > 1 ? ", " + h.name : ""), "Save", (form, ok, foot) => {
    const box = el("ol", { className: "order" });
    const move = (i, j) => { if (j < 0 || j >= l.length || i === j) return; const [x] = l.splice(i, 1); l.splice(j, 0, x); fill(j); };
    const fill = focus => {
      box.replaceChildren(...l.map((x, i) => {
        const li = el("li", { draggable: true, ondragstart: e => { dragged = i; e.dataTransfer.effectAllowed = "move"; li.classList.add("drag"); }, ondragend: () => { dragged = null; li.classList.remove("drag"); },
          ondragover: e => { if (dragged !== null) { e.preventDefault(); e.dataTransfer.dropEffect = "move"; } }, ondrop: e => { e.preventDefault(); if (dragged !== null) move(dragged, i); } },
          el("span", { className: "n" }, String(i + 1)), el("span", { className: "nm" }, x.name, x.small && el("small", {}, x.small)),
          el("button", { type: "button", className: "quiet up", title: "Up", ariaLabel: x.name + ": up", disabled: i === 0, onclick: () => move(i, i - 1) }, "▲"),
          el("button", { type: "button", className: "quiet down", title: "Down", ariaLabel: x.name + ": down", disabled: i === l.length - 1, onclick: () => move(i, i + 1) }, "▼"));
        return li;
      }));
      if (focus !== undefined) box.children[focus]?.querySelector(focus > 0 ? ".up" : ".down")?.focus();
    };
    fill();
    form.append(el("p", {}, "The playscenes in the baby bar's house menu, from top to bottom. Drag them, or use the arrows. A room keeps its place whichever playscene is in it, by day, at night and in every season. What isn't in the game at the time is left out of the menu."), box);
    if (!l.length) form.append(el("p", {}, "There are no playscenes to put in order yet."));
    foot.prepend(el("button", { type: "button", className: "left", onclick: () => { $("#dlg").close(); act("menuOrder", { order: [], ...(h ? { of: h.id } : {}) }, () => "The house menu is in Babyz's own order again").catch(complain); } }, "Babyz's own order"));
    return () => act("menuOrder", { order: [...l.map(x => x.spot), ...others], ...(h ? { of: h.id } : {}) }, () => "Saved: the order of the house menu" + (h && !h.on ? ". It counts while " + h.name + " is used" : ""));
  }, true);
}
const sceneSummer = t => t.seasons.find(s => low(s) === "summer") || t.normal || t.seasons[0];
function askSceneSeasons(t, h, at) {
  const seasons = partsOf(h, "season"), chosen = (h.sceneSeasons || {})[low(t.file)] || {}, summer = sceneSummer(t);
  dialog(t.name + ": its seasons" + (houses().length > 1 ? ", " + h.name : ""), "Save", (form, ok) => {
    const picks = seasons.map(p => {
      const s = el("select", { ariaLabel: p.name, autofocus: p === at }, el("option", { value: "" }, "Not chosen: its " + summer), t.seasons.map(n => el("option", { value: n }, "Its " + n)));
      s.value = chosen[p.id] || "";
      return [p, s];
    });
    form.append(el("p", {}, t.name + " has seasons of its own: " + t.seasons.join(", ") + ". Choose which one it shows in each of " + h.name + "'s seasons. Any of them fits any season, so a winter of its own can be your summer. One not chosen for shows its " + summer + ", and so does a day that has no season."));
    if (picks.length) form.append(el("table", { className: "seasons" }, el("thead", {}, el("tr", {}, el("th", { scope: "col" }, h.name + "'s season"), el("th", { scope: "col" }, "Its season"))),
      el("tbody", {}, picks.map(([p, s]) => el("tr", {}, el("th", { scope: "row" }, p.name, el("small", {}, dates(p))), el("td", {}, s))))));
    else { form.append(el("p", {}, h.name + " has no seasons yet. Make some first, with \"New season…\" or \"Add the four seasons\".")); ok.disabled = true; }
    return () => act("sceneSeasons", { id: t.id, seasons: picks.map(([p, s]) => [p.id, s.value]), of: h.id }, () => "Saved: the seasons of " + t.name + (h.on ? "" : ". They count while " + h.name + " is used"));
  }, true);
}
function askNight(t, p) {
  const now = nightOf(t, p);
  dialog(t.name + " at night" + (p ? ", " + fullName(p) : ""), "Save", (form, ok) => {
    let other = now.how === "other" ? now.id : null;
    const l = lib.things.filter(x => x.kind === "Area" && x.id !== t.id).sort((a, b) => (b.room === t.room) - (a.room === t.room) || collator.compare(roomName(a), roomName(b)) || collator.compare(a.name, b.name)), see = () => { box.hidden = r.get() !== "other"; own.hidden = r.get() !== "other" && r.get() !== "auto"; ok.disabled = r.get() === "other" && !other; };
    const r = radios("night", [["tint", "Night colors", lib.nightAll ? "The same playscene, and everything in the game turns to the night's color." : "The same playscene turns to the night's color. Babies, clothes and toys don't."], ["auto", "The playscene's own night", t.auto ? "It has its own backdrops and animations for the night." : "Only for playscenes with their own backdrops and animations for the night. This one has none.", !t.auto], ["other", "Another playscene at night", "Pick it below.", !l.length], ["day", "Always day", "It looks the same all the time."]], now.how, () => see());
    const box = scenes(l, other, x => { other = x.id; see(); }, undefined, t.room, p);
    const tint = el("input", { type: "checkbox", checked: !!now.tint });
    const own = el("div", { className: "switches" }, el("label", { className: "switch" }, tint, el("span", {}, "Tint the night playscene too", el("small", {}, "The night's color goes over its background and animations as well. Leave it off if it is drawn dark already."))),
      el("p", {}, "At night this playscene shows the other one's background, and its windows and animations where both have the same ones. Closets, doors and where babies can walk stay this playscene's, so one made from the same room fits best."));
    form.append(r.box, own, box); if (!lib.dayNight) form.append(el("p", {}, "Day and night is switched off on the Plans page, so it is always day for now.")); see();
    return () => act("night", { id: t.id, how: r.get(), ...(p ? { plan: p.id } : {}), ...(r.get() === "other" ? { other } : {}), tint: tint.checked }, () => "Saved");
  }, true);
}
const MENU_W = 220, MENU_H = 44;
async function askMenuPic(t, label = t.name) {
  let now = "";
  try { now = (await ask("menuPic", { id: t.id })).result.strip; } catch (x) { complain(x); return; }
  dialog(t.name + " in the house menu", "Save", (form, ok, foot) => {
    const img = el("img", { src: picUrl(t), alt: t.name, draggable: false }), frame = el("div", { className: "mframe", tabIndex: 0, ariaLabel: "The strip's frame. The arrow keys move it" });
    const box = el("div", { className: "mpick" }, el("div", { className: "mhold" }, img, frame)), line = el("canvas", { width: MENU_W, height: MENU_H });
    let x = 0, y = 0, cut = !now, grab = null;
    const draw = () => {
      const c = line.getContext("2d"); c.clearRect(0, 0, MENU_W, MENU_H);
      if (cut && img.naturalWidth) c.drawImage(img, x, y, MENU_W, MENU_H, 0, 0, MENU_W, MENU_H);
      else if (now) { const o = new Image(); o.onload = () => { if (!cut) c.drawImage(o, 0, 0, MENU_W, MENU_H); }; o.src = "data:image/png;base64," + now; }
    };
    const place = (nx, ny) => {
      x = Math.max(0, Math.min(img.naturalWidth - MENU_W, Math.round(nx))); y = Math.max(0, Math.min(img.naturalHeight - MENU_H, Math.round(ny)));
      frame.style.left = x + "px"; frame.style.top = y + "px"; frame.style.backgroundPosition = -x + "px " + -y + "px";
    };
    const at = e => { const r = img.getBoundingClientRect(); return [e.clientX - r.left, e.clientY - r.top]; };
    ok.disabled = true;
    img.onload = () => {
      img.style.width = img.naturalWidth + "px"; img.style.height = img.naturalHeight + "px"; frame.style.backgroundImage = "url(" + JSON.stringify(img.src) + ")";
      place((img.naturalWidth - MENU_W) / 2, (img.naturalHeight - MENU_H) / 2); frame.scrollIntoView({ block: "center", inline: "center" }); draw(); ok.disabled = false;
    };
    box.onpointerdown = e => {
      if (!img.naturalWidth) return;
      const [px, py] = at(e); grab = e.target === frame ? [px - x, py - y] : [MENU_W / 2, MENU_H / 2];
      box.setPointerCapture(e.pointerId); cut = true; place(px - grab[0], py - grab[1]); draw(); e.preventDefault();
    };
    box.onpointermove = e => { if (!grab) return; const [px, py] = at(e); place(px - grab[0], py - grab[1]); draw(); };
    box.onpointerup = box.onpointercancel = () => { grab = null; };
    frame.onkeydown = e => {
      const k = { ArrowLeft: [-1, 0], ArrowRight: [1, 0], ArrowUp: [0, -1], ArrowDown: [0, 1] }[e.key], s = e.shiftKey ? 10 : 1;
      if (!k || !img.naturalWidth) return;
      e.preventDefault(); cut = true; place(x + k[0] * s, y + k[1] * s); draw();
    };
    form.append(el("p", {}, "Its line in the baby bar's house menu shows a strip of its picture, with its name on it. Drag the frame to the part you like, or click where it should go; the arrow keys move it a little (with Shift, more)."),
      el("div", { className: "mline" }, line, el("span", {}, label)), box,
      el("p", { className: "hint" }, now ? "The line shows the strip you cut before until you move the frame." : "It has none yet, so its line shows the skin's background.",
        " It goes with the picture itself: the same playscene in a season or at night, or under another name, shows it too. Skinz draws it."));
    if (now) foot.prepend(el("button", { type: "button", className: "danger left", onclick: () => { $("#dlg").close(); act("menuPic", { id: t.id, drop: true }, () => t.name + "'s line in the house menu has no picture now").catch(complain); } }, "No picture"));
    return () => {
      if (!cut) return Promise.resolve();
      const c = el("canvas", { width: MENU_W, height: MENU_H }); c.getContext("2d").drawImage(img, x, y, MENU_W, MENU_H, 0, 0, MENU_W, MENU_H);
      return act("menuPic", { id: t.id, png: c.toDataURL("image/png").split(",")[1] }, () => "Saved: " + t.name + "'s line in the house menu");
    };
  }, true);
}
const CROP_MIN_W = 320, CROP_MIN_H = 240;
async function askCrop(t) {
  let now;
  try { now = (await ask("crop", { id: t.id })).result; } catch (x) { complain(x); return; }
  const [W, H] = now.size, clamp = (v, lo, hi) => Math.max(lo, Math.min(hi, Math.round(v)));
  let r = now.crop ? [...now.crop] : [0, 0, W, H], grab = null, scale = 1;
  dialog(t.name + ": crop", "Save", (form, ok, foot) => {
    const img = el("img", { src: picUrl(t), alt: t.name, draggable: false });
    const frame = el("div", { className: "cframe", tabIndex: 0, ariaLabel: "The crop's frame. Drag it, or a corner of it; the arrow keys move it" }, ["nw", "ne", "sw", "se"].map(k => el("span", { className: "chandle " + k })));
    const hold = el("div", { className: "chold" }, img, frame), box = el("div", { className: "cpick" }, hold);
    const num = label => el("input", { type: "number", min: 0, step: 1, ariaLabel: label, onchange: () => set(+fx.value, +fy.value, +fw.value, +fh.value) });
    const fx = num("Left"), fy = num("Top"), fw = num("Width"), fh = num("Height"), whole = el("small", {});
    const show = () => {
      Object.assign(frame.style, { left: r[0] * scale + "px", top: r[1] * scale + "px", width: r[2] * scale + "px", height: r[3] * scale + "px",
        backgroundSize: W * scale + "px " + H * scale + "px", backgroundPosition: -r[0] * scale + "px " + -r[1] * scale + "px" });
      fx.value = r[0]; fy.value = r[1]; fw.value = r[2]; fh.value = r[3];
      whole.textContent = r[0] === 0 && r[1] === 0 && r[2] === W && r[3] === H ? "The whole picture: no crop, and scroll bars when it is bigger than the game's window." : "Only this part, " + r[2] + " × " + r[3] + ", with no scroll bars.";
    };
    const set = (x, y, w, h) => { w = clamp(w || 0, CROP_MIN_W, W); h = clamp(h || 0, CROP_MIN_H, H); r = [clamp(x || 0, 0, W - w), clamp(y || 0, 0, H - h), w, h]; show(); };
    const at = e => { const b = img.getBoundingClientRect(); return [(e.clientX - b.left) / scale, (e.clientY - b.top) / scale]; };
    ok.disabled = true;
    img.onload = () => {
      scale = Math.min(1, 820 / W, Math.max(200, Math.min(470, innerHeight * .55 - 20)) / H);
      img.style.width = W * scale + "px"; img.style.height = H * scale + "px"; frame.style.backgroundImage = "url(" + JSON.stringify(img.src) + ")";
      show(); ok.disabled = false;
    };
    box.onpointerdown = e => {
      if (!img.naturalWidth) return;
      const [px, py] = at(e), k = e.target.classList.contains("chandle") ? [...e.target.classList].find(c => c !== "chandle") : null;
      if (k) grab = { k, fx: k.includes("w") ? r[0] + r[2] : r[0], fy: k.includes("n") ? r[1] + r[3] : r[1] };
      else if (e.target === frame) grab = { dx: px - r[0], dy: py - r[1] };
      else { grab = { dx: r[2] / 2, dy: r[3] / 2 }; set(px - grab.dx, py - grab.dy, r[2], r[3]); }
      box.setPointerCapture(e.pointerId); e.preventDefault();
    };
    box.onpointermove = e => {
      if (!grab) return;
      const [px, py] = at(e);
      if (!grab.k) return set(px - grab.dx, py - grab.dy, r[2], r[3]);
      const [l, rr] = grab.k.includes("w") ? [clamp(px, 0, grab.fx - CROP_MIN_W), grab.fx] : [grab.fx, clamp(px, grab.fx + CROP_MIN_W, W)];
      const [tp, b] = grab.k.includes("n") ? [clamp(py, 0, grab.fy - CROP_MIN_H), grab.fy] : [grab.fy, clamp(py, grab.fy + CROP_MIN_H, H)];
      set(l, tp, rr - l, b - tp);
    };
    box.onpointerup = box.onpointercancel = () => { grab = null; };
    frame.onkeydown = e => {
      const k = { ArrowLeft: [-1, 0], ArrowRight: [1, 0], ArrowUp: [0, -1], ArrowDown: [0, 1] }[e.key], s = e.shiftKey ? 10 : 1;
      if (!k || !img.naturalWidth) return;
      e.preventDefault(); set(r[0] + k[0] * s, r[1] + k[1] * s, r[2], r[3]);
    };
    const preset = (text, w, h) => W >= w && H >= h && (W !== w || H !== h) && el("button", { type: "button", onclick: () => set((W - w) / 2, H - h, w, h) }, text);
    form.append(el("p", {}, "In the game this playscene is what is inside the frame and nothing else: no scroll bars, and the babies stay inside it. Drag the frame, or a corner of it to make it larger or smaller; click the picture to move it there. The arrow keys move it a little (with Shift, more)."),
      box,
      el("div", { className: "crow" }, el("label", {}, "Left ", fx), el("label", {}, "Top ", fy), el("label", {}, "Width ", fw), el("label", {}, "Height ", fh),
        preset("1024 × 768", 1024, 768), preset("800 × 600", 800, 600), el("button", { type: "button", onclick: () => set(0, 0, W, H) }, "Whole picture")),
      el("p", { className: "hint" }, whole, " The picture is " + W + " × " + H + ". A crop goes with the picture itself, so the same playscene in a season or under another name has it too. The game shows it the next time a room is gone to."));
    if (now.crop) foot.prepend(el("button", { type: "button", className: "danger left", onclick: () => { $("#dlg").close(); act("crop", { id: t.id, drop: true }, () => t.name + " shows all of its picture now").catch(complain); } }, "No crop"));
    return () => act("crop", { id: t.id, rect: r }, x => x.crop ? "Saved: " + t.name + " is cropped to " + x.crop[2] + " × " + x.crop[3] : t.name + " shows all of its picture");
  }, true);
}
function askWeather(t, p) {
  const now = p.weather[t.id] || {}, again = () => setTimeout(() => askWeather(t, planOf("plan:" + p.id)));
  const set = (k, other) => act("sceneWeather", { plan: p.id, id: t.id, kind: k, other }, () => WEATHER[k] + (other ? ": " + byId.get(other).name : ": as usual")).then(again);
  dialog(t.name + " and the weather, " + fullName(p), "", form => {
    form.append(el("p", {}, "There is no weather in the game yet, so nothing of this shows for now. What you pick here is kept for when there is."),
      el("div", { className: "scenes year" }, Object.entries(WEATHER).map(([k, n]) => { const o = byId.get(now[k]), pick = () => askSky(t, p, k, set, again); return el("div", { className: "card" }, el("button", { type: "button", className: "go", onclick: pick }, shot(o, "As usual"), el("b", {}, n), el("small", {}, o ? o.name : "The same playscene")),
        el("div", { className: "foot" }, el("button", { type: "button", onclick: pick }, o ? "Change…" : "Choose…"), o && el("button", { type: "button", onclick: () => set(k, null).catch(complain) }, "As usual"))); })));
  }, true);
}
function askSky(t, p, k, set, back) {
  const l = lib.things.filter(x => x.kind === "Area" && low(x.file) !== low(t.file)).sort((a, b) => (b.room === t.room) - (a.room === t.room) || collator.compare(roomName(a), roomName(b)) || collator.compare(a.name, b.name));
  dialog(WEATHER[k] + ": " + t.name, "Use it", (form, ok, foot) => {
    let to = null; ok.disabled = true;
    form.append(scenes(l, p.weather[t.id]?.[k], x => { to = x.id; ok.disabled = false; }, undefined, t.room, p));
    foot.prepend(el("button", { type: "button", className: "left", onclick: back }, "Back"));
    return () => set(k, to);
  }, true);
}

function tagEditor(things, changed, refused = () => false) {
  let pic = false;
  const had = t => pic && t.looks || t.colors || [], start = new Map(), colors = new Map(), words = new Map(), names = new Map(cats.map(c => [low(c), c])), count = k => start.set(k, (start.get(k) || 0) + 1);
  const tally = () => { start.clear(); for (const t of things) { had(t).forEach(count); t.cats?.forEach(c => count("#" + low(c))); } };
  tally();
  const is = (m, k, s) => m.has(k) ? m.get(k) : start.get(s) === things.length, some = (m, k, s) => !m.has(k) && start.has(s);
  const result = t => ({ id: t.id, colors: [...had(t).filter(c => colors.get(c) !== false), ...[...colors].filter(([c, v]) => v && !had(t).includes(c)).map(([c]) => c)],
    cats: [...(t.cats || []).filter(c => words.get(low(c)) !== false), ...[...words].filter(([c, v]) => v && !t.cats?.some(x => low(x) === c)).map(([c]) => names.get(c))] });
  const add = () => { if (i.value.trim() && refused()) return i.value = ""; const c = i.value.trim().replace(/\s+/g, " "); if (!c) return; if (!names.has(low(c))) names.set(low(c), c); words.set(low(c), true); i.value = ""; show(); changed(); };
  const hue = el("div"), say = el("p"), chips = el("div", { className: "chips" }), i = el("input", { type: "text", placeholder: "New category", ariaLabel: "New category", maxLength: 47, oninput: () => { if (refused()) i.value = ""; else changed(); }, onkeydown: e => { if (e.key === "Enter") { e.preventDefault(); e.stopPropagation(); add(); i.focus(); } } });
  function show() {
    hue.replaceChildren(dots(c => is(colors, c, c), c => { if (refused()) return; const v = !is(colors, c, c); colors.delete(c); colors.set(c, v); show(); changed(); }, c => some(colors, c, c)));
    const main = things.length === 1 && result(things[0]).colors[0];
    say.textContent = main ? "Main color: " + main : "The first color you pick is the main one.";
    chips.replaceChildren(...[...names].map(([k, c]) => { const v = is(words, k, "#" + k); return el("button", { type: "button", className: "chip" + (v ? " on" : some(words, k, "#" + k) ? " some" : ""), ariaPressed: String(v), onclick: () => { if (refused()) return; words.set(k, !v); show(); changed(); } }, c); }), i);
  }
  show();
  return { box: el("div", { className: "tags" }, el("h3", {}, "Colors"), hue, say, things.some(t => t.looks) ? el("button", { type: "button", onclick: () => { if (refused()) return; pic = true; colors.clear(); tally(); show(); changed(); } }, "Auto-tag colors") : el("p", {}, "No color is more than half of " + (things.length === 1 ? "its picture" : "any of these pictures") + ", so there is nothing to auto-tag."), el("h3", {}, "Categories"), chips), items: () => { add(); return things.map(result); } };
}
const locked = l => { const n = l.filter(t => t.in); return n.length ? (n.length === 1 ? n[0].name + " is in the game, so its tags can't be changed. Take it out first" : many(n.length, "thing") + " of these are in the game, so their tags can't be changed. Take them out first") : ""; };
const tagged = r => r.tagged ? "Tags saved for " + many(r.tagged, "thing") + copied(r) : "Nothing to change";
const copied = r => r.copied ? ". " + (r.tagged === 1 ? "It is" : r.copied.toLocaleString() + " of them " + (r.copied === 1 ? "is" : "are")) + " from the original game: the tagged " + (r.copied === 1 ? "copy is" : "copies are") + " in the folder “Original Clothes”" : "";
function askTags(things) {
  const l = things.filter(t => t.kind === "Clothes" && !t.untaggable);
  if (!l.length) return toast("These can't have tags");
  if (locked(l)) return toast(locked(l));
  dialog("Tags for " + nameOf(l.map(t => t.id)), "Save tags", form => {
    const e = tagEditor(l, () => {});
    form.append(e.box, el("p", {}, (l.length > 1 ? "A dashed tag is on some of them, and stays that way unless you click it. " : "") + "Tags go into the clothing files, and the closets in the game sort by them."));
    return () => act("tag", { items: e.items() }, tagged);
  }, true);
}

function autoTag(things) {
  const l = things.filter(t => t.kind === "Clothes" && !t.untaggable), bare = l.filter(t => !t.colors), can = bare.filter(t => t.looks), had = l.length - bare.length, mixed = bare.length - can.length;
  const rest = (had ? ". " + many(had, "thing") + " already had colors" : "") + (mixed ? ". " + many(mixed, "thing") + (mixed === 1 ? " has" : " have") + " no color that is more than half of the picture" : "");
  if (!can.length) return toast("Nothing to auto-tag" + rest);
  if (locked(can)) return toast(locked(can));
  return act("tag", { items: can.map(t => ({ id: t.id, colors: t.looks, cats: t.cats || [] })) }, r => (r.tagged ? "Colors tagged for " + many(r.tagged, "thing") : "Nothing to change") + copied(r) + rest).catch(complain);
}

function view(i) {
  viewing = i; edited = false;
  const t = shown[i], img = $("#big"), scene = t.kind === "Area", narrow = innerWidth <= 1000, w = t.w || 1024, h = t.h || 768;
  const fit = Math.min((narrow ? innerWidth * .7 : innerWidth - 580) / w, (narrow ? innerHeight * .4 : innerHeight - 120) / h), x = scene ? Math.min(fit, 1) : Math.max(1, Math.min(4, Math.floor(fit)));
  $("#viewer").hidden = false;
  img.src = picUrl(t); img.alt = t.name; img.className = scene ? "" : "thing"; img.width = Math.round(w * x); img.height = Math.round(h * x);
  const plans = lib.plans.filter(p => holds(p).includes(t)).map(fullName), p = (text, className = "") => el("p", { className }, text);
  const about = [el("h2", {}, t.name), p(scene ? roomName(t) + (t.slot ? "" : t.house ? ", in the " + t.house : ", an extra room") : (t.shelf || []).join(", ") || "Not shown in any closet"), p(folderName(t.folder) + (t.sub ? ", " + t.sub : "") + " · " + t.file), t.inside && p("Babyz calls it " + t.inside + "."),
    el("button", { className: t.in ? "" : "main", onclick: () => t.in ? out([t.id]) : put([t.id]) }, t.in ? "Take out of the game" : t.slot ? "Use it as the " + lib.rooms[t.slot].name : t.house ? "Use it as the " + t.house : "Put in the game"),
    t.worn && p(listed(t.worn) + (t.worn.length === 1 ? " is" : " are") + " wearing it."),
    t.other && !t.slot && p("The game has a different file with this name. Putting this one in replaces it, and the other one is kept."),
  ];
  if (t.kind === "Clothes" && !t.untaggable) {
    const save = el("button", { className: "main", hidden: true, onclick: () => act("tag", { items: e.items() }, tagged).catch(complain) }, "Save tags"), e = tagEditor([t], () => { save.hidden = false; edited = true; }, () => { if (t.in) toast(locked([t])); return t.in; });
    about.push(e.box, save);
  }
  const twin = lib.clashes.find(c => c.keeps === t.id || c.change.some(x => x.id === t.id));
  if (twin) about.push(el("p", {}, "It has the same ID as " + listed([twin.keeps, ...twin.change.map(x => x.id)].filter(i => i !== t.id).map(i => byId.get(i)?.name || i)) + ", so Babyz can't have both. ", el("button", { onclick: askIds }, "See IDs…")));
  if (scene) {
    about.push(el("h3", {}, "Seasons"), switched(!!t.always, "Seasonless", "In the game all year, whatever season, set or baseline is on.", on => always([t.id], on)));
    const seasons = homeOf() ? partsOf(homeOf(), "season") : [];
    if (canBeExtra(t) && seasons.length) about.push(p("Or beside the rooms, only in:"), ...seasons.map(x => switched(holds(x).some(y => low(y.file) === low(t.file)), x.name, dates(x), on => extras(x, [holds(x).find(y => low(y.file) === low(t.file))?.id || t.id], on).catch(complain))));
    const names = [...Object.values(lib.rooms).map(x => x.name).filter(n => n === t.house), ...lib.house.map(h => h.name)];
    if (!t.slot && names.length) {
      const s = el("select", { ariaLabel: "Room", onchange: () => act("roomOf", { ids: [t.id], room: s.value }, r => t.name + (s.value ? " belongs to the " + s.value : " is in no room") + did(r)).catch(complain) }, el("option", { value: "" }, "No room"), names.map(n => el("option", { value: n }, n)));
      s.value = t.house || ""; about.push(el("h3", {}, "Belongs to"), s);
    }
  }
  if (scene) about.push(el("h3", {}, "At night"), p(nightName(t)), el("button", { onclick: () => askNight(t, planOf("plan:" + t.by)) }, "Night…"));
  if (scene) about.push(el("h3", {}, "In the house menu"), p("Its line in the baby bar's house menu: a strip of its picture under its name."), el("button", { onclick: () => askMenuPic(t) }, "Menu picture…"));
  if (scene) about.push(el("h3", {}, "Crop"), p("All of its picture, with scroll bars when it is bigger than the game's window, or only a part of it."), el("button", { onclick: () => askCrop(t) }, "Crop…"));
  about.push(el("h3", {}, "Plans"), p(plans.length ? listed(plans) : "In no plan"), el("button", { onclick: () => askPlan([t.id]) }, "Add to a plan…"));
  $("#about").replaceChildren(...about.filter(Boolean));
  $("#prev").disabled = i === 0; $("#next").disabled = i === shown.length - 1;
}
function shut() { const i = viewing; viewing = -1; edited = false; $("#viewer").hidden = true; focusTile(i); }
function focusTile(i) {
  while (i >= $("#grid").children.length && $("#grid").children.length < shown.length) grow(400);
  const t = $("#grid").children[i]; if (t) { t.focus({ preventScroll: true }); t.scrollIntoView({ block: "nearest" }); }
}

function pick(i, e) {
  const id = shown[i].id;
  if (e.shiftKey && anchor !== null) { const [a, b] = [Math.min(anchor, i), Math.max(anchor, i)]; for (let k = a; k <= b; k++) sel.add(shown[k].id); }
  else { sel.has(id) ? sel.delete(id) : sel.add(id); anchor = i; }
  drawSel();
}
$("#grid").addEventListener("click", e => {
  const d = e.target.closest(".photo"); if (!d) return;
  const i = +d.dataset.i, t = shown[i];
  if (e.target.closest(".io")) planOf(here) ? change(planOf(here), [], [t.id]) : t.in ? out([t.id]) : put([t.id]);
  else if (e.target.closest(".tick") || e.ctrlKey || e.metaKey || e.shiftKey || sel.size) pick(i, e);
  else view(i);
});

$("#sheet").addEventListener("pointerdown", e => {
  if (e.button || e.target.closest("img, .nm, button:not(.tick), input, label, .card, .note, .chip") || e.offsetX > $("#sheet").clientWidth) return;
  const sheet = $("#sheet"), box = $("#lasso"), r = sheet.getBoundingClientRect(), at = ev => [ev.clientX - r.left, ev.clientY - r.top + sheet.scrollTop];
  const [x0, y0] = at(e), before = new Set(e.ctrlKey || e.shiftKey ? sel : []); let last = e, timer = 0, moved = false;
  const update = () => {
    const [x, y] = at(last), L = Math.min(x, x0), T = Math.min(y, y0), R = Math.max(x, x0), B = Math.max(y, y0);
    if (!moved && R - L + B - T < 8) return; moved = true;
    Object.assign(box.style, { left: L + "px", top: T + "px", width: R - L + "px", height: B - T + "px" }); box.hidden = false;
    sel = new Set(before); [...$("#grid").children].forEach((t, i) => { if (t.offsetLeft < R && t.offsetLeft + t.offsetWidth > L && t.offsetTop < B && t.offsetTop + t.offsetHeight > T) sel.add(shown[i].id); });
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
  const d = e.target.closest?.(".photo"), r = e.target.closest?.("#tree [data-at]");
  if (d) { const id = shown[d.dataset.i].id; if (!sel.has(id)) { sel = new Set([id]); drawSel(); } dragging = picked().map(t => t.id); }
  else if (r?.dataset.at.endsWith("/")) dragging = [r.dataset.at]; else return;
  $("#dragcard").textContent = d ? many(dragging.length, "thing") : folderName(dragging[0]);
  e.dataTransfer.setDragImage($("#dragcard"), -12, -8); e.dataTransfer.effectAllowed = "copyMove"; e.dataTransfer.setData("text/plain", "");
});
const target = e => {
  const r = e.target.closest?.("[data-at]"); if (!dragging || !r) return null;
  const at = r.dataset.at; return isPlan(at) || !dragging[0].endsWith("/") && (at === "game" || at.startsWith("lib/")) ? r : null;
};
addEventListener("dragover", e => { const r = target(e); document.querySelectorAll(".drop").forEach(x => x !== r && x.classList.remove("drop")); if (r) { e.preventDefault(); r.classList.add("drop"); } });
addEventListener("drop", e => { const r = target(e); if (!r) return; e.preventDefault(); const at = r.dataset.at, ids = dragging; dragging = null; at === "game" ? put(ids) : isPlan(at) ? change(planOf(at), ids, []) : move(ids, at); });
addEventListener("dragend", () => { dragging = null; document.querySelectorAll(".drop").forEach(x => x.classList.remove("drop")); });

const idsOf = l => l.map(t => t.id);
const DO = { put: () => put(idsOf(picked().filter(t => !t.in))), out: () => out(idsOf(picked().filter(t => t.in))), tags: () => askTags(picked()), autotag: () => autoTag(picked()), always: () => always(idsOf(picked()), true), notalways: () => always(idsOf(picked().filter(t => t.always)), false), plan: () => askPlan(idsOf(picked())),
  unplan: () => change(planOf(here), [], idsOf(picked())), move: () => askMove(idsOf(picked())), clear: () => { sel.clear(); drawSel(); } };
addEventListener("click", e => {
  const b = e.target.closest("button, #viewer"); if (!b) return;
  if (b.dataset.do) DO[b.dataset.do]();
  else if (b.matches("#tree [data-at]")) go(b.dataset.at);
  else if (b.dataset.kindto) { kind = b.dataset.kindto; keep("kind", kind); f = { shelf: "", color: "", cat: "", state: f.state }; sel.clear(); draw(); $("#sheet").scrollTop = 0; }
  else if (b.dataset.size) setSize(b.dataset.size);
  else if (b.id === "viewer" ? e.target === b : b.id === "shut") shut();
  else if (b.id === "prev") view(viewing - 1);
  else if (b.id === "next") view(viewing + 1);
  else if (b.id === "newfolder") askNewFolder();
  else if (b.id === "newplan") askPlanKind();
  else if (b.id === "foldermenu") askRenameFolder(here);
  else if (b.id === "planmenu") askPlanEdit(planOf(here));
  else if (b.id === "planids") fixPlan(planOf(here));
  else if (b.id === "update") act("update", {}, r => "The game follows your plans" + did(r)).catch(complain);
  else if (b.id === "all") { sel = sel.size === shown.length ? new Set() : new Set(idsOf(shown)); drawSel(); }
  else if (b.parentElement?.id === "toast") undo();
});
addEventListener("keydown", e => {
  if (!lib || $("#dlg").open || e.target.matches("input[type=text], input[type=search], select")) { if (e.key === "Escape" && e.target.id === "find") { e.target.value = ""; draw(); } return; }
  const ctrl = e.ctrlKey || e.metaKey, k = e.key;
  if (ctrl && k === "z") undo();
  else if (viewing >= 0) { if (k === "ArrowLeft" && viewing > 0) view(viewing - 1); else if (k === "ArrowRight" && viewing < shown.length - 1) view(viewing + 1); else if (k === "Escape") shut(); else return; }
  else if (ctrl && k === "a") { sel = new Set(idsOf(shown)); drawSel(); }
  else if (k === "Escape") DO.clear();
  else if (k.startsWith("Arrow") && shown.length && !document.activeElement.closest("#cover, header, #top")) {
    const on = document.activeElement.closest(".photo"), across = getComputedStyle($("#grid")).gridTemplateColumns.split(" ").length;
    const i = on ? +on.dataset.i + { ArrowLeft: -1, ArrowRight: 1, ArrowUp: -across, ArrowDown: across }[k] : 0;
    if (i >= 0 && i < shown.length) { focusTile(i); if (e.shiftKey) { anchor ??= i; sel.add(shown[i].id); if (on) sel.add(shown[on.dataset.i].id); drawSel(); } }
  }
  else if ((k === " " || k === "Enter") && document.activeElement.matches(".photo")) k === " " ? pick(+document.activeElement.dataset.i, e) : view(+document.activeElement.dataset.i);
  else return;
  e.preventDefault();
});
function setSize(s) { document.body.dataset.size = s; keep("size", s); for (const b of $("#size").children) { b.classList.toggle("on", b.dataset.size === s); b.ariaPressed = String(b.dataset.size === s); } if (lib) draw(); }
let typing; $("#find").oninput = () => { clearTimeout(typing); typing = setTimeout(() => { if (lib) { sel.clear(); draw(); } }, 120); };
addEventListener("resize", () => { if (viewing >= 0 && !edited) view(viewing); });

const same = $("#sameskin input"), choose = skin => ask("skin", { skin }).then(wear, e => { wear(worn); complain(e); });
function swatch({ id, name }) {
  const r = el("input", { type: "radio", name: "skin", value: id, ariaLabel: name, title: name, onchange: () => choose(id) });
  if (id === "classic") r.dataset.skin = id;
  else skinColors(id, { cover: "--skin-accent", paper: "--skin-panel", "ring-edge": "--skin-accent-dark" }).then(c => { for (const [k, v] of Object.entries(c)) r.style.setProperty("--" + k, v); });
  return r;
}
same.onchange = () => choose(same.checked ? "" : worn.skin);
let worn;
function wear(s) {
  if (JSON.stringify(s.skins) !== JSON.stringify(worn?.skins)) $("#skins").replaceChildren(...s.skins.map(swatch));
  worn = s; dress(s.skin);
  for (const r of $("#skins").children) r.checked = r.value === s.skin;
  $("#skinname").textContent = "Skin: " + s.skins.find(k => k.id === s.skin).name; $("#sameskin").hidden = !s.skinz; same.checked = !s.own;
}
window.chrome?.webview?.addEventListener("message", e => wear(e.data));

function askHome(c) {
  const opts = [...c.found.map((p, i) => ["f" + i, "Petz EZ Loader's folder", p]), ["pick", c.found.length ? "Another folder…" : "Petz EZ Loader's folder…", "You show the planner where it is."], ["own", "A new folder of the planner's own", c.own]];
  $("#empty").textContent = "First choose where your clothes, toyz and playscenes are kept."; $("#empty").hidden = false;
  dialog("Where are your things kept?", "Use this", (form, ok, foot) => {
    const r = radios("home", opts, opts[0][0]); form.append(el("p", {}, "The planner takes clothes, toyz and playscenes from there to the game and back. Petz EZ Loader's own folders stay as they are."), r.box);
    if (c.why) form.append(el("p", { className: "err" }, c.why));
    foot.firstChild.hidden = !lib;
    $("#dlg").oncancel = e => { if (!lib) e.preventDefault(); };
    return async () => {
      const how = r.get();
      await ask("library", how[0] === "f" ? { how: "found", path: c.found[how.slice(1)] } : { how });
      $("#dlg").oncancel = null;
      if (how === "pick") return setTimeout(picking);
      location.reload();
    };
  }, true);
}
async function picking() {
  const c = (await ask("library", { how: "look" }).catch(() => ({}))).choose;
  if (!c || c.picking) return setTimeout(picking, 400);
  if (c.why) askHome(c); else location.reload();
}
$("#home").onclick = async () => { try { askHome((await ask("library", { how: "look" })).choose); } catch (e) { complain(e); } };

setSize(keep("size") || "actual");
wear(JSON.parse(document.documentElement.dataset.wear));
async function start() {
  try {
    const l = await ask("list");
    if (l.choose) return askHome(l.choose);
    $("#home").hidden = !l.home;
    if (l.reading) {
      const [n, all] = l.reading;
      $("#empty").textContent = all ? "Looking through your things for the first time: " + n.toLocaleString() + " of " + all.toLocaleString() + "…" : "Opening the planner…";
      return setTimeout(start, 300);
    }
    here = keep("here") || "game"; kind = KINDS[keep("kind")] ? keep("kind") : "Clothes"; take(l); draw();
    if (l.news) toast(listed([l.news.ended.length ? listed(l.news.ended) + " is over" : "", l.news.began.length ? listed(l.news.began) + " has begun" : ""].filter(Boolean)) + did(l.news), true);
  } catch (e) { complain(e); }
}
start();
