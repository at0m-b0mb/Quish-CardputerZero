# Quish UI notes

How Quish looks and why. Read this before changing a screen. The code that carries it out is
`src/view/quish_tokens.h` (themes), `src/view/theme.*` (fonts, palette) and `src/view/quish_ui.cpp` (screens).

## The bar

Clean and easy the way the best phone apps are: one thing to read per screen, nothing that has to be
explained twice, and every key where the hand expects it. It must look made by a person with taste,
not generated. Concretely:

- **One message per screen.** The verdict screen answers "where does this go, and should I?" Everything
  else (findings, raw text) is one key away, never crowded in.
- **Hierarchy by size and weight, not by boxes.** A big grade, a clear domain, one sentence of advice.
  Secondary text is lighter, not smaller-and-boxed.
- **Calm surfaces.** Content sits on cards with a 6 px radius on a slightly darker ground. No drop shadows,
  no gradients. One shape on a screen is allowed to be special (the hallmark); everything else stays quiet.
- **Consistent rhythm.** 8 px outer margin, 4 px steps inside. Every screen uses the same margins, the same
  title position and the same key bar, so nothing has to be re-learned.
- **Keys shown as keys.** The bar at the foot draws each key as a small cap. At most five, fewest first.

### What makes a UI look AI-generated, and is not allowed here
- Emoji or icons standing in for words.
- A grid of identical cards with no hierarchy.
- A hint under every control. Explain only what is not obvious.
- Generic names ("Dashboard", "Settings"). Quish's words are Scan, Verdict, Why, Raw, Check a link, About.
- Neon-hacker green on black, startup gradients, glassmorphism everywhere, everything rounded to pills.

## The design language: the print shop and the assay office

Quish needs a look of its own, not a phone settings list with a new colour. It takes one from the two trades
its job sits between:

- **The print shop.** A QR code is a printed thing: a sticker, a poster, a meter plate. Quish proofs a print
  the way a printer checks a sheet, so its marks are a printer's marks.
- **The assay office.** An assayer tests whether metal is what it claims to be and strikes the result into it
  as a hallmark. Quish tests whether a code is what it claims to be, and strikes a grade.

Every ornament below comes from one of these trades, and **every one carries information or structure**.
None is decoration on its own. That is what keeps it from looking generated: a person chose each mark
because of what the app does, and you could explain any of them to a printer or a jeweller.

| Motif | Where | What it is | What it carries |
| --- | --- | --- | --- |
| **Crop marks** | scan screen | four pairs of printer's trim marks standing just off the corners of the reading square, and a hairline centre cross | where to put the code; while the camera wakes they breathe |
| **The hallmark** | verdict, online result | the grade struck into a chamfered cartouche (corners cut at 45 degrees, 10 px) with a hairline inner border, like an assay punch | the grade, the verdict word, the score rail (the assay scale) |
| **The stamp** | the hallmark's arrival | one press: from 112% and clear to 100% and solid in 180 ms, eased out | that a decision was just made; it is the only motion on a result |
| **The ticket stub** | foot of the verdict | the full address on a stub torn from the screen: a card with a perforated top edge (a dot every 4 px) and a half-round notch at each end | the whole URL, with where it lands underlined |
| **Ledger rules** | every screen title | the title stands on a double rule: 2 px, a 2 px gap, then 1 px, in the accent | where the screen starts; the rule is the frame, never a box |
| **Numbered entries** | Why list, Found list | each row numbered in the margin, like a ledger's entries | "the third one" is something you can say out loud |
| **Keys as keys** | the key bar | each cap has a heavier bottom edge (2 px) so it reads as a key seen from the front, like the Cardputer's own | which key does what |

Rules for the motifs:
- **At most two motifs on one screen.** The verdict has the hallmark and the stub; the scan screen has only
  the crop marks. A screen that wants a third is doing too much.
- **The accent draws marks, it never fills.** Gold is for rules, crop marks, ticks and labels. Large gold
  areas read as decoration.
- **Only the stamp moves.** Plus the two waiting states (crop marks breathing, the bead sweeping), which say
  "working". Nothing slides, bounces or fades for its own sake.
- **Shapes stay simple.** Cards are plain rounded rectangles; the hallmark is the one cut shape. No pills,
  no blobs, no glass on anything but the bars over the live picture.

### Type in this language
- **Struck things are serif:** the grade letter, screen titles, the wordmark. They are the marks.
- **Read things are sans:** sentences, advice, labels, keys.
- **Quoted things are mono:** anything the code itself said (domains, the URL, raw text), and numbers that
  are measurements (scores, points, HTTP status). Mono says "this is exactly what was there".
- **Labels are small caps with 1 px tracking**, in the accent: "YOUR PHONE GOES TO", "THE ROUTE".

## Themes

Four themes, cycled with **L** and remembered. Each is a complete set of colour roles, declared in one place
(`QS_THEMES` in `quish_tokens.h`) and checked by `tests/theme_test.c` against WCAG AA for every text pairing.
A theme is not allowed in until that test passes.

| Theme | Ground | Accent | Mood |
| --- | --- | --- | --- |
| **Paper** (default) | warm white `#F3F1EC`, white cards | brass and gold | a good notebook |
| **Noir** | true black `#000000`, graphite cards | champagne gold | night; nothing in it may read as blue |
| **Verdigris** | deep patina green | polished brass | old instrument, calm |
| **Rosewood** | warm cream | oxblood and rose gold | the playful one |

Roles every theme fills: `paper` (ground), `card`, `rule` (hairlines), `ink`, `ink2` (secondary), `ink3`
(hints), `accent` (small text and labels in the accent), `shine` (wordless marks only: the sight corners,
the selection tick), `ok`/`warn`/`bad` (grades) with a `tint` each, `glass` (bars over the camera),
`invert_bg`/`invert_fg` (the domain box).

### Colour means one thing each
- **Accent/gold marks what to read.** It never means good.
- **Grades:** A and B in verdigris green (fewer findings, *not* "safe"), C in brass, D and F in oxblood. The
  word "safe" never appears.
- The camera picture is shown in full colour; nothing is drawn over the middle of it except the sight.

## Type

| Role | Face | Where |
| --- | --- | --- |
| Display | Source Serif 4 Semibold (one slot: `Fonts::grade`, `title`, `brand`) | the grade letter, screen titles, the wordmark |
| Text | Inter Regular / SemiBold | sentences, labels, keys |
| Code | JetBrains Mono | anything the QR code itself said: domains, raw text, the URL |

The display face is a single slot so a calligraphic face (an open-licence italic such as Cormorant Garamond
Italic) can replace it in `theme.cpp` without touching a screen. Only open-licence fonts ship; system fonts
of any vendor are never bundled.

## Screens

- **Scan.** The camera fills the screen. A glass bar at the top holds the wordmark and the camera state; crop
  marks and a centre cross show where to put the code; the key bar sits at the foot in glass. While the camera
  wakes (about 1.7 s) the crop marks breathe and a small glass label says so. With no camera, a single card
  says why and what to press instead.
- **Verdict.** Left, the **hallmark** on the grade's tint: the letter, the verdict word, and the **score rail**;
  it arrives with the stamp. Right, the lead ("Your phone goes to"), the domain in an inverted box, and one
  sentence of advice. At the foot, the **ticket stub** with the whole URL, the part that decides where it lands
  underlined.
- **Score rail** (the signature element). Five equal bands F, D, C, B, A from the engine's own floors. A solid
  mark where the score sits; when a ceiling held it down, a ghost mark where it would have been and a line
  between them. It is real data that only Quish has, not decoration.
- **Why.** Title on its ledger rule, the rail with letters beside it; below, a numbered list: ceilings first
  (in accent), then findings, each row with its points on the right and a selection tick on the left.
- **Online check.** Three screens. *Ask* says what will happen and what it costs, and nothing goes out until
  Enter. *Online* shows the stage and a sweeping gold bead while it runs, then a verdict laid out exactly like
  the offline one: the seal, with the rail's ghost mark at the offline score; "IT ENDS AT" and the final domain;
  the route in one line; and "was C 58" under the seal. *Found* lists the route (one line per hop, with its
  status) and every finding, worst first, ending with why online can only lower a grade.
- **Detail, Raw, Check a link, About.** A title, one card of content, the key bar. About carries the colophon.

## Camera

- The picture is the frame halved to 320x240 and the middle 170 rows, in colour (BT.601 full range).
- The viewfinder runs at the camera's rate (30 fps); decoding runs on its own thread and always takes the
  newest frame, so a slow decode never makes the picture lag.
- **O** turns the picture (upright, turned 180, mirrored, mirrored and turned); the choice is saved.

## Icon

`tools/make_icons.py`: a QR finder eye whose tail is a fish hook (a Q, a QR code and a phish at once), in
gold on a black tile with a gold rim, the same family as the P4wnP1 panel's icon. Drawn at 1024 and reduced.

## Licences: everything must stay sellable

Quish is MIT, and everything it ships has to allow commercial use and resale. Today: LVGL (MIT), quirc (ISC),
qrcodegen (MIT), TJpgDec inside LVGL (ChaN's licence, no restriction), the Gatekeeper engine (MIT, same author)
and three fonts under the SIL Open Font License 1.1 (Source Serif 4, Inter, JetBrains Mono). The OFL lets a font
ship inside software that is sold; it only forbids selling the font file by itself. The notices are listed in
`assets/fonts/LICENSE.txt` and installed with the package.

Rules for anything new:
- Allowed: MIT, BSD, ISC, Apache-2.0, zlib, OFL-1.1 (fonts). Keep each notice and add it to the list.
- Not allowed in the package: GPL/LGPL code compiled in, "non-commercial" or "personal use" fonts and art,
  and any vendor's system fonts (Apple's, Microsoft's) or brand marks.
- A new font comes only from its official open-licence source, with its OFL text beside it.

## Checks before a UI change is done
1. `make -C tests`: the contrast suite passes for every theme.
2. `QUISH_SHOTS=<dir> ./build/darwin-arm64/Debug/quish` and look at every screen in every theme.
3. On the device: the scan screen at full speed, keys typed on the real keyboard.
