"use strict";
const skinAt = (id, file) => `skins/${encodeURIComponent(id)}/${file}`;
let dressing = document.documentElement.dataset.skin;

function dress(id) {
  if (id === dressing) return;
  dressing = id;
  const html = document.documentElement, old = document.querySelectorAll("link.skin");
  const put = (file, where) => new Promise(done => {
    const l = document.createElement("link");
    l.className = "skin"; l.rel = "stylesheet"; l.href = skinAt(id, file); l.onload = l.onerror = done; document.head[where](l);
  });
  Promise.all(id === "classic" ? [] : [put("skin.rcss", "prepend"), put("page.css", "append")]).then(() => {
    if (dressing !== id) return;
    for (const l of old) l.remove();
    html.dataset.skin = id; html.classList.toggle("dialog", id !== "classic");
  });
}

async function skinColors(id, wanted) {
  const [page, rcss] = await Promise.all(["page.css", "skin.rcss"].map(f => fetch(skinAt(id, f)).then(r => r.ok ? r.text() : "")));
  const said = (css, name) => css.match(new RegExp(name + ":\\s*([^;}]+)"))?.[1].trim();
  return Object.fromEntries(Object.entries(wanted).map(([mine, skinz]) => [mine, said(page, "--" + mine) ?? said(rcss, skinz) ?? ""]));
}
