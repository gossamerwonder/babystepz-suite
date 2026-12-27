# Brightz, Babystepz and the work that came before them

Babyz is a game from 1999. The fact that we're still finding ways to expand what it can do nearly thirty years later is a testament to the creativity and ingenuity of this community.

In releasing my source code, I wanted to document where these projects came from, what influenced their development, which existing work they incorporate, and how some of the more interesting problems were solved.

I've tried to make the first part accessible to everyone. The [technical appendix](#technical-appendix) links to the source files for anyone who wants to follow along.

## Acknowledgments

**Nicholas Sherlock** created [PetzA](https://github.com/thenickdude/PetzA) and pioneered many of the techniques that have allowed us to extend Petz and Babyz.

**Prism Mirror Lens** continued and substantially expanded [PetzA](https://github.com/mnemoli/PetzA), including developing Petz Palettes for Petz 4. That feature was the inspiration for Brightz.

**Nena** developed [BabyzPalettes](https://fyrefly.org/twinkle/babyzpalettes.html), bringing individual palettes to Babyz through her own project. She also designed the BabyzPalettes formats that Brightz and Babystepz can read. We chose to coordinate to make our mods compatible. You can [download BabyzPalettes from her site](https://fyrefly.org/twinkle/downloads.html).

I'm grateful for all three contributions. They've influenced what I've wanted to accomplish with my own projects.

## 1. Brightz and Petz Palettes

I wanted to bring the possibilities of Prism's Petz Palettes to Babyz. Giving individual babyz their own colours opens up an enormous number of creative possibilities for hexers. I also wanted that flexibility for clothing, toys, playscenes and eventually photographs.

### Why individual palettes are difficult

Babyz was designed around a single palette of 256 colours. For each pixel, the game stores a number between 0 and 255. That number tells the game which colour to look up in its palette.

Imagine two babyz sitting beside each other. Both use colour number 42 for their hair. You want one to have dark brown hair and the other to have strawberry blonde hair.

Ordinarily, changing colour 42 changes both of them, along with anything else in the room that uses that colour.

To give them separate palettes, the game needs to know **which baby each pixel belongs to** so it can look up colour 42 in the correct palette.

Petz Palettes and Brightz both address this underlying problem.

### How the two approaches differ

Petz Palettes draws a pet onto a temporary surface and uses that information to maintain a separate record of which pixels belong to that pet. It then uses that record when looking up the colours of the finished image.

Early in Brightz's development, I explored using the equivalent colour-conversion step in Babyz. The function I expected Babyz to use for that purpose wasn't being called during normal gameplay.

That discovery changed the direction of the project.

Brightz eventually developed into a rendering system that captures individual drawing layers and assembles a full-colour image itself. This also made it possible to distinguish between different garments worn by the same baby, individual toys and the playscene behind them.

I've preserved a [development record of those experiments](what-was-tried.md), including the approaches that failed, why they failed and what I learned from them.

### A comparison of the implementations

| Feature | PetzA Babyz 1.3.0 | PetzA Petz 3.11.0 | Brightz 1.5.1 |
|---|---|---|---|
| Programming language | Delphi | Delphi | C |
| Per-creature palettes | No | Petz 4 | Babyz |
| Rendering approach | Original game rendering for palettes | Temporary surfaces and palette masks | Captured layers and custom compositing |
| Individual garment palettes | No equivalent found | No equivalent found | Yes |
| Individual toy palettes | No equivalent found | No equivalent found | Yes |
| Playscene palettes | No equivalent found | No equivalent found | Yes |
| Photographs | Indexed colour | Indexed colour | Full-colour PNG with transparency |

The idea of individual palettes came from Petz Palettes. Brightz's rendering implementation was developed for Babyz and reflects the particular challenges of that engine.

## 2. Other areas of overlap with PetzA

### Loading modifications through toy files

PetzA established the approach of using a file that the game loads as a toy to introduce additional functionality into the running game. Brightz, Babystepz and Skinz all follow that precedent.

### Textured irises

PetzA introduced textured irises to Babyz before Brightz supported them. Brightz added support in December 2026, by which point I had access to PetzA's source through my work on Babystepz.

Both implementations use the game's existing information about the eye and iris, and both ask the game for the relevant texture information. Brightz integrates this into its existing drawing system and checks whether another mod has already taken responsibility for drawing the iris. If PetzA has done so, Brightz leaves that work to PetzA.

PetzA deserves credit for demonstrating what was possible here.

### Photographs

PetzA has long supported additional photograph formats. In September 2026, I consulted the [older 2019 PetzA source](https://github.com/thenickdude/PetzA) and examined the behaviour of the installed mod to understand how its camera functionality interacted with Babyz.

I wanted to preserve compatibility with players' existing installations. Brightz ultimately needed to assemble photographs from its own rendering layers to preserve the individual palettes of everything in the picture. Its photograph writer produces full-colour PNGs, including transparency.

## 3. Brightz and BabyzPalettes

Brightz and [BabyzPalettes](https://fyrefly.org/twinkle/babyzpalettes.html) are separate projects with an overlapping goal.

Brightz's original per-baby format uses a `.babypic` file that can contain both palette information and additional artwork.

After BabyzPalettes became available, I wanted people using either mod to be able to share their creations. If someone puts a paletted baby up for adoption, another player should ideally be able to adopt that baby and see the intended colours without having to convert or edit anything.

Nena created the BabyzPalettes formats, and the credit for them is hers. Brightz supports the following BabyzPalettes conventions.

- The `[Palette]` section in a baby's LNZ.
- Named palette bitmaps in `Resource\Palettes`.
- Palette references embedded in clothing and toy resources.
- Additional file conventions used by earlier BabyzPalettes content.

The `[Palette]` section and the `Resource\Palettes` folder also have an earlier precedent in PetzA's Petz Palettes.

### Running both mods together

Nena and I chose to coordinate on compatibility between our projects. **BabyzPalettes V3 and Brightz 1.5.1 can be installed together.** BabyzPalettes is available from [Nena's downloads page](https://fyrefly.org/twinkle/downloads.html). The source also contains compatibility handling for earlier versions.

## 4. Why the suite includes compatibility safeguards

Babyz has no built-in system for coordinating multiple extensions that change the same parts of its engine.

Several mods work by temporarily redirecting functions in the running game. Programmers call these changes *hooks*. If two mods independently redirect the same function, each may make assumptions about what was there originally. Depending on the implementation and loading order, this can cause unexpected behaviour, graphical problems or crashes.

I was particularly concerned about the possibility of a crash while the game was saving a player's babyz. That risk is why I included safeguards for several known conflicts.

These safeguards can prevent a redundant or incompatible modification from running during a particular game session. They leave the installed files in place.

| Situation | Behaviour |
|---|---|
| An earlier, incompatible version of BabyzPalettes is installed | Brightz attempts to undo conflicting drawing changes in memory and informs the player. |
| A compatible version of BabyzPalettes is installed | Brightz checks that the two mods aren't competing to draw the same objects and leaves the compatible build running. |
| Standalone PetzA is installed alongside Babystepz's integrated PetzA functionality | By default, Babystepz skips loading standalone PetzA when it encounters the file. This is configurable. |
| An older standalone component has since been incorporated into Babystepz | Babystepz can prevent the redundant component from loading twice. |

Wherever practical, I'd prefer to work with other developers to resolve incompatibilities, as Nena and I have done.

## 5. Babystepz and PetzA

**Babystepz intentionally incorporates a C++ port and adaptation of PetzA's Babyz functionality.**

[PetzA's licence](https://github.com/mnemoli/PetzA/blob/babyz/License.md) allows its software to be used, modified and redistributed.

I wanted players to retain familiar features while allowing those features to work alongside the new behaviour, development, settings and interface systems in Babystepz.

The integrated functionality includes brain sliders, profiles, game speed controls, camera settings and photograph naming, navigation and playscene functionality, diaper and walking settings, support for additional babyz and various fixes.

The port deliberately preserves familiar menu arrangements, terminology, window layouts and settings. It also reuses [PetzA's profile artwork](https://github.com/mnemoli/PetzA/tree/babyz/proficons). The released mod includes PetzA's help file, which is omitted from this source repository.

The original work and credit belong to PetzA's creators. I maintain the C++ adaptation and its integration with Babystepz.

Players who prefer standalone PetzA can set `petza_override=0` in `petzaport.ini` and restart the game.

## 6. Development and the use of AI

I used Claude extensively as a programming assistant during the development of these projects. That includes help with understanding the game's behaviour, exploring possible implementations, writing code, debugging, testing and documenting the results.

I was responsible for the direction of the projects, their requirements, the decisions about how features should behave and the decision to release them. I take responsibility for the code I distribute.

One reason I'm making the source available is to let people examine the implementation directly, including the ways it interacts with other community projects.

If you identify a specific piece of code or material that you believe requires additional attribution, I welcome a reference to the relevant files so I can investigate it properly.

## 7. A note about the published source

This repository is a publication copy of the released projects. The original development repositories contain additional working notes, experiments, diagnostic tools, comments and development history. Much of that material has been omitted from this publication.

I've included selected technical explanations and development records where they help explain how the projects work or how particular decisions were reached.

The comparison below describes observable differences and similarities between the available implementations. It cannot establish everything a developer or programming assistant may have encountered during development.

My hope is that making this work available will help other people understand the game, build their own tools and continue expanding what is possible in Babyz.

## Technical appendix

### A. Scope

I compared the main Delphi unit in [PetzA Babyz 1.3.0](https://github.com/mnemoli/PetzA/blob/BABYZ-1.3.0/source/petzaunit.pas) and [PetzA Petz 3.11.0](https://github.com/mnemoli/PetzA/blob/3.11.0/source/petzaunit.pas) with the published Brightz 1.5.1 source. The Brightz links below point to the source files in this repository. The BabyzPalettes comparison covers its published formats and the compatibility logic in this suite. It doesn't compare BabyzPalettes source code.

### B. How each one hooks the game

PetzA uses helpers such as `patchthiscall` to intercept a function and `retargetcall` to redirect a particular call. Brightz's `install_jmp` writes a five-byte jump. Its `make_trampoline` preserves displaced instructions so that execution can continue in the original function. In this context, `stolen` is the number of bytes displaced by a hook.

### C. Comparing address literals

For a reproducible comparison, I counted distinct hexadecimal values from `0x400000` up to but excluding `0x900000`, including comments. I matched `\$[0-9A-Fa-f]+` in Pascal and `0x[0-9A-Fa-f]+` in C and converted each match to a number before comparing. This counts potential addresses, including any unrelated constants in that range.

| Published files | Distinct values | Values also in Brightz |
|---|---:|---:|
| Brightz `brightz.c`, `brightz_addrs.h` and `bzpng.c` combined | 122 | — |
| Babyz 1.3.0 `petzaunit.pas` | 123 | 5 |
| Petz 3.11.0 `petzaunit.pas` | 212 | 1 |
| [Petz 4 palette installation block](https://github.com/mnemoli/PetzA/blob/3.11.0/source/petzaunit.pas#L3080-L3125) within the preceding file | 20 | 0 |

Both Pascal files and Brightz contain the camera call address `0x503C03`. The Babyz unit and Brightz also share `0x4F66FB` (defined in Brightz's header), `0x48B33A`, `0x4A5B8B` and `0x48F3C6` (iris drawing).

Different executables naturally have different addresses. A shared value can identify a common game function, and a header definition alone doesn't establish that a hook is installed. These counts help locate code to inspect. They cannot establish authorship.

### D. Per-creature palettes

#### PetzA 3.11.0 on Petz 4

In [the Petz 4 drawing code](https://github.com/mnemoli/PetzA/blob/3.11.0/source/petzaunit.pas#L2475-L2596), `mydisplayballzframe` creates a small drawing surface for each pet, fills it with transparent index 253 and lets the engine draw the pet. It copies visible pixels to the room and records the pet's palette number in a corresponding mask. `mydrawfilmstrip` uses the default palette for filmstrips. `mydrawsprites` adjusts the stage surface so the game uses its colour conversion path. The replacement copy routine, `Copy8BitCustom`, uses the mask to select the palette for each pixel.

#### Brightz on Babyz

My first plan was to record an owner byte for each pixel and read it in `Copy8BitToHiColorWithTransparency` at `0x478A24`. As described in [What was tried](what-was-tried.md), that function logged no calls during whole sessions. In the path I observed, Windows resolved the colours when copying the 8-bit picture to the window.

I tried comparing the scene before and after drawing, filling the scene with a marker, drawing a second time into a temporary surface and drawing once into a copy of the scene. The marker interfered with drawing operations that read the pixels underneath. Drawing twice made the babyz twitch because drawing itself changed their state.

The published implementation records layers during drawing, including a bottom layer for the room. See [`capture_layers`](../brightz/src/brightz.c#L3971) for separating clothing and [`composite_frame`](../brightz/src/brightz.c#L9576) for assembling the 32-bit frame. Palette sources include `.babypic`, `.clo`, `.toy` and `.env` files and named BMPs.

### E. The camera

PetzA intercepts `XStage::DrawPicture` and `GetUniquePhotoName` and redirects the `WriteDIB` call at `0x503C03` to its own writer.

Brightz recognises a photograph by its destination surface, [composes the photograph from layers](../brightz/src/brightz.c#L10684) and writes a true-colour PNG with alpha through [bzpng.c](../brightz/src/bzpng.c). It [reads the call at 0x503C03](../brightz/src/brightz.c#L11185) to identify the active writer. During development I also checked the installed PetzA file for conflicting changes. The diagnostic tool used for that check is outside this publication.

### F. Textured irises

Both implementations select the iris ball using offsets `0xAC4`, `0xAC8` and `0xACC`, use the point data at `BallFrameEx + 0x67C` and call `XBallz::SetBallTextureInfo` at `0x48B33A`.

[PetzA's earlier implementation](https://github.com/mnemoli/PetzA/blob/BABYZ-1.3.0/source/petzaunit.pas#L414-L462) remembers the eye and redirects two calls to `mydrawiris`. Brightz uses its existing drawing hooks. [`iris_find`](../brightz/src/brightz.c#L6231) checks that the call at `0x48F3C6` still points to the game's original function. If another mod has redirected it, Brightz steps aside. Otherwise [`iris_fill`](../brightz/src/brightz.c#L7182) applies the texture for the fill and restores the drawing state afterwards.

### G. Licence and attribution

The [Babyz licence](https://github.com/mnemoli/PetzA/blob/BABYZ-1.3.0/License.md) and [Petz licence](https://github.com/mnemoli/PetzA/blob/3.11.0/License.md) carry Nicholas Sherlock's 2019 copyright and grant permission to use, copy, modify and distribute the software. The [PetzA port](../babystepz/petzaport/) contains the suite's adaptation and reused profile images.

### H. BabyzPalettes compatibility

The formats described here were created by Nena for [BabyzPalettes](https://fyrefly.org/twinkle/downloads.html), apart from the `[Palette]` section and the `Resource\Palettes` folder, which PetzA's Petz Palettes used first. [Nena's guide](https://fyrefly.org/twinkle/babyzpalettes.html) describes how creators can assign palettes. Brightz reads a baby's [LNZ palette directive](../brightz/src/brightz.c#L11495) and gives a palette in the corresponding `.babypic` priority when both are present. For toys, [`toy_named_palette`](../brightz/src/brightz.c#L1032) checks a separate `.palette.txt` file, an embedded `TXT/PALETTE` resource and an older trailer marked `BabyzPalettes-Toy-v1`, in that order. [Babystepz's palette reader](../babystepz/src/splatpal.cpp) also recognises that trailer.

### I. Conflict prevention

- [`babyzpalettes_off`](../brightz/src/brightz.c#L12515) checks for BabyzPalettes during startup and can check again when the first baby loads to account for different load orders.
- [`bp_beside_brightz`](../brightz/src/brightz.c#L12422) recognises builds designed to coexist. [`bp_meet`](../brightz/src/brightz.c#L12482) also checks whether conflicting drawing changes are active before deciding to leave a build alone.
- [`bp_take_out`](../brightz/src/brightz.c#L12320) can inspect changes without writing. When resolving a conflict, it attempts to restore the affected instructions in the running game. The player receives a warning if Brightz takes this action, including when the restoration is incomplete.
- [`petzaoff_install`](../babystepz/petzaport/src/petzaoff.cpp#L106) installs a filter in the game's toy loader. It can skip standalone PetzA when the override is enabled and skip older components Babystepz replaces. This only applies to files the game encounters after the filter starts. It cannot undo an earlier load.
