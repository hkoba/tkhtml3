# Roadmap: modern CSS/HTML within tkhtml3's constraints

Planned 2026-07, after the Acid2/Bootstrap-2 effort. The question this
roadmap answers: **which post-2010 CSS/HTML conveniences (flexbox,
grid, custom properties, ...) can tkhtml3 adopt without a GPU, without
continuous computation, and without giving up its compactness?**

Agreed direction: make **static Bootstrap 5 rendering the next
"acid test"** — B5 is built from flexbox + custom properties + rem +
media queries, so targeting it automatically covers what hand-written
modern CSS needs too. `calc()` and friends are in scope in a
restricted, staged form (one-shot static arithmetic).

## Ground rules

In scope: anything computed **once** at parse/style/layout time with
plain integer arithmetic, and anything painted with the existing
X/Tk primitives. Out of scope: per-frame work (animation,
transitions), per-pixel work on every paint (real alpha compositing,
blur), and anything needing a full RGBA offscreen pipeline — that
would be a rewrite of htmldraw.c's paint model, not an extension.

**Size levels** — calibrated against the live code, which is 38,858
lines across the 23 C files in `main.mk`'s SRC list (the tkhtml2
corpses like htmlexts.c are excluded; see architecture.md). Anchors:
full table layout = htmltable.c 1,901 lines; the whole CSS parser =
cssparser.c 1,329; float machinery = htmlfloat.c 803.

| Level | Added lines | Relative |
|---|---|---|
| XS | < 100 | negligible |
| S | 100–400 | ≈ +1% |
| M | 400–1,200 | +1–3% |
| L | 1,200–2,500 | +3–6% |
| XL | > 2,500 | +7% and up |

## Tier 0 — already in stock (do not re-implement)

Surprisingly present and working: `text-transform`, `overflow` with a
real clipping mechanism (`CanvasOverflow` in htmldraw.c; since 2026-11
also `overflow-x/-y`, scroll containers as grid/flex items and nested
scrolling - see modern-css-internals.md), `visibility`,
generated content (`content`, `:before/:after`, counters),
`:first-child`/`:last-child`/`:lang`, plus the 2026 additions
(`:nth-child`, `~`, `$=`, rgba()/hsl() approximations, `box-sizing`,
px `border-radius`, inline-block). Infrastructure worth reusing:
`HtmlImageScale()` (htmlimage.c — scaled-image cache, the natural base
for `background-size`) and `HtmlCallbackRestyle()` (htmltcl.c — the
hook a resize-triggered restyle needs).

Audit outcome (2026-07, Tier 1): `word-spacing` and `letter-spacing`
both had full computed-value support (LENGTH type with their own
PROP_MASK bits, em resolution included) — only the consumers were
missing. `word-spacing` is now wired into the inline layer
(HtmlInlineContextAddText adds it to the width of each space).
`letter-spacing` remains computed-but-unrendered: rendering it means
per-character text drawing/measurement, an M-sized change — see the
options menu below.

## Tier 1 — modern baseline pack (sum ≈ M: 600–1,100 lines)

**Status: COMPLETE (2026-07-12).** All seven items landed as one
commit each (HTML5 vocabulary, selector pack incl. :not(), rem,
currentColor, pre-wrap/pre-line, word-spacing wiring); actual size was
within the estimate. Tests live in tests/modern.test.

**Addendum — `<details>`/`<summary>` open/close (DONE 2026-09-02)** [S]:
the vocabulary pass only made them render as blocks. Now the standard
`open` attribute drives UA rules in html.css (hide non-summary element
children when closed, `::before` disclosure marker, cursor:pointer),
mirroring the existing `dialog[open]` pattern, so author CSS keyed on
`details[open]` re-matches on toggle. The missing DOM primitive
`$node attribute -remove NAME` was added (presence selectors match an
empty value, so closing requires removal); `::tkhtml::details_toggle`
in tkhtml.tcl wires a host's Button-1 handler to it. Click *events*
stay host-side, like :hover. Known limitation: bare text children of a
closed details (not wrapped in any element) stay visible. Tests:
modern-19.*.

Small independent items; together they make "normally written" modern
HTML/CSS stop degrading:

1. **HTML5 vocabulary** [S] — today the parser **silently drops
   unknown tags** (the `pMap == 0 → continue` branch in htmlparse.c),
   so `<section>`, `<nav>`, `<main>`, `<figure>` etc. never become
   nodes and are unstylable. Fix: add entries to `src/tokenlist.txt`
   (335 lines, drives the generated tag db) + display rules in
   `src/html.css` (+ `template {display:none}`, `[hidden]`). Implicit
   `</p>` before sectioning elements comes free from the
   content-class machinery tokenlist.txt already encodes.
2. **`rem` unit** [S] — resolve against the root element's font-size
   in htmlprop.c's two length-resolution paths. Bootstrap ≥4 sizes
   everything in rem.
3. **`:root`** [XS] — parse + match (element == document root).
4. **Selector pack** [S–M] — `:not(<simple>)`, `:only-child`,
   `:first-of-type`/`:last-of-type`/`:nth-of-type`,
   `:nth-last-child`, `:empty`. Each is a sibling-walk clone of the
   existing FIRSTCHILD/NTHCHILD cases in `HtmlCssSelectorTest`
   (css.c).
5. **`currentColor`** [S] — resolve against the element's own
   computed `color` at computed-value time.
6. **`white-space: pre-wrap / pre-line`** [S–M] — extend the
   whitespace state machine in htmlinline.c (currently
   normal/pre/nowrap only).
7. **letter/word-spacing audit** [S] — DONE: word-spacing wired (a
   few lines in htmlinline.c); letter-spacing needs per-character
   drawing → moved to the options menu as [M].

## Tier 2 — design tokens and responsiveness (each M)

**Status: COMPLETE (2026-07-12).** var()/custom properties, conditional
@media (min/max-width/height incl. restyle-on-resize), vw/vh/vmin/vmax
and calc() stage 1 all landed, one commit each. **calc() stage 2
(percentage + absolute-length mixing) landed 2026-07-13**: the pair is
packed into the ordinary iXXX int (16-bit % x100 high half / 16-bit px
low half, ranges beyond +/-32767 fall back) with a second
per-property mask (HtmlComputedValues.calcmask) telling the PIXELVAL()
percentage path to decode instead of multiply; % + em/vw etc. still
falls back. Tests: modern-7..10 and modern-13 in tests/modern.test.
Implementation notes worth knowing: var() rides the
duplicate-declaration fallback exactly as predicted below; the
function-token lexer needed a nesting fix for calc((a+b)*2); media
query + viewport-unit restyles share one ConfigureNotify hook.

1. **Custom properties + `var()`** [M: 500–900] — store `--x`
   declarations as raw text; give each node a copy-on-write inherited
   map; at computed-value time, substitute textually and re-parse the
   single declaration (the style-attribute parse path can be reused).
   Key fit: substitution failure = invalid declaration, which is
   exactly what tkhtml3's late-validation model already handles — the
   duplicate-declaration fallback (architecture.md) keeps working
   unchanged. Without this, every Bootstrap ≥5 sheet is unusable.
2. **Media queries `(min/max-width/height)`** [M: 400–700] — today
   conditional `@media` blocks are skipped wholesale (only bare media
   types are evaluated, `parseMediaList` in cssparser.c). Parse the
   condition, attach it to the rule group, evaluate at style time
   against the widget width, and call `HtmlCallbackRestyle(root)`
   when a resize crosses a breakpoint. Non-geometric features
   (`prefers-color-scheme`, ...) should be host-supplied via a widget
   option (e.g. `-mediafeatures`), consistent with the host-drives-
   everything philosophy (host-application-contract.md).
3. **Viewport units vw/vh/vmin/vmax** [S–M] — same restyle-on-resize
   trigger as media queries; resolve at computed-value time.
4. **`calc()` stage 1** [S: 200–350] — expressions with **no %**
   (px/em/rem/pt mixes) fold to a single pixel value at
   computed-value time. **Stage 2** [M–L] — mixing `%` with lengths
   needs a two-part `{percent, px}` value representation threaded
   through layout; structurally invasive, keep as a design note until
   something concrete needs it. Invalid/unsupported calc() must keep
   *invalidating the declaration* so the cascade fallback applies
   (see the gradient-as-URL lesson in history-and-pitfalls.md).

## Tier 3 — flexbox (the centerpiece)

* **Enabler side-quest: PROP_MASK redesign** [S–M] — **DONE
  (2026-07-12)**: the percentage/em/ex/rem masks are now a 64-bit
  `HtmlPropMask` (htmlprop.h); bits 31–63 free, added via
  `PROP_MASK_BIT(n)`. Unblocks `flex-basis: %`, `border-radius: %`,
  `background-size: %`. Turned out purely mechanical (~10 typed
  declarations); the only incident was the stale-object trap now
  recorded in testing.md.
* **Stage A — single-line flex** — **DONE (2026-07-12)**, landed as
  three commits (property plumbing cfa0498, layout engine a48087b,
  tests): `display: flex | inline-flex`, `flex-direction` (row/column
  ± reverse), `justify-content` (6 values), `align-items`/`align-self`
  (stretch/center/start/end; baseline renders as flex-start until
  stage B), `flex-grow/shrink/basis` + `flex` shorthand, `gap`
  (px/em/rem; % falls back), `order`, auto margins in both axes.
  Implementation followed the plan exactly: new `htmlflexlayout.c`
  (~900 lines incl. comments) using blockMinMaxWidth() measurement,
  the §9.7 loop in integer arithmetic, and the table-cell drawing
  pattern (HtmlLayoutDrawBox + DRAW_CANVAS). Stage-A approximations
  are listed in the header comment of htmlflexlayout.c. Tests:
  modern-11.* (18 geometry cases) + tests/bootstrap5.test.
* **Stage B — multi-line** — **DONE (2026-07-13)**: `flex-wrap`
  (wrap/wrap-reverse; greedy line breaking on hypothetical sizes,
  per-line 9.7 resolution), `align-content` (7 values; stretch grows
  the lines), two-axis `gap` (cross gap between lines), column
  wrapping (lines stack horizontally), baseline alignment via
  HtmlDrawFindLinebox() (first line box; border-box-bottom synthesis
  when absent), `flex-flow` shorthand. This closed the two known
  Bootstrap-grid gaps: columns summing past 12 now wrap, and
  `.col-md-*` stacks below its breakpoint. Tests: modern-12.* +
  bootstrap5-4.*.
* **Acceptance**: **MET** — Bootstrap 5's grid system renders
  correctly with the real, unmodified 5.3.3 stylesheet:
  tests/bootstrap5.test (13 font-independent relative-geometry cases,
  wired into tests/all.tcl) + the eyeball page
  tests/bootstrap5/grid.html for tests/snapshot.tcl.

## Tier 4 — grid subset (optional; B5 does not need it)

Bootstrap 4/5 layouts are flex-based; grid is mainly for hand-written
app UIs, so this tier is demand-driven.

* **Stage A** — **DONE (2026-08-08)**, two commits mirroring the
  flexbox split: property plumbing (display grid/inline-grid;
  track lists as refcounted `HtmlGridTrackList` CUSTOM values with
  parse-time `repeat(N, ...)` expansion; placement ints with a
  line/span encoding; `grid-column`/`grid-row` shorthands), then
  the engine `htmlgridlayout.c` (explicit px/%/fr/auto tracks,
  simplified track sizing with min-content floors and css-grid 12.6
  auto-track stretching, line placement incl. negative lines +
  spans, sparse row-flow auto-placement over an occupancy map,
  gaps, content-sized auto rows, align-items/self reusing the flex
  enums). Unsupported forms (`minmax()`, `auto-fill/fit`, named
  lines, em tracks) invalidate their declaration so the cascade
  falls back. justify-*, auto-margin absorption, grid-auto-flow
  column/dense and `grid-auto-rows/columns` are left for stage B.
  The plumbing commit also forced a constant-numbering fix in
  cssprop.tcl (byte-context constants first — see
  modern-css-internals.md).
* **Stage B** [M–L] — `minmax()`, `auto-fill`/`auto-fit`,
  `grid-template-areas` (a string matrix — mechanical but wordy).

## Independent options menu (no ordering dependencies)

| Item | Level | Notes |
|---|---|---|
| `outline` + `:focus` ring | S | **DONE (2026-07-13)** — also fixed the dead-stored `outline:` shorthand dispatch gap |
| `box-shadow` (no blur) | S | **DONE (2026-07-13)** — single outer shadow, follows border-radius; blur parsed but rendered sharp |
| `background-size` (incl. cover/contain) | M | **DONE (2026-07-13)** — paint-time resolution via `HtmlImageScale()`; `/ <size>` inside the `background:` shorthand not parsed |
| `text-overflow: ellipsis` | M | line-breaker + overflow interplay |
| `letter-spacing` rendering | M | computed value exists; needs per-character draw/measure in the text path |
| `aspect-ratio` | S–M | hooks into getWidth/getHeight auto resolution |
| `position: sticky` | M | relative + cheap per-scroll offset adjustment |
| `:is()` / `:where()` | M | **DONE (2026-07-25)** — simple-selector arguments, forgiving list, max/zero specificity (see modern-css-internals.md) |
| `@layer` | M | **DONE (2026-07-25)** — packed hierarchical sort key in `ruleCompare` (unlayered > later > earlier, reversed for !important); statement/block/anonymous/nested forms; `@import ... layer()` not handled |
| CSS nesting | M–L | hand-authored convenience; frameworks ship flat CSS |
| `linear-gradient` → cached photo | M | **borderline** vs. the no-computation rule: a one-shot per-pixel fill (≈ cost of decoding an image). Flag for explicit decision |

## Out of scope, and why

* **transform / transition / animation / filter / real opacity
  compositing** — per-frame or per-paint per-pixel work; real
  compositing needs an RGBA offscreen pipeline, i.e. a paint-model
  rewrite, not an extension.
* **Blurred shadows, backdrop-filter** — convolution per paint.
* **True rgba blending** — keep the documented white-blend
  approximation (history-and-pitfalls.md).
* **`@font-face`** — Tk cannot load font files at runtime.
* **`:has()`** — reverse matching blows up incremental restyle cost.
* **Container queries** — layout/style feedback loop.

Host-side recipes (zero engine lines, candidates for
host-application-contract.md when proven):

* **Inline `<svg>`**: Tk 8.7+/9 photos decode SVG natively (nanosvg);
  a host can serialize the `<svg>` subtree and set
  `-tkhtml-replacement-image` — the same pattern as `<object>`.
* **`<video>` / `<canvas>`**: replace the node with a real Tk widget
  via `$node replace`, exactly like form controls.

## Recommended sequence and running total

1. Tier 1 (baseline pack) → 2. Tier 2 in order var() → media queries
→ vw/vh → calc stage 1 → 3. PROP_MASK redesign → 4. Tier 3A →
**establish the Bootstrap 5 snapshot suite** → 5. Tier 3B → 6. options
menu as B5 fidelity demands → 7. Tier 4A only on concrete need.

Running total: Tiers 1–3 ≈ **+3,500–5,500 lines (+9–14%)**; everything
including grid ≈ +6,000–9,000 (+15–23%). Offset note: the tree still
carries ~10–15k lines of *unbuilt* tkhtml2-era files (htmlexts.c,
htmlwidget.c, htmlsizer.c, ...); deleting them more than pays for the
whole roadmap in repository terms, if size optics ever matter.

## Standing acceptance gates (every tier)

* `tests/acid2_check.tcl` stays pixel-perfect and `tests/all.tcl`
  stays green — the regression floor.
* Each tier adds its own tests (Tier 1: a modern-baseline page;
  Tier 2: var/media-query cases incl. restyle-on-resize; Tier 3A:
  `tests/bootstrap5/` snapshots mirroring the bootstrap2 suite).
* Property/selector work follows the cookbook and its traps:
  adding-css-properties.md (id renumbering, mask scarcity, struct
  layout constraint) and history-and-pitfalls.md (invalid values must
  fall back, not stick).
