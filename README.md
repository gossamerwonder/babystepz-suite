# babystepz-suite

The source code of three fan-made add-ons for the original **Babyz** (1999, Windows). Each one builds to a single `.toy` file that the game loads by itself. None of them changes `Babyz.exe`.

| Folder | Add-on | Version | What it does |
|---|---|---|---|
| [`babystepz/`](babystepz) | Babystepz | 2.0.1 | Babyz learn from what they do, make friends and enemies, grow from infants into toddlers who walk, and feed themselves. PetzA's Babyz features are built in, with a new baby bar, Baby Book and Planner. |
| [`brightz/`](brightz) | Brightz | 1.5.1 | Gives each baby, garment, toy and playscene its own 256 colours, and saves photographs as full-colour PNG files. |
| [`skinz/`](skinz) | Skinz | 1.0.0 | Carries Babystepz's skins to the game's menus, dialogs and windows. It needs Babystepz. |

This is the code of the released versions with the development comments taken out. Some log messages and comments in the settings file are worded more shortly than in the released files. The skins and the updated toyz that come with the downloads are not here.

## Credits

- **Nick Sherlock** created [PetzA](https://github.com/thenickdude/PetzA), the add-on for Petz and Babyz that all of this follows.
- **Prism Mirror Lens** continues PetzA, with large improvements and extensions, and made the Petz Palettes feature that inspired Brightz. Prism's repository: <https://github.com/mnemoli/PetzA>
- **Nena** makes [BabyzPalettes](https://fyrefly.org/twinkle/downloads.html), which brings individual palettes to Babyz in her own way. The BabyzPalettes formats that Brightz and Babystepz read are hers, including the way clothing and toy files name their palettes. The `[Palette]` section and the `Resource\Palettes` folder were used earlier by PetzA's Petz Palettes. We chose to coordinate, so that both mods can be installed together and babyz, clothes and toyz made for BabyzPalettes also work in Brightz.

Babystepz contains a rebuild in C++ of the PetzA features that apply to Babyz, and uses PetzA's profile pictures. Brightz is separate code. [Brightz and PetzA](docs/brightz-and-petza.md) compares the two in detail, and [What was tried](docs/what-was-tried.md) is the record of how Brightz got to work, dead ends included.

Skinz is built on [RmlUi](https://github.com/mikke89/RmlUi) and [FreeType](https://freetype.org).

## Building

You need Windows, Visual Studio with the C++ x86 tools, and PowerShell. The results are 32-bit.

**Brightz**

```powershell
cd brightz
.\build.ps1
```

`tools\clopal.py` puts a palette into a garment, toy or playscene file, or takes one out.

**Skinz**: build RmlUi and FreeType first, as [`skinz/third_party/README.md`](skinz/third_party/README.md) says.

```powershell
cd skinz
.\build.ps1
```

**Babystepz** also needs Python 3, your own copy of Babyz (the walking animation is made from its files while building) and the headers and x86 static loader of Microsoft's WebView2 SDK.

```powershell
cd babystepz
.\build.ps1 -GameDir "C:\Games\Babyz" -WebView2Dir "C:\sdk\webview2"
```

PetzA's help file is not included. To have the Help buttons of the PetzA windows work in your own build, put it at `babystepz\petzaport\data\PetzAHelp.chm` before building.

## Licence

The code here is under the [Zero-Clause BSD licence](LICENSE), the same terms as PetzA: anyone may use, copy, change and share it for any purpose.

Two things come from other projects and keep their own terms:

- The pictures in `babystepz/petzaport/data` are PetzA's, copyright Nicholas Sherlock, under [PetzA's licence](https://github.com/mnemoli/PetzA).
- `skinz/third_party/patches/rmlui-6.3-skinz.patch` changes RmlUi, and is under [RmlUi's MIT licence](https://github.com/mikke89/RmlUi).

## Not official

These are unofficial, fan-made add-ons, not affiliated with or endorsed by the makers of Babyz. No game files are included.
