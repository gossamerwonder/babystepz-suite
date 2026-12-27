# What was tried, and what it cost

The route to working per-baby palettes, including the approaches that failed.
Most of these were not stupid ideas that could have been skipped — they were
reasonable given what was known, and each one produced the fact that killed it.
A few, clearly marked, were avoidable and are recorded so they are not repeated.

This is the development record kept while Brightz was written, with names and
personal details removed. It mentions other working notes (`as-built.md`,
`clothing-findings.md`, `render-path.md` and so on) and test tools that are not
part of this repository. "Not yet seen in the game" was true on the date of the
entry it is in.

---

## Finding the palette

**Tried:** looking in `BabyzRez.dll`, where all the other art lives.
**Result:** its 165 `BMP` resources are textures — `HAIR3`, `COTTONWHITE`,
`DENIM` — and there is no `PALETTE` among them.

**Found instead:** `Babyz.exe` itself carries `BMP`/`PALETTE` (1630 bytes) and a
text fallback `OUT`/`PAL`. `CreatePetzPalette` @`0x47EE80` loads
`\Art\palette.bmp`, copies `0x400` bytes from offset `0x36` — a standard BMP
colour table — into `theirIdealBitmap.bmiColors` @`0x7BE940`.

Confirmed by editing that resource with ResHacker and watching every baby change
colour. That single test validated the entire chain before a line was written.

---

## Palette banking — measured and rejected

**Idea:** partition the 236 usable indices between babies, so each gets a slice.
Costs nothing at render time.

**Killed by measurement.** Instrumenting a real frame: one baby used 26–44
distinct indices, another 61–85, and the counts were still climbing as they
animated. Two like the second would take 170 of 236; Babyz allows fifteen babies.

Then settled permanently: the requirement is a **full 256 colours per baby**.
There is no baby count at which sharing one table works. Worth stating plainly in
case it looks tempting again — it is arithmetically impossible, not merely
tight.

A second reason it would have failed anyway: shading walks *along* the palette
ramp (`XRGBToRampIndex`, `ColorIndexTranslate`), so relocating a baby's colours
into a different index range breaks the shading maths, not just the hues.

---

## Three wrong maps of the render path

**Believed:** `Copy8BitToHiColorWithTransparency` @`0x478A24` is where indices
become screen colour. The static evidence was strong — it reads a 256-entry
index→colour LUT, and that LUT is referenced in only four functions binary-wide.

**Reality: it is never called.** A hook on it logged zero calls across whole
sessions. `theirIdealBitmap` goes to `CreateDIBSection`, so the 8-bit plane *is*
a DIB section and GDI resolves colour at blit time. `Copy8Bit` also indexes from
`[0x14]`, which is the port's **width** — it cannot be correct code for these
ports.

**Believed:** `[0x14]` was the port height.
**Reality:** width. Height is `[0x18]`. `UpdateScreenDrawPort` @`0x4172A0`
assigns all four fields outright, which settled it. *Avoidable:* the accessors
were exported and could have been read at any point.

**Believed:** drawing coordinates were buffer coordinates.
**Reality:** they are offset by a port **origin** at `[0x0C]`/`[0x10]` that moves
as the room scrolls. Two babies' pixels landed at exactly the same constant
offset from prediction, which is what a fixed origin looks like.

**The lesson that stuck:** a plausible static call graph is a hypothesis. After
the second wrong map, every subsequent claim about the engine came from a
measurement — a hook that logs, a field the engine's own accessor returns.

---

## Finding the present

**Tried:** inferring it from the static call graph, then from the order of blits
in a frame, then from `theirScreenDC`. All three wrong, one run each.

**Measured instead.** `VirtualQuery` and `GetObjectType` on the DCs, plus one
line per distinct port:

```
theirScreenDrawPort = 0x06FE9EA8  flag=1  bits=NULL  hbitmap=NULL
theirScreenDC: objType=3 (a real DC), hwnd=0x002D118C
```

The screen port has **no pixel buffer** because it *is* the window. And
`XCopyBits` selects `this->[0x9C]` as the blit's **source**, so `this` is the
source and the first parameter is the destination — the opposite of the
assumption every earlier attempt was built on. What had been logged as
"window → scene" was "scene → window": the present, all along.

---

## Ownership: four attempts

The hard part was never the palettes. It was deciding, per pixel, which baby
drew it.

**1. Diff the live scene across `BabySprite::Draw`.**
Snapshot the region, let her draw, claim what changed. Worked well enough to
prove the concept — but `Draw` covers more than the body, and the diff claims
anything that changes for any reason.

**2. Sentinel-fill the live scene.** *(it backfired)*
Fill the region with `0xFD`, draw, treat anything else as hers. Exact in
principle. But it overwrites the scene *before* drawing, and primitives that
**read** the destination — the line and polygon work — then read `0xFD`. Thin
coloured strokes appeared on the carpet immediately.

*Avoidable:* the destination-read hazard was flagged when it went in, but as a
theoretical risk rather than "the line primitives will hit this."

**3. Render a second time into a scratch port, over a sentinel.**
Clone the `XDrawPort`, point it at our own memory, render again purely to learn
the silhouette. Exact masks, real scene untouched — and it *worked*, visually.

Then the babies twitched. The renderer is not pure: it writes six fields of its
`XBallz` and calls `ZOrder` and `GetCartesianCoordinates`, neither const.
Restoring the six fields we could see left the engine inconsistent enough that
its own renderer raised on the next draw. **A second render cannot be made safe
from outside the engine.**

**4. Render once, into the clone, over a copy of the scene.** ← what ships
One render, so nothing is advanced twice. Seeded with a copy so destination
reads see real pixels. Compare against the seed to find what she drew.

---

## Overlap: the last real bug

Babies draw back to front and share one base palette, so where the front one
draws over the back one the two values frequently **coincide** — the comparison
sees no change, and the baby behind keeps her claim underneath the body in front
of her. Patches of one baby wearing another's palette.

**Tried:** a span fill — reclaim other-baby pixels enclosed by our own claims on
both sides. Much better, but it cannot reach a limb's outer edge, where there is
no claim of ours beyond it. Exactly where the remaining patches were.

**Fixed exactly:** seed the scratch with the real scene *except* where another
baby has already claimed a pixel this frame — those get `0xFD`. Nothing draws
that value, so any write registers whatever colour it is. Only the overlap is
seeded that way, so reads elsewhere still see real pixels.

---

## Ownership lifetime: a false choice

Clearing claims when the engine restored the background destroyed a neighbour's
claim wherever two babies overlapped. **Not** clearing left stale claims on
carpet a baby had walked away from, painted through her palette — blue carpet
through a red/blue swap is a brown stain.

Several attempts traded one for the other. The resolution was to stop clearing
at all: **stamp each claim with the frame it was made in** and honour it only
while current. Stale claims retire themselves and no baby's claim can be
destroyed by another's redraw.

The stamp is one byte, so it **wraps** — and a claim from exactly 255 frames
earlier reads as current. One spurious frame leaves a mark on the window that
survives until the engine next repaints that patch, which on static carpet is
close to never. Hence coloured strokes sitting in the middle of the floor. All
claims are now retired when the counter wraps.

---

## Painting: three timings

- **After each present** → a later present in the same frame redraws stock over
  it. Flicker, and one baby appearing to blank out another.
- **At the frame boundary** → the overlay goes up at the *start* of the next
  frame, whose own presents immediately cover it. Worse: almost entirely stock
  with occasional flashes.
- **Repaint the whole set after every present** ← what ships. Whatever the last
  present turns out to be, everything is correct once it has run.

A stats counter reported "no drops" throughout the first two, which was true and
useless: nothing was being dropped, it was being painted and then overwritten.
The counter measured the wrong thing.

---

## Two crashes, both ours

**Sizing a buffer as `rowBytes * height`.** The port reports `1792x1792` but its
buffer is smaller; the read ran off the end. `GetNumBytes` @`0x42A610` returns
the real size from `[this+0x20]`. *Avoidable:* the accessor was exported.

**Snapshotting a ballz object by size.** Saving `0xD910` bytes was justified for
a *baby's* ballz object — the renderer writes at `+0xD90C` — but
`BabySprite::Draw` calls `ScriptSprite::Draw` at `+0x2D`, and a nested sprite's
object is not that large. Fixed by saving only the six fields actually written,
and by `VirtualQuery`ing the object first. *Avoidable:* the six offsets were
already known from disassembly; a blanket copy was laziness about using them.

Both were survivable because every hook is SEH-guarded and the engine's own work
always happens first. After the first crash, hooks were made structurally unable
to take the game down — they disable themselves instead.

---

## Photographs

**Expected:** a parallel implementation of the whole overlay for the photo path.

**Actually:** `Snapshot` and `SnapshotPortrait` both render through
`DisplayBallzFrame` — the hook already in place — and then call
`MakePictureFromBuffer`, which **bakes** `theirIdealBitmap`'s colour table into
the picture. The palette is decided at capture, once, for the whole image. A
photo is of one baby, so giving the picture her table is the entire fix.

---

## The palette swap GDI undid

Photographs came out in the stock palette anyway, and looked like the hook was
never firing. It was firing. The swap was being cancelled, precisely, by GDI.

The first implementation swapped `bmiColors` *around* `MakePictureFromBuffer`.
But that call creates its own destination port first:

```
XInitPort -> InitPlatformPort -> CreateDIBSection(dc, &theirIdealBitmap)
XCopyBits(this -> new port)    -> SelectObject + StretchBlt
memcpy(picture + 0x28, bmiColors, 0x400)
```

so the swap reached `CreateDIBSection` and the destination DIB section was
created carrying the baby's colour table while the source port still carried the
stock one. A GDI blit between two 8-bit DIB sections whose colour tables
disagree does not copy indices — it **colour-matches**, mapping each source
index to whichever destination index comes nearest the colour that source index
meant. Making the destination look like the source is the whole job of that
translation, so it undid the swap exactly: every pixel came out re-indexed to
the entries in her palette that best reproduce the stock colours, her table went
in on top, and the photo showed the stock palette. A perfect round trip.

Measured rather than argued, two 8bpp DIB sections and a 1:1 `StretchBlt`:

```
src[0]=100 -> dst[0]=85     tables disagree on 100: remapped
src[1]= 50 -> dst[1]=50     tables agree on 50: passed through
```

**The fix is ordering, not mechanism.** Let the engine build the picture with
`bmiColors` untouched — both DIB sections then carry the same table, and the
blit is an identity copy of the indices — and overwrite the picture's own baked
colour table afterwards.

*Cost:* the swap-before version was written, shipped and documented as done. The
symptom it produced is indistinguishable from the hook not running at all, which
is where the search started and where it wasted its time.

*Lesson:* an 8-bit DIB section carries a colour table, and GDI honours it. Two
buffers of palette indices are not interchangeable just because they are both
8bpp — writing a palette into one end of a GDI blit changes what comes out of
the other.

---

## The camera was never on the photo path at all

`Snapshot` and `SnapshotPortrait` are portraits of a single baby. The camera —
the thing that makes the photographs that go in the album — is a different route
entirely:

```
BabyPhotos::DoPhotoDialog -> GetPhotoRectAndList
                          -> XStage::DrawPicture
                               for each sprite: Draw   (vtable +0x84)
                               MakePictureFromBuffer
```

Vtable slot `+0x84` of a `BabySprite` is `BabySprite::Draw`, confirmed by
finding the slot that holds `0x5887A0` in the vtable whose `+0x91C` is
`GetMyAdoptedPetIndex` — the one `LoadLinezFileStuff` already dispatches
through. So a scene photograph goes through our own draw hook and leaves an
ownership plane behind, but never through the `!g_inBabyDraw` branch that
identifies a portrait. `g_snapshotOwner` stayed 0 and every camera photograph
fell straight through to the stock palette, correctly, by the code's own rules.

Identifying the baby from the plane instead was the fix. Two things it had to
get right, both of which would have failed silently:

- **the stamp.** Claims are read back after the engine has built the picture,
  and by then the frame stamp has usually ticked — the frame boundary is the
  first non-present blit after a present, and `MakePictureFromBuffer`'s own
  internal `XCopyBits` is exactly such a blit. Reading `g_frameId` at that point
  retires every claim the photograph is made of. The stamp is recorded with the
  port it was claimed into instead.
- **the row order.** Rather than reason about which way up two bottom-up DIB
  sections come out of a `StretchBlt`, both correspondences are tried against
  the source port and whichever is byte-exact is used. Neither matching means
  the picture is not understood, and it is left alone.

`XStage::DrawPicture` has a second branch, on a runtime flag at
`g_ShlGlobals+0x6A1`, that grabs `theirScreenDrawPort` through
`MakePictureFromRect`. That source is the window at display depth — true colour,
already carrying the overlay — so GDI quantises correct colours into the
destination table and the result is approximately right without help. Left
alone, and noted, because the technique it would need is the *opposite* one:
swap before the call, since there are no indices to protect.

---

## Per-baby art: no hook needed

**Expected:** hook the resource loader to resolve `\art\<baby>\hair3.bmp` to that baby's `.babypic`.

**Actually:** `XLoadFromFile` @`0x47DE64` already tries a **real file** before
the PE resources, gated by a byte at `g_ShlGlobals+0x18`, and `Petzfopen`
@`0x4F853F` treats a path without a drive letter as game-directory relative. So
per-baby art only has to exist at `art\<baby>\` with that flag set. The engine's
own path convention already carried the meaning we wanted.

---

## Claiming the room, and why it is not claimed at all

*Reasoned out rather than measured -- this one was caught before it was built,
which the rest of this document suggests is unusual. Recorded so it is not
un-caught later.*

A playscene carries its palette in its `.env` the way a garment carries one in
its `.clo`, and the obvious way to give the room its colours is to claim the
room's pixels: `XStage::CopyTilePort` @`0x4F5596` is the background restore, it
is handed the port and the rect outright, and claiming that rect is two lines.

It does not work, and the reason is a rule this project already owns. **A claim
is only honoured while its frame stamp is current** -- that is what made stale
claims retire themselves and what stopped a neighbour's redraw destroying one.
But the engine only restores **dirty** rects. On a still screen the room is not
re-copied, so its claim is never renewed, so it goes stale on the next frame
and the room flickers back to the stock palette. Every fix for that is a fix
for the frame stamp, and the frame stamp is load-bearing.

So the room is not claimed. It is what a pixel resolves through when **nobody**
claimed it, which is the definition of background, cannot go stale because it
is not a claim, and needs no hook of its own.

The cost is that the burden inverts: everything drawn over the room now has to
claim what it drew, including sprites with no palette at all, or they read as
room. That is why `XStage::Draw` is hooked for every non-baby sprite rather
than only for toys carrying a palette -- and it is also what keeps the button
bar and the cursor out of a recoloured room's colours.

## The sentinel fill, rehabilitated

**Abandoned once, and the reason was right but too broad.**

Filling a region with `0xFD` before a draw and treating everything else as
drawn is exact, and it went in early and came straight back out: primitives
that **read** the destination then read `0xFD`, and thin coloured strokes
appeared on the carpet immediately. That is recorded above, under "Ownership:
four attempts", as a hazard of the technique.

It is a hazard of *some* of the primitives. Nobody had asked which.

`XFillCircleEx` @`0x4A5B8B` does not draw a ball itself; it dispatches on
`crb+0x1C` through a jump table @`0x4A5F6A` with `selector = crb[0x1C] + 4`, to
one of five fills. Reading their inner loops settles it individually:

- `XFillNormalCircle` @`0x4A31EA` loads only from the **source**. Even the
  transparency test, `cmp eax,0xA`, is on the texture byte. The destination is
  stored to and never loaded.
- `XFillEmbossCircle` @`0x4A3620` does `[ecx] = dl` and then `dl = [ecx]` -- a
  read-modify-write of what is underneath, which is what embossing *is*.
- `XFillOutlineCircle` stores to `[eax]` @`0x4A3C92` and loads it again
  @`0x4A3D40`.
- `XDrawHackSpecular` is a highlight computed against the destination.

So the sentinel is safe under exactly one of them, and the engine says which is
coming before it runs. Keying the rect only when `crb[0x1C] == -1` makes a
ball's pixels **exact** -- edge included -- and retires the eroded ellipse for
those balls along with the comparison's blindness. Both were compromises for a
problem that only ever applied to the other four.

*Cost of the original over-generalisation:* the eroded disc, the span fill
before it, and every measurement of "how much does the comparison miss" -- which
came to 2,256 pixels a frame on one baby. All of it was work to paper over a
restriction that was never as wide as it looked.

*Lesson, and it is the same one as the three wrong maps:* "this technique is
unsafe here" is a claim about a specific function. Ask which function.

## The striped tee, and four wrong turns on the way to it

A baby wearing a red-and-blue striped shirt showed the stripes in **her** palette
instead of the stock one — navy where red should be, gold where blue should be —
but only in patches, and only on her arms. It took most of a session, and the
route matters more than the answer.

**It was never a ball.** The shirt has no sleeve ballz. Its `CLZ` lists 4 (belly),
10/11 (chest) and 94/95 (shoulder). The upper arm is a **line** from shoulder to
elbow, and a line with `col = -1` inherits an endpoint ball's colour *and*
texture. Dressing the shoulder dressed the whole upper arm; nothing hooked the
line pass; the line's pixels kept the elbow's `BZ_COVER_BODY` mark and went
through her palette. Full detail in `clothing-findings.md`.

### The four wrong turns, kept because each was a reasonable inference

**1. "Lines are body features, rarely over clothes."** Written into
`clothing-findings.md` early and never revisited. A line is how a *limb* is
drawn. This one claim made the correct suspect look irrelevant for weeks.

**2. `none=0` means lines are innocent.** The single most expensive error. A line
joins two ballz, so it lies *inside* their discs and keeps their marks. It never
lands on unmarked canvas. Every reading of the `NONE` bucket came back ~0 and was
taken as exoneration; it had been evidence *for* lines the whole time. The
lesson: when a mechanism predicts *stale* marks, measuring *missing* marks tests
nothing.

**3. "The other baby in the identical outfit is fine, so it is palette-specific."**
Leaned on repeatedly as a discriminating fact. It discriminated nothing: a baby
with no palette is never painted at all (the `anyRecolour` bail in
`capture_pending`), so she was mis-marked identically and it could not show.

**4. The colour offset, derived instead of read.** The record is `0x28` bytes and
the `.lnz` row has ten columns, so a dword per column looked certain. It is not:
`+0x0C` is the start thickness and the colour is at `+0x14`. The first fix read
`97` where `-1` was meant, inherited the wrong endpoint every time, and marked the
arm with the elbow — making it measurably worse (`117 BODY` 182 -> 280) before the
diagnostic shipped alongside it caught the mistake in one run.

### What actually worked

Reading **the baby's own `.lnz`** rather than reasoning about the engine, and
then reading **the engine** rather than reasoning about the file. Both halves
were necessary: the `.lnz` said the arm was a line, the disassembly said which
ball it inherits and where the field lives.

And: every fix shipped with the measurement that could disprove it. The wrong
offset was caught by its own `[line]` log line, not by another day of staring.

## Corrections this session forced

Recorded because a wrong note in a findings file is worse than no note — it stops
the next person looking.

| claim | where | truth |
|---|---|---|
| emboss/outline fills read the destination | `clothing-findings.md` | Disassembled mid-function. Real entries are `0x4A343F` / `0x4A39F1`; the emboss loop reads a *source texture* and skips `0xFD` source texels. |
| line/polygon passes run once per baby | `clothing-findings.md` | They run inside the per-ball loop with the ball index in `[ebp-0xd64]`. |
| unhooked line pixels show as `BZ_COVER_NONE` | `clothing-findings.md` | They keep the underlying ball's mark. |
| a test `.babypic` was a corrupted export | this session | It was a deliberate test palette. Do not diagnose a user's data as broken without asking. |
| paint-ball rects are untrusted | an early commit | `CalcBounds` writes a real rect into `PaintBallInfo+0x6C`. The keying guard stands on the fill mode, not the rect. |

---

## Staying out of PetzA's way: the camera

**In short:** PetzA and Brightz are meant to run together. An early Brightz
design for photographs would have changed the same spot in the game that PetzA
changes, and that would have broken PetzA's camera. So that design was thrown
away, and Brightz does the job in a different way, in a different place. None of
PetzA's code is used in it.

**The problem.** An add-on like these works by changing small places inside the
running game. Two add-ons can't both change the same place: the second one
overwrites the first, and one or both stop working. The obvious place for
Brightz to catch a photograph was the game's own function for taking one,
`XStage::DrawPicture`. PetzA already changes that function.

**How it was noticed.** The first design was built, but before it was trusted
the finished PetzA file that players install was checked for one thing: which
places in the game it changes. That is a list of locations, like knowing which parking spaces are
taken. It was used to keep away from them. Three functions turned out to be
changed at their very start, where Brightz would clash with PetzA:
`XStage::DrawPicture`, `BabyPhotos::GetUniquePhotoName` and
`ScriptSprite::InvalidateBallState`.

PetzA's public source code from 2019 was also read during the camera work, in
September 2026, to understand how PetzA's camera behaves and to keep the two add-ons
working together. The [comparison with PetzA](brightz-and-petza.md#photographs)
says so too.

**What Brightz does instead.** It leaves the game's photograph function alone. A
photograph is the only picture the game makes on the stage's own drawing
surface, so Brightz looks at where a picture is being made and knows from that
whether it is a photograph. It then colours the picture from its own records of
which baby or toy drew what.

**What came of it.** Brightz now has a safety check that runs whenever it is
built. It lists the places PetzA changes, and stops the build if Brightz would
change one of the same functions. It is there to keep PetzA working for people
who use both.

---

## The photo background that came out magenta

**In short:** Brightz saves photographs with a see-through background. The first
one taken with PetzA installed came out with a bright magenta background instead.
Brightz had been written for the game on its own, and had not allowed for PetzA
being there too. The mistake was in Brightz, and it was fixed in Brightz.

**What happened.** Before the game takes a photograph, it fills the empty space
with one background colour. Brightz has to know which colour that is, so that it
can make it see-through. In the game on its own it is a white, colour number 245
(`0xF5`), and that is what Brightz looked for. The first photograph came back as
a baby on a solid magenta card.

**Why.** With PetzA installed, the background is filled with a different colour,
number 253 (`0xFD`), which the game itself uses to mean "nothing here". PetzA has
a good reason: it saves see-through pictures too, and babies are drawn in white,
so white can't be used to mark the empty parts. Brightz was looking for a white
background that was not there.

**The fix.** Brightz now accepts either colour as background, so photographs come
out right with PetzA or without it. It also saves white underneath the
see-through part, so a program that can't show see-through pictures shows a white
background and not a magenta one. The PNG always has a see-through background,
whatever PetzA is set to.

**What kept it from being worse.** Brightz only treats a dot as background if it
joins up with the edge of the picture. Babies have plenty of that same white in
them, and none of it was turned into holes.

**The lesson.** Testing against the game alone is not enough. What matters is the
game as people play it, with their other add-ons installed.

---

## The flash, and a claim that outlived its stamp

**Symptom:** babies occasionally blink to their stock colours for a frame.
Rare enough to look like an intermittent glitch, which is the worst kind, and
it survived every earlier fix to the paint timing (`## Painting: three
timings`).

**Found by** the flash counter that shipped with those fixes, which was built
for exactly this and finally had something to say. Over 2,400 presents:

```
[odd]   discarded owner 3: 10x10 box, only 35 px at (62,146) -- a
        stroke, not a body
[flash] owner 3 was painted last frame and not this one. claim=no box
        box=stale
```

interleaved, dozens of times, and `box=stale` in every single case. One baby
accounted for 25 of the 27 blinks.

**The cause:** a claim lasted exactly one frame -- stamped during her draw,
honoured at that frame's present, gone -- but **her pixels outlive her claim**.
The engine keeps one scene buffer, and when it presents a rect it blits
whatever is in it, whether or not it redrew her this frame. So a frame in
which the engine redrew only a ten-pixel patch of that baby presented all of him
from the scene buffer, that patch was the only current claim he had, it was
below the "a stroke, not a body" floor, and the whole of him went up stock.

The one-frame rule was not arbitrary -- it is what stopped a claim persisting
on carpet a baby had walked away from (`## Ownership lifetime: a false
choice`). But that was decided **before the value plane existed**. A claim's
real validity condition is that the pixel still holds what the claimer wrote,
which the value plane records per pixel and which needs no stamp at all. The
stamp had become a proxy for a test that was now being done properly
elsewhere, and the proxy was the thing costing frames.

**Fixed by** holding a claim while its pixel is untouched rather than retiring
it at the frame boundary.

**First attempt, and it was half-right:** bound the hold by a frame count that
depended on whether the engine had drawn her this frame -- 90 frames if not,
4 if so, on the reasoning that a frame she was drawn in might be a frame she
moved in. It cut one baby's blinks from 22 in 1,800 presents to 2 in 1,200,
which was enough to prove the diagnosis and not enough to call it fixed. What
was wrong with it: **"drawn" is not "moved"**. A baby who stands still and
blinks her eyes is drawn every frame, so she got the four-frame bound, and any
part of her the engine had not touched in four frames went stock.

**What the second attempt used instead:** the rect the engine draws her in,
compared with the rect it drew her in last time. Movement is the *only* thing
that can produce the stain -- she walks away, the room is restored over where
she was, in the very index she wrote there -- and in a frame she moves, the
engine redraws the whole of her at the new place, so dropping every older
claim costs nothing and closes the case completely. A baby who has not moved
keeps everything.

So the artifact the one-frame rule existed to prevent is now impossible rather
than merely bounded, and nothing is thrown away to achieve it.

**The same test had to go everywhere at once**, and finding all four sites was
most of the work:

| site | what it decides | what went wrong if it were missed |
|---|---|---|
| the box scan in `capture_pending` | which pixels give her a bounding box | no box, no paint |
| the mask loop in `capture_pending` | which pixels get painted | a hole in her |
| `paint_scene_band` | which pixels are the ROOM | the room painted over her |
| the overlap sentinel in the ballz render | which pixels another baby owns | the baby behind showing through the one in front, where their colours agree |

The last of those is the subtle one and it only bites with two babies: the
sentinel seeds `0xFD` where another baby owns a pixel, so that any write there
registers. With held claims the baby behind may have been drawn several frames
ago, and testing "claimed this frame" would stop seeding those pixels -- the
front baby's claim would fall back to the comparison, which cannot see a pixel
drawn in the colour already there, and the baby behind would keep a claim on
pixels the baby in front just drew.

`_NoClaimHold` puts the one-frame rule back without a rebuild, and the stats
line counts pixels painted from a held claim, so the change can be measured
rather than believed.

### Two more the same run turned up

**A slot handed on inherits the last occupant's pixels.** `retire_capture`
threw away a slot's capture box when the slot changed hands, and that was
enough while a claim expired with its frame. Held claims made it a bug: the
log shows `White Pillow.toy` claiming a slot five times in three minutes as
the engine destroys and rebuilds its sprite, and the new occupant would have
painted the old one's silhouette in its own palette where the old one used to
be. It now clears that owner's stamps out of the planes as well -- a pass over
a few hundred KB, a handful of times a minute.

**A room change invalidates everything, and only said so about toys.**
`scene_clear` released the toy and playscene slots and left every baby's
claims standing, into a room being rebuilt from nothing. That is where
`discarded owner 1: 153x121 box, only 11 px` came from -- eleven
coincidences scattered across the new room, all that survived of where she
had been in the old one.

**And the floor that threw both of them away was measuring the wrong thing.**
"A stroke, not a body" rejected a claim for being SMALL, and the two shapes
sat side by side in the log:

```
owner 3:  10x10 box,   only 35 px    35%    a real partial redraw
owner 1:  153x121 box, only 11 px    0.06%  residue
```

Discarding the first is a baby who blinks; keeping the second is a baby
smeared across a room. A real redraw is DENSE inside its own box however small
that box is, and residue rattles around a large one, so the floor now asks
about sparseness: keep a claim big enough to be a body, or dense enough to be
a piece of one, and drop it only when it is neither.

---

## The flash that was never a claim

After the claim-lifetime work the blink counter read one blink for one baby and the
flashing was still there, plainly, every few seconds. Four more mechanisms
were proposed and three of them measured ZERO, which is the system working:
each shipped with the counter that could disprove it, and each did.

| proposed | counter | verdict |
|---|---|---|
| the eroded disc claiming furniture | `0 px` refused | wrong |
| the keyed mask over-claiming | `15,900 px` refused | real, and not the cause |
| held claims accumulating | `3,140 px` held in hundreds of presents | wrong |
| a room change wiping her claims | three flashes within 25ms of `scene_clear` | real, and mine |

**The instrument was lying, and that is why it took so long.** Two faults, both
in the diagnostics rather than the renderer:

```c
painted += flush_pending(&g_pending[i]);
g_paintedThisFrame[i] = 1;          /* regardless of the result */
```

`flush_pending` returns 0 when there is no screen DC, when the overlay surface
cannot be made, or when the read-back blit fails. All three mean she is stock
for that frame, and all three were recorded as a successful paint -- so the
detector was blind to the one failure it most needed to see. And the `[stats]`
line printed every 600 presents, which a twenty-second test run never reaches:
**every session in the log had zero of them**. Hours of asking for numbers that
could not be produced.

With the instrument honest, the answer arrived in one run and was none of the
above:

```
[stats] 600 presents with babies: 600 captured, 1213 painted; blinked frames: none
PAINTS THAT DID NOT LAND: (none)
```

Every present captured her, every paint landed, no frame went by unpainted --
and she was visibly flashing. So it was never in the claim, the capture or the
paint. **Her pixels were written to the window twice per present**: the engine
blits the scene, her in stock colours, and the overlay blits ours over it
immediately after. Between the two the window holds her stock pixels, and
whenever the display reads the window in that gap, that is what it shows.
Fifty times a second at no fixed phase against the refresh.

Two changes, measured at 50-75% and the remainder:

1. **read nothing back off the window.** The capture fills every pixel of the
   box, so it goes up in one blit. Read-modify-write against a window is not
   dependable under desktop composition and made the result depend on what was
   on screen at that instant.
2. **clip the engine out of the boxes we paint.** It draws everything else, we
   draw those, and no pixel of her is written twice.

### And the requirement that created

A box painted whole is authoritative for its whole rectangle, so it has to be
COMPLETE. The right question came before the bug could show itself -- what about a baby with no palette in clothes that have one, and the reverse?
Those two were already right, because a pixel resolves through the palette
plane before the owner. **Two babies standing together were not**: a box that
wrote the stock colour for the other baby's pixels would undo her, and whoever
came earlier in the owner order would lose her colours wherever the other's box
reached her.

So every pixel of a box resolves through whoever owns it. None of that mattered
while the paint touched only its own owner's pixels; making the box
authoritative is what created the requirement.

### What to take from it

**A diagnostic that cannot fail is not a diagnostic.** Three hypotheses died
honestly and fast because each shipped with a counter. The one that wasted the time was the one place with no counter at all -- a paint that silently
reported success -- and the symptom sat in the gap between what the code
measured and what the screen did.

**"Consistent flashing" and "blinked frames: none" cannot both be true.** When
an instrument contradicts the person looking at the screen, fix the instrument
first. It took four builds to act on that.

## The bottle that vanished at her mouth (2026-12-13)

A baby drinking from a bottle she held lost the bottle partway through the
drink: it was there, then her face was painted over it. Holding and drinking
had worked with Brightz before, so it was possible; the question was what
had changed.

**A held toy is never drawn through `XStage::Draw`.** Her own render draws
it: `HandleOutlineDraw` -> `DrawStacked` -> the toy's `ScriptSprite::Draw` ->
a nested `DisplayBallzFrame` into her clone. Every layer Brightz composites
comes from a sprite the stage draws, so the toy had no layer of its own. Its
pixels sat in her clone, her layer took them as hers, and her own fill values
painted her body over them wherever the bottle lay across her.

**The fix gives a held toy a layer of its own.** Inside her render, a nested
ballz render of a sprite that is not a baby is bracketed. Whatever it changed
in her clone goes to a layer of the toy's own, in its own palette, and is
dropped at her next render. Two stacked passes merge into the one layer.
After her render, a pixel stays the toy's only where it still holds what the
toy wrote. Her capture refuses those pixels, her outline does not ring them,
and the toy's layer goes above hers.

The toy's sprite is `BallState - 0x387C`, read out of `ScriptSprite::Draw`'s
own bytes at `0x4DC017`/`0x4DC023` (checked at startup, refused if they
differ), plus the `+0x3718` back-pointer. `_NoHeldLayer` turns it off.

- **Tests:** layerstest 505/0 (part 12).

- **Confirmed in game:** the same day, the held bottle shows for the whole
  drink. The bottle's position against her hands was a separate Babystepz
  bug (it aimed at the wrong balls), fixed in Babystepz.

### What to take from it

**Brightz owns the screen.** Anything the game draws inside a baby's own
render (a held toy, a marker, a probe's pixels) needs a layer of its own, or
her layer paints over it. The stage's list of sprites is not the list of
things on screen.

## Babies at half speed (2026-12-14, Brightz 1.2.6)

A player on 1.2.5 saw their babies move at a frame a second or less, with
sound and cursor normal. A second player reported the same. Nothing in Brightz
measured time, so the first thing added was a frame timer: every hook, every
call back into the engine and the log itself, each holding only its own time,
summed every 5 seconds (`[timer]`, on while logging is on).

Unless it says otherwise, a figure is ms of every second. From the third row down they are from the development machine with 4 dressed babies, which held ~31.8
frames a second throughout, so the saving shows as time given back.

| what it was | the fix | effect |
|---|---|---|
| two diagnostics never stopped, and each line reopened `BrightzLog.txt` (7 ms a line for that player, unmeasurable here) | budgets; one open per run | ~60% of that player's frame |
| every line compared over her whole rect | its own box, from the engine's own arithmetic | a line 20 -> 3.4 us, 21 -> 30 frames a second here |
| `VirtualQuery` on every memory check, 120,000 a second; its cost grows with the size of the block asked about | "yes" answers remembered for one baby render | checks ~305 -> 32-44 |
| the scan outside her rect read the whole clone a byte at a time | 32 key bytes at once | 1.2 ms -> 90 us a render |
| `XStage::Draw`'s compare divided once per nested layer per pixel | each layer's row and column once per draw | 58 -> 21 |

The last three took Brightz from 781 to ~295 here (24.8 to 9.3 ms a frame). The second player then ran it: better but not fixed, 18.5 frames a second with one baby,
Brightz ~39 ms a frame. Their log named costs that do not show here at all.
The carry was 83 there and under 1 here, because it walked the full width of
every layer with the sprite's owner. The `[uncaptured]` diagnostic stops after
12 finds, so in a room with nothing to find it ran on every composite. Those
went, the remaining pixel loops went to 16 pixels at a time, and the next
build was reported working by the same player. No log came back from that run,
so there is no frame rate for it here.

**Same picture, checked three ways.** Each new loop was compared with the old
one on random data off-line; three deliberate breaks were all caught. In the
game, one render or draw in 64 runs the scan, the grow and the compare the old
way as well, and one line in 64 is still bracketed over her whole rect; any
difference logs `!!!`. In a longer run of the released toy, 230 renders
and 482 stage draws (11.5 million pixels) were checked and none differed. The
carry, the filmstrips, the composite's layer pass and the dirty-rect clears
have the off-line proof only, and no switch.

Still there if more speed is ever needed: the seed and scan of the whole
clone, the per-fill overhead, and memory checks made outside a render.

### What to take from it

**One machine cannot find another machine's slow parts.** The same loop
cost 5-15 times as much a call for the second player, and not evenly. The log from the
slow machine picked every one of the last fixes.

**A diagnostic that waits to find something can run forever.** Budget it by
how often it looks, not only by how often it finds.

## A baby at the top edge flashes out of palette (2026-12-15)

On 1.2.6 a baby at the top edge of the screen flashed out of her palette a few times. The log had the reason, four times in eleven seconds:

```
[composite] BAILED: rect_geometry refused -16,-116..1536,869 on a 1792x1216 port
```

That rect lies inside the port. It was refused for its size: 1552x985 is
1,528,720 px, and `rect_geometry` refused anything over `MAX_DIFF_PX`
(1,048,576). That limit protects the callers that copy a rect into a fixed
buffer of that many bytes. The composite has no such buffer, its overlay grows
to the rect, but it asked the same function. When the composite cannot build a
rect the engine's own blit takes it, so the whole rect went up in the game's
colours until something redrew it. The room has no palette, so only the baby showed it.

It needs a big window and a big redraw. The engine can present one rect that
covers several changes, and a baby at the top edge (her rect started 110 px
above the window) with something moving lower down makes a tall one. The limit
has been in the composite since it was written (2026-09-14); the speed
work did not cause it.

**The fix.** `port_geometry` answers where a rect is in the port and whether it
fits there, at any size. `rect_geometry` is that plus the limit, for the
callers with a fixed buffer. The composite asks the first.

**What it costs.** Timed off-line with the release build's settings: presents
under the limit take the same time and give the same bytes as before. One over
it takes 1-2 ms, about 5 ms the first time, while the overlay grows. The
`[uncaptured]` diagnostic skips them.

**Checked.** The host rig had never run a present. Part 13 runs the real
`hook_XCopyBits` on the rects from the log: the old code failed 8 checks, the
new one none. In the first run of the fix (15 seconds, 32 frames a second)
one present was over the limit, 1,620,736 px, and the composite built it; none
of the 979 went to the engine.

The exit line now counts presents over the limit, and counts apart the
fallbacks whose rect was wholly off the port, where there is nothing to see.

### What to take from it

**A limit belongs to the buffer it protects.** In a helper everybody calls, it
reaches callers that never had the buffer.

**The log had been saying so.** The line was there in an earlier session, and its text guessed at a reason that was not the one.

## The speckles on the big tree (2026-12-15)

In the Family Room: yellow dots all over a dark green tree, and purple ones where
it stands in front of a hippo.

**Which pixels.** The tree's layer is made by the filmstrip hook, which knows
exactly what a blit wrote. Behind that is `XStage::Draw`'s comparison of before
and after, which cannot see a pixel drawn in the index already underneath. So a
speckle should be a pixel where the tree's index and the room's are the same.
The tree's art and the room's background were read out of their files and laid
over each other with the tree at 427,-186: the 1,399 screenshot pixels that
predicts are the speckles, dot for dot. Index 11 is dark green in the tree's
palette and yellow in the game's.

They were missing only where the fire, the hippo and the record player redraw.
That was the clue to the cause: there the tree is drawn through a small clip
rect.

**Why the exact layer was not there.** The hook measured a blit in its clip rect
as handed over, and refused one that ran off the port. The port reaches 128 px
above the window and the tree stood 186 above it. The log had been counting:
`23141 draws, 16977 got a layer, ... 6008 geometry`.

Most of those 6,008 were the caption bar. It is drawn as tiles 32 wide, each
handed a rect the width of the bar, so every tile right of the middle "ran off
the port" while standing on it. That does not show in a room with no palette,
because the bar's colours are the game's own.

**The fix.** `film_rect()` works the rect out as the engine's blit does
(0x4ABC89): where the art goes, cut to the size of the frame, to the clip rect,
to the port.

**What it costs.** The first version was slower. The tiles were measured in
32x40 and not 1024x40, which looked as if it would pay for capturing the rest,
and did not: the caption bar went from 0.7 ms to 1.1. Two things pay for it:

- A filmstrip is blitted twice, not three times. The picture is one of the two
  backgrounds (render-path.md), and its opposite is the other.
- The compare walked the nested layers of a row for every pixel they cover, 11
  a pixel in the log, and more with every tile a layer. The row's map now
  says which pixels are kept, 16 at a time, and only the rest are walked.

| a full draw and its present, ms | before | after |
|---|---|---|
| caption bar, 48 tiles | 0.83 | 0.51 |
| the tree on the port | 4.13 | 3.17 |
| the tree through a small dirty rect | 0.22 | 0.19 |
| an 80x80 toy | 0.056 | 0.048 |
| the tree off the top (was not captured) | 2.78 | 2.90 |

Off-line, the release build's settings, best of 10 runs each, with a stand-in for
the engine's blit. The game's own `[timer]` lines are the real answer.

**Checked.** Rig part 16 runs the real stage, filmstrip and present hooks on the
tree where the screenshot has it: 24 checks failed on the old code, none on the
new. It also puts random stacks of layers to the old test and to the map, every
pixel, and the 1-in-64 proof in the game still does.

### What to take from it

**A count nobody asks about is a bug report.** A quarter of that session's
filmstrips were "refused: geometry", and the log said so.

**The argument's name is not what it is.** `srcRect` is where the art goes and
`dstRect` is the clip rect. The hook believed the names.

**Time the fix, not the idea.** The saving that was going to pay for this did
not, and the first comparison that said "no difference" had timed the same
source twice.

## The teddy that speckled over a baby (2026-12-15)

After the tree, a teddy in front of a baby's face: white flecks in the teddy where it lies over
her hair.

**It is the tree again, in two more places.** The flecks are `F2F1F0`. That is
index 12 in that baby's palette, her hair, and index 12 is what the teddy draws in
most (905 px of its 4,069). A 12 drawn over a 12 changes nothing, and three
pieces of code asked what had changed:

- a toy a baby **holds** was whatever changed in her clone across its render
- and stayed the toy's while the clone still held the value it wrote, so where
  she drew over it in the same index, it kept the pixel
- a toy **nobody holds** was whatever its stage draw changed in the scene

The last is worse than speckles. A toy drawn again over itself changes nothing
at all: the log has `Teddy Bear.toy 0 px in a 81x102 box`.

It was there before the tree's fix, which did not touch it.

**The fix.** The space under the toy is blanked to the key and the engine draws
once (render-path.md, "A toy made of balls"). The toy's pixels are left blank in
her clone until her render ends, which answers the second question the same way.

**A fourth place was hiding behind the third.** The compare leaves a pixel to a
baby while the scene still holds the index she wrote there. With the teddy known
exactly, that rule handed the same pixels straight back to her. And the flag
that says a baby drew inside this draw is set by any ballz render, the teddy's
own included, so it could not be used to tell the two apart.

| a draw, ms | before | after |
|---|---|---|
| a loose teddy | 0.030 | 0.035 |
| a held teddy, both passes | 0.032 | 0.045 |
| the caption bar, the tree, an 80x80 toy | | the same |

Off-line, as for the tree. The first version asked one more question of every
changed pixel in the compare and cost 4% on every big sprite, teddies or not. It
took two runs to see: the first build of the bench happened to hide it. The
answer is now put into the saved scene beforehand, for these toys only, and the
loop is what it was.

**Checked.** Rig part 17: 19 checks failed on the old code, none on the new.
Its stand-ins note who drew every pixel last, and every check is against that.

**Confirmed in the game** the same day. The log's first count for the teddy: 3,939 px in 3 renders, 2,626 of them
in the colour already there. `XStage::Draw` cost 76 us a call, against 75 the
session before.

### What to take from it

**"It changed" is not "it drew it".** Anything still found by comparison has
this bug, wherever two things share an index. What is left of it: a stage
sprite that is neither a filmstrip nor balls.

**Fix the question, not the sprite.** The tree's fix was right and looked
complete, and the same question was being asked in three other places.

## One photograph, one file (2026-12-16)

The aim: a photograph saved as one true-colour PNG, with no BMP beside it. It came with the new Baby Book window, which reads a PNG where
the game's own book reads only a BMP.

**Not writing the BMP is the easy half.** What took the reading was everything
that counted on it being there.

- **A Baby Book counts BMPs.** The next number is the first with no
  `<baby> - N.bmp`. Take the BMP away and every photograph is number 1, written
  over the last. The rig runs the game's own function and shows it do that.
- **A frame reads a BMP.** It keeps its BMP and loses the PNG. Leaving out our
  PNG was not enough: Babystepz writes one beside a frame's BMP as well.
- **The game's writer writes a BMP whatever the name says.** With nobody behind
  its call, a photograph we could not write would have been a BMP called `.png`.

**And one that was there already.** A photograph was known by its handle and its
size. The dialog frees a picture and makes the next, so the handle comes back,
and "Include Background in Photos" makes one that no hook of ours sees. Two
photographs of one size, the second with the box ticked, and the second could
have been saved as the first. Nobody reported it. It is known by its contents
now.

**Checked.** Rig part 18 runs the game's own code for a book, several babyz, a
frame, the names and the saving, with real files, once with the game's writer
behind `SavePhoto` and once with a stand-in that does what Babystepz's source
does. 102 checks; 53 ways of breaking it, and every one is caught. One got away
at first: several babyz from one picture could have had the engine's file
written under our PNG, and nothing looked.

## The doll that scrambled in a baby's hand (2026-12-18)

The Fashion Doll comes out rainbow speckled while one baby holds it, and looks right the rest of the time.

**The doll was in the wrong palette, whole.** In the log the frame she held is a
22x72 layer of 1,003 px, the size and count of one of the doll's frames,
belonging to the Rubber Star Ball. The ball has no palette, so the doll went
through the stock table. The Dollhouse's palette is median-cut to its art, so
almost none of its colours are where the stock table has them.

**Why the ball.** A toy a baby holds is drawn by her ball loop:
`HandleOutlineDraw` calls the toy's own draw through its table, never through
`XStage::Draw`. A toy made of balls is named on the way, through
`ScriptSprite::Draw`; that is how the teddy and the Witch Doll got theirs. A toy
made of pictures was named by nothing, and its filmstrip blits took the owner of
the last stage draw. Nothing puts that back when a stage draw ends, and a baby's
own stage draw does not set it. The ball was the last thing the stage drew before that baby. "Only this baby" was the order the stage drew things in: before
another baby, a held stock toy could as easily have come out in some other
toy's colours.

**The fix.** `HandleOutlineDraw` is hooked. While it draws a sprite, the owner is
that sprite's, decided the way its own stage draw decides it, and afterwards
what was there goes back.

**Checked.** Rig part 20 runs the game's own `HandleOutlineDraw` over a stand-in
doll that blits a 22x72 frame through the filmstrip hook: 11 checks. The same
draw without the hook takes the ball's palette, as the game did. No mutant run.

**Not covered.** A picture toy drawn in her hand by anything other than her
ball loop. Babystepz draws the bottle a second time, after her ball set; the
bottle is made of balls, so that is the teddy's path, not this one.

## The new baby with no outline (2026-12-19)

A newly adopted baby had no black outline.

**Cause.** `hook_LoadLinezFileStuff` asks the game's registry who is loading. A
baby being adopted is not in it yet, and such a baby was given no owner slot.
The silhouette outline is drawn only for a baby who has one. After a restart she
is in the registry and has her outline, which is why it had not been seen.

**The fix.** She gets a slot, with the game's palette. Rig part 11f.

## Gaps in the outline, and another colour for it (2026-12-21)

Two new LNZ sections: `[Exclude Black Outline]`, a list of ball numbers the black outline is not drawn around, and `[Global Outline Override]`, a colour number in whatever
palette is installed.

**Where.** Both go in where the outline is made, the last step of `capture_layers`:
clothed-baby.

**Choices that were not in the request.** A line has no outline only when both of its
ends are excluded, and a polygon only when all four corners are. Where another ball
is drawn over an excluded one, that ball's edge is outlined. Colour 253 is refused:
it is the transparency key.

**Checked.** Rig part 22 draws a stand-in baby in a garment and compares every pixel
with a separate record of what drew it: 1,085 checks in all, and 18 ways of breaking
the new code, every one caught. Four of its ballz have a pink outline of their own:
covered at her edge, by black or by the colour given, and showing only on a ball
that is excluded. The first run failed 5 checks in 22b; that was the
test, which had not switched on the stand-in adoption list. Not yet seen in the game.

## A baby partly off the left or the top of the screen loses pieces (2026-12-23)

A baby at the left edge of Brookside Kitchen: a bug that came only when a baby was partly on and partly off the screen. In the picture the wall shows between her chin and
her dress, with her black outline drawn round the gap.

**Why.** `cloth_fill_end` works out a disc for every ball fill, three times: for her
silhouette, for the rescue of a fill that cannot be keyed, and to count what a paint
ball withheld. All three ran only for a circle whose left and top were not negative
(`f->l0 >= 0 && f->t0 >= 0 && ry >= 0`). That test is from 2026-09-11, when a drawing
coordinate was taken for a place in the buffer. It is not: the stage port is wider
and taller than the window (1792x1216 round a 1536x869 window, in the top-edge log above),
the window's corner is (0,0), and a ball left of it or above it has a negative rect.
So such a ball got no disc. An ordinary fill does not need one, since September
its pixels are her footprint (baby-silhouette-mask).
A fill that reads what is under it (emboss, specular, a ball's own outline, a
rotated texture) has only its disc: without it every pixel it drew is thrown away
as overhang, and the outline pass then rings the hole.

The right and bottom edges never had it: nothing is negative there.

**The fix.** The three tests are gone. The arithmetic was right for a negative circle
except for its rounding: C rounds a negative division up, so the two ends of a row
come from `floor_half`.

**Checked.** Rig part 22e draws 22c's baby 17 px further left and 10 px higher, so
her body's ball begins at -3,-2: 1,123 checks in all. With the old test put back
(mutant `disc-only-on-screen`) a fill that reads what is under it has 526 px of her
wrong, and an ordinary fill none. Not yet seen in the game.

**Not measured in the game.** That the gap in the screenshot is this was read off
the picture and the code, not counted in the log: the `[silhouette]` line's budget is
spent in the first second of a session.

## A toy sitting on the High Chair: white above the chair, and behind it (2026-12-23)

The Pink Rag Doll on the High Chair in Brookside Kitchen was partly white, and was drawn behind the chair. In the picture the doll's head, above the chair's back, is in the kitchen's colours; her
hand, dress and boots are right; and the chair's back and tray are drawn over her.

**Why, both at once.** A toy on a high chair is not on the stage: the session's
stage list has no Pink Rag Doll once she sits there. The chair draws her, and draws
her last. `Sprite_HighChair_X1::Draw` (0x62E41D), read from the exe: its own picture
(`AlpoSprite::Draw`, 0x62E488); the babies it holds (0x62E532); its tray
(`DrawExtraHackedStacked`, 0x62E556) when no baby drew; then everything else it
holds (0x62E5B6), each through `XSprite::DrawStacked`. The test between the two
loops is the sprite's "is a baby" slot: true for `BabySprite`, false for
`Sprite_Doll`. So in the game the doll is in front of the whole chair.

The doll is made of balls (`Sprite_Doll` is a `ToySprite3D`), so her draw is a ballz
render inside the chair's stage draw. `loose_render` took any such render for the
stage sprite's own: it marked what the render drew only where it met the CHAIR's
rect, and the chair's compare put those pixels in the chair's own layer. That layer
is the first the chair opens, under its pictures, and a pixel one of its pictures
covers stays the picture's. Three results:

- where the doll lies over the chair's art, the chair is painted: behind the chair;
- where she is inside the chair's rect but off its art, she is in the chair's layer,
  in the chair's palette. Both files are stock, which is the only reason her hand,
  dress and boots were the right colours;
- where she is outside the chair's rect, her head, she has no layer, and the
  composite paints what no layer covers through the room's table.

**The fix.** A ballz render inside a stage draw whose sprite is not the one the stage
is drawing is a guest (`guest_render`). It gets a layer of its own: its own sprite
as source, its own rect, its own file's palette (`toy_owner_for`, as a toy a baby
holds), opened when it draws, so it sits over what the host drew before it and under
what the host draws after it. Its pixels are found as a loose toy's are, by blanking
the space under it to the key. `_NoGuestLayer` switches it off. A render inside
another ballz render is left as it was (rig 17q).

**Checked.** Rig part 17t: a toy drawn by another's stage draw, hanging out of that
one's rect at the top and the right. 1,133 checks in all. Taking the guest's bracket
out (mutant `guest-is-its-hosts`) puts 839 px of it wrong, 525 of them past the
host's rect; three more mutants, all caught. Not yet seen in the game.

**Not measured in the game.** The order is read from the exe's code and the cause
from Brightz's; the log of that session has no line about the doll on the chair,
which is what the new `[guest]` line is for.

**The same question, not answered.** A toy made of a PICTURE sitting on a chair (a
bottle, a Fashion Doll) draws through `DrawFilmstripImage`, which gives it a layer
of its own in the right place, but in the palette of the stage draw around it: the
chair's. Wrong only if the two files' palettes differ. Read from the code, not seen.

**Found on the way, not touched.** Six mutants in `tools/layerstest_mutants.py`
(`pal-*`) name code that is no longer in `brightz.c`, and report BADMUTANT.

## A photograph: the Dollhouse and the Train Set's table in the game's colours (2026-12-23)

In a photograph taken in a modern playroom, the saved PNG has the house and the table wrong and the baby, the doll and the cars in front of them right.

**Measured.** The log of that picture: "570x498 from 10 layer(s) of 8 sprite(s):
21405 px covered, 95549 px drawn by something with no layer (stock)". No refusal
was counted in those seconds: every filmstrip drawn got a layer, and so did every
stage draw but the bars. So the house and the table had layers and lost them.

**Why.** A stage draw releases what its palette had under its rect
(`layers_drop_owner`), and is kept from taking another sprite's layers by the
top-level sprite each layer carries. On screen that is the stack sprite. The camera
draws its sprites itself (`photo_sprite_call`) and gave them none, so in a
photograph nothing was kept from anything: the doll, drawn after the house and from
the same file, released the house's layers, and the cars the table's. What no layer
covers goes into a photograph through the game's table.

It needs two sprites from one file, one over the other, and a file with a palette
of its own. The Dollhouse and the Train Set have had theirs only lately.

**The fix.** Each sprite the camera draws is its own top-level sprite for the length
of its draw, and its layers carry it.

**Checked.** Rig 17u photographs two toys from one file, one over the other. With
the sprite's top taken out again, 868 px of the one underneath have no layer.

**The dialog's speckles on her head are not this.** The dialog shows the game's
256-colour picture; the log says 447 colours were asked of it and 212 "fitted to the
nearest". The house and table in the game's colours were most of those. With them
right there are fewer, but a scene of several palettes can still pass 256, and then
only the PNG holds them all. Not looked at further.

## Train cars and a doll in another toy's colours (2026-12-23)

In the same room: the cars behind the red engine were in
the game's colours; the engine and the table, from the same file, were right.

**Measured.** The layer lists of that run, by owner. "Drum.toy" holds a 66x62 box for a while and then boxes of 30x22, 33x16 and 63x47, which are the Train Set's
sizes. "Rubber Star Ball.toy" holds 36x36 and then 37x61 and 56x58,
which are the Dollhouse dolls'. Neither toy has a palette, so each slot holds the
game's table.

**Why.** A toy's palette slot is found by its sprite's address (`toy_owner_for`).
The drum was put away and its sprite freed; the cars taken out next were built at
that address, and answered to the drum's slot. The same for a doll and the ball.
`scene_clear` says this of a room change and empties the slots; inside one room
nothing did. Sprites that land on a fresh address take their file's palette by
name, which is why the engine was right.

**The fix.** A slot found by address is checked against the file the sprite says it
is from, the field the slot was made from. Another file, or none: the slot keeps its
file and lets go of the address, and the sprite takes its own file's palette.
`_NoSlotFileCheck` switches it off; the log counts each one (`[palette] sprite ...
answered to owner ...`).

**Checked.** Rig 17v. Part 23's stand-in toys had no file name while their slots
named one, which a real slot cannot; they have their names now. 1,142 checks in all,
and seven mutants of the two fixes and the guest layer, all caught. Not yet seen in the game.

**Not measured.** That the speckled patch by the seated baby's shoulder is the doll
at the ball's old address is read from the sizes in the log, not from a position:
the layer list does not print where a layer is.

**Found on the way, not touched.** A baby's slot is found by her sprite's address
too (`owner_for_sprite`). Nothing seen wrong with it.

## A toy in the open toy chest in the chest's colours (2026-12-24)

The Dollhouse in the open Hippo chest was speckled blue, yellow and green. New at the time: the Dollhouse could not go in a chest until its caseable byte was set, and its put-away picture is now in its own palette.

**Why.** The chest draws the toys in it inside its own stage draw
(`Sprite_Case::Draw` 0x683CB6: for each toy in [case+0x4538], its put-away picture
through `ToySprite::DrawAwayFrameTo`, the Filmstrip at toy+0x4524; then the chest's
own front over them). Everything in a stage draw takes that sprite's palette, and
Hippo.chest has none, so the Dollhouse's picture went through the game's table. The
closet fix looks a picture up in a cabinet's cells and a closet's records; a chest
keeps its toys in neither.

**The fix.** The same lookup, in the holder's own record (`held_film_owner`, asked
first in `film_foreign_owner`): a picture that is the put-away picture (+0x4524) or
the own picture (+0x44B4) of a toy the drawing sprite holds takes that toy's
palette. Two records are read: the chest's list, where the sprite is a chest by its
Draw, and the host's list every AlpoSprite has (Host at +0x3B50, the sprites at
Host+0x110, Host+0x114 of them, which is what `Host::GetHostList` reads). No new
hook. `_NoHeldPicture` switches it off; the log has a `[palette] sprite ... draws
the put-away picture of a toy it holds` line for the first twelve and a count.

**"Any container", read from the game, not run.** The basket, the presents and the
crib take what they hold from `GetHostList` and draw it with `DrawStacked`, as the
High Chair does; `Sprite_Cabn`, the only other caller of `DrawAwayFrameTo`, takes
its toys from the same list. So the host's list covers them. A toy made of balls in
any of them already has a layer of its own (`guest_render`). This also answers the
open case from the rag doll: a picture toy sitting on the High Chair.

**Left alone.** A baby, as the sprite drawing and as the thing held. A toy inside a
container inside a container (one level is read). A closet's records, which have no
sprite and keep their own path.

**Checked.** Rig 23j: a chest with one toy in its own list drawn by its put-away
picture, and one in the host's list drawing itself; each in its own palette, the
chest's front in the chest's; a picture of nothing it holds stays the chest's. Five
mutants, all caught. 1,147 checks. Not yet seen
in the game: the chest, the wide chest, a photo with the chest open, the basket and
the presents are all still to look at.

## A baby at the top of the room, all of her in the game's colours (2026-12-24)

A baby right under the top bar, on a build that has the edge fix of the day before.

**Measured**, from the log of that session:

- ten of ten `[dirty]` rects over a baby end exactly on the port's last row
  (1029+187, 1001+215, 1018+198 ... all 1216; the buffer is bottom-up, so that is
  the top): what the engine restored was cut by the port, so her rect went past it;
- `[uncaptured] 13820 px the engine drew that NO layer covers, inside 24,5..143,182
  of a 197x185 present`, and a dozen like it: a whole baby with no layer;
- no layer of that baby's in any list until the room changed, while the other two babies had theirs.

**Why.** The port runs 128 px past the window on each side. A baby's rect that goes
further was refused whole by `rect_geometry` in `ballzframe_body`: no layer, so the
engine's pixels went up through the room's table. For a baby with a palette of her
own that is all of her in the wrong colours. A toy's rect was already cut to the
port (`stagedraw_body`); a baby's was taken as given. The edge fix's rig case (22e)
said in so many words that the engine's rect always lies inside the port. It does
not.

**The fix.** Her rect is cut to the port (`port_clip`) and everything of ours
measures in the cut rect; the engine is still handed its own. `_NoBabyPortClip`
switches it off. The log says `[edge] a baby's rect ... runs off the port` for the
first six and counts the rest.

**Checked.** Rig 22f: 22e's render with her rect not cut, past the port's top left
corner and past its bottom right one. Without the fix 1,703 px of her are wrong.
1,175 checks. Not yet seen in the game.

**Not measured.** Her rect itself: nothing in the log prints it, it is read from the
dirty rects and from the code. That the green of her dress is her own colours through the game's table is a reading of the picture.
