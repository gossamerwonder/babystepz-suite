# RmlUi and FreeType

Skinz links two libraries, built for x86 with the static C runtime into `deps\`:

| Library | Version | Commit | Licence |
|---|---|---|---|
| [RmlUi](https://github.com/mikke89/RmlUi) | 6.3 | `ba95ffe8bfb6370efb2cdcca927eaad4710c5413` | MIT |
| [FreeType](https://github.com/freetype/freetype) | 2.13.3 | `42608f77f20749dd6ddc9e0536788eaad70ea4b5` | FTL or GPLv2 |

In this folder:

```
git clone --depth 1 --branch 6.3        https://github.com/mikke89/RmlUi.git     rmlui-src
git clone --depth 1 --branch VER-2-13-3 https://github.com/freetype/freetype.git freetype-src
build-deps.cmd
build-rmlui.cmd
```

`build-rmlui.cmd` first applies `patches\rmlui-6.3-skinz.patch`, which adds what the skins need from CSS: border styles, tiled backgrounds, elliptical corner radii, `aspect-ratio`, `::before` and `::after`, and colour emoji.
