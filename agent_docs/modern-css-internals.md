# How the modern-CSS features (roadmap Tiers 1-4A) are wired

Written 2026-07-12 after landing Tiers 1-2 (commit range
ed666e3..a83d689); flexbox stage A (Tier 3A) added the same day,
:is()/:where() and @layer 2026-07-25, grid stage A (Tier 4A)
2026-08-08. This is the map for anyone touching
var()/@media/viewport-units/calc()/flexbox/grid or building on them
(calc stage 2, flex-wrap, grid stage B...).

## Custom properties and var() (css.c)

Two out-of-band entry kinds live in CssPropertySet with NEGATIVE
"property ids" (cssInt.h): `CSS_PROPERTY_CUSTOMDECL` (-2) for
"--x: value" and `CSS_PROPERTY_VARDECL` (-3) for any ordinary
declaration whose value mentions var(). Both store a CSS_TYPE_RAW
property whose zVal is the complete "name:value" text
(declarationToProperty(), single allocation). Consequences:

* `propertySetAdd()`'s id asserts and every walk over a property set
  must tolerate negative ids. The two display paths
  (HtmlCssStyleConfigDump, HtmlCssInlineQuery) special-case them.
* HtmlCssDeclaration() short-circuits BEFORE the property-name lookup:
  first "--" names, then containsVarRef() values. Custom property
  names stay case-sensitive (no dequote/lowercase).

Cascade: HtmlCssStyleSheetApply() calls collectRuleLists() (the
bucket-collection block, extracted so it can run twice) and then
customPropsCascade() BEFORE the ordinary cascade. That pass re-tests
selectors only for rules where propertySetHasCustoms() - typically
just `:root`. Priority: style attribute first (approximation: beats
even !important custom declarations), then rules via nextRule() in
priority order, first-writer-wins per name (customMapInsert), reverse
iteration within one block so the later duplicate wins. The result is
a refcounted CssCustomMap on HtmlElementNode.pCustomMap: own
declarations merged over the parent's map, or - the common case - a
shared reference to the parent's map. Lifecycle: released in
HtmlNodeClearStyle() and replaced in customPropsCascade().

Substitution: propertySetToPropertyValues() dispatches VARDECL entries
to applyVarDeclaration(): substituteVars() splices values textually
(fallbacks and nested var() recurse; depth 16 doubles as the cycle
guard; name length capped at 127), then the whole "prop:value" text is
re-parsed through HtmlCssInlineParse() and the resulting temp set fed
back through propertySetToPropertyValues() (mutual recursion, hence
the forward declaration). This is why var() works inside shorthands
for free. A failed substitution leaves the declaration unapplied ⇒ the
engine's duplicate-declaration fallback produces exactly the
spec's "invalid at computed-value time ⇒ use earlier declaration"
behaviour. Guard: if the substituted text STILL contains "var(" it is
refused - guarantees termination, at the cost of `content: "var(--x)"`
string literals (accepted degradation).

Known limitation: the re-parse runs without -urlcmd, so
`background-image: var(--sprite)` skips stylesheet-relative url()
resolution.

## Conditional @media (cssparser.c + css.c)

parseMediaQueryList() (cssparser.c) handles MQ3: types, not/only,
and-chains of (min-width|max-width|min-height|max-height: px|em|rem),
comma = OR. Types-only lists keep the OLD static behaviour (skip the
block at parse time); anything conditional returns a CssMediaQuery
chain. Ownership: queries are linked into
CssStyleSheet.pMediaQueryList (pNextAll) at parse time and freed in
HtmlCssStyleSheetFree - rules only borrow the pointer
(CssRule.pMediaQuery, set in cssSelectorPropertySetPair from
CssParse.pMediaQuery).

Parse-state plumbing: parseAtRule sets pParse->pMediaQuery on entering
a conditional block (rules inside are parsed INLINE, not skipped); the
block's closing '}' surfaces as a stray CT_RP in HtmlCssRunParser's
top-level loop, which clears it. Edge: a syntax error inside the block
can make parseSyntaxError() eat that '}' and the query then leaks onto
following rules - same sloppiness class as the fossil-era isIgnore
handling, accepted.

Evaluation: mediaQueryMatch(pTree, pQuery) at **three** rule
application sites: the main loop of HtmlCssStyleSheetApply, the loop
in customPropsCascade, and generatedContent() (:before/:after). If you
ever add a fourth site that walks rules, add the filter (and think
about custom properties) there too. Unknown features ⇒ member never
matches ("unknown means not-all"), including under `not`.

Resize: eventHandler's ConfigureNotify calls
HtmlCallbackRestyle(root) when HtmlCssStyleSheetHasConditions() (i.e.
nMediaCondition > 0) - a full-document restyle per size change, no
breakpoint memory. Fine for docs of this size; optimize later if a
resize storm ever hurts.

## Viewport units vw/vh/vmin/vmax

CSS_TYPE_VW..VMAX (css.h). Resolved immediately at computed-value time
in propertyValuesSetLength() and propertyValuesSetFontSize() against
HtmlViewportSize() (htmltcl.c: Tk_Width/Height with fallback to the
-width/-height options while unmapped - the same function
mediaQueryMatch uses, keep them consistent). Deliberately NOT
zoom-scaled: 100vw is the viewport width.

Restyle-on-resize: tokenToProperty() sets the STICKY flag
HtmlTree.isViewportUnitsSeen the first time it creates a vw-family
value (including out of calc()); ConfigureNotify checks it alongside
HasConditions. The flag is never cleared, even by [reset] - worst case
is harmless extra restyles on resize after a vw-using document goes
away.

## calc() stage 1 (css.c)

Evaluated AT PARSE TIME by calcToProperty(): recursive descent
(calcExpr/calcTerm/calcFactor, depth-capped), producing ONE unit-
tagged value that becomes an ordinary property - so calc(3rem/2)
inherits rem's deferred resolution, calc of vw sets the viewport
flag, and calc(var(--x) * 2) works because var substitution happens
textually before re-parse.

Rules encoded there:
* Absolute units fold to px with the CSS-FIXED ratios (1in=96px,
  1pt=4/3px, 1cm=96/2.54px). Note: everywhere else tkhtml converts
  pt via physicalToPixels() using the actual screen DPI - calc'd
  pt values can differ slightly from bare pt values. Accepted.
* + and - require surrounding white-space (per spec) and identical
  units; * requires one bare-number side; / requires a nonzero bare
  number divisor. Percentages and mixed relative units
  (calc(1em + 5px), calc(100% - 20px)) FAIL - that is stage 2.
* An unsupported expression must fall through to the generic RAW
  handling, NEVER become a "successful" empty value: RAW gets
  rejected by the setters, invalidating the declaration so the
  cascade falls back. Short-circuiting to NULL would mark the
  property done and eat the fallback - the gradient-as-URL bug
  reborn (this was nearly reintroduced during development; see the
  comment in tokenToProperty).
* Parser-writing note: calcTerm's lookahead for * and / must RESTORE
  the position when it only finds white-space, because calcExpr needs
  that white-space to validate + and -. Cost one debugging round.

Prerequisite fix that benefits everyone: the function-token sub-lexer
in cssGetToken() used to cut the token at the FIRST ')'; it now counts
nesting. Without that, calc((a + b) * 2) and var() fallbacks
containing functions were truncated mid-token.

## calc() stage 2: percentage + absolute length (css.c + htmlprop)

calc(100% - 20px) must survive to LAYOUT time (the containing block
is unknown earlier). Rather than the invasive two-int representation
the roadmap feared, both components fit the existing storage:

* The evaluator (CalcValue) carries {rLen,eUnit,hasLen} + {rPct,
  hasPct}. * and / scale both components; + and - require the length
  side to be absolute (already px). <number> +/- <percentage> is
  invalid per spec. Pure-% arithmetic (calc(100%/4)) exits as an
  ordinary CSS_TYPE_PERCENT.
* A real mix becomes CSS_TYPE_CALCPCT: %x100 in the high 16 bits, px
  offset in the low 16 (HTML_CALCPCT_* macros, htmlprop.h), packed
  into the normal iXXX int. Components beyond +/-32767 are rejected
  at parse time (fallback). Doubles hold the packed int exactly, so
  it travels in CssProperty.v.rVal.
* HtmlComputedValues.calcmask (a second HtmlPropMask, hashed like
  everything else) marks which properties hold packed pairs. The
  PIXELVAL() percentage branch checks it and decodes instead of
  multiplying. Setting a bit in calcmask REQUIRES the same bit in
  mask.
* Only propertyValuesSetSize() accepts CALCPCT (SZ_PERCENT
  properties; the px half is zoom-scaled there). font-size,
  line-height, vertical-align etc. reject it -> declaration invalid
  -> cascade fallback, as always.
* Manual percentage consumers (everything that does not use
  PIXELVAL) needed individual treatment: background-position
  (htmldraw.c) decodes properly; table cell widths (htmltable.c x2)
  treat calc as width:auto (the legacy width negotiation cannot hold
  a pair); the 9.4.3 left/right/top/bottom negation in
  HtmlComputedValuesFinish negates per component
  (HTML_CALCPCT_NEG) and transfers calcmask bits alongside mask
  bits. If you add a new "mask & PROP_MASK_X" consumer, handle
  calcmask there too.

## Smaller Tier 1 internals

* **:not()**: implemented as an `isNot` flag on CssSelector, negating
  one simple selector link via simpleSelectorMatch(). The inner
  selector keeps its own eSelector, so specificity-of-argument comes
  free. TRAP: a negated selector must never be the rule-bucketing
  hash anchor (":not(.foo)" filed under class "foo" is exactly
  backwards) - cssSelectorPropertySetPair routes such rules to the
  universal list.
* **Sibling semantics inconsistency (pre-existing, preserved)**:
  :first-child/:last-child treat a NON-whitespace text sibling as
  blocking; :nth-child and all the new *-of-type/:nth-last-child
  selectors count element siblings only (text skipped), per CSS3.
* **rem**: a third deferred mask (HtmlComputedValuesCreator.rem_mask)
  next to em_mask/ex_mask, resolved at Finish against the ROOT
  element's font - valid because styleApply is pre-order, so the root
  is always styled first. On the root element itself rem degrades to
  em (equivalent there). Every place that clears em_mask must clear
  rem_mask too.
* **currentColor**: a file-static sentinel HtmlColor (sColorCurrent,
  huge refcount, lives outside pTree->aColor so decrementColorRef can
  never free it). Color setters store the sentinel; Finish swaps it
  for the computed 'color' JUST BEFORE the border-color-defaults-to-
  color block. On 'color' itself currentColor is handled at set time
  as inherit.
* **white-space**: all whitespace policy questions in htmlinline.c go
  through three macros - WS_PRESERVE_SPACE / WS_PRESERVE_NEWLINE /
  WS_ALLOW_WRAP. Add future values (break-spaces...) by extending the
  macros, not by adding literal comparisons.
* **HTML5 vocabulary**: tokenlist.txt appends keep existing Html_*
  ids stable (ids are file-order). "-flow block" is what makes an
  open <p> close implicitly (HtmlInlineContent closes on any tag
  WITHOUT the inline flag); phrasing elements must say "-flow inline"
  or they break out of paragraphs.

## Flexbox stage A (htmlflexlayout.c)

The header comment of htmlflexlayout.c lists the stage-A
approximations; what belongs here is the wiring, which lives in THREE
dispatch points that must stay consistent:

* **normalFlowLayoutNode()**: `display:flex` gets the FT_FLEX flow
  type (normalFlowLayoutFlex - table-like independent formatting
  context, but auto width FILLS the containing block like a normal
  block); `inline-flex` rides the existing FT_INLINE_BLOCK branch.
* **HtmlLayoutNodeContent()**: both flex and inline-flex dispatch to
  HtmlFlexLayout(). This is also how floats, table cells,
  inline-blocks and overflow boxes reach the flex engine - no other
  code needs to know about it.
* **The decline protocol**: HtmlFlexLayout() returns non-zero if the
  container has no ELEMENT children, having drawn nothing;
  HtmlLayoutNodeContent then falls through to normal flow. That is
  what keeps `<div style="display:flex">plain text</div>` rendering
  its text without anonymous-item machinery.

Traps discovered while building it:

* **The 10000px trap**: blockMinMaxWidth() probes run the normal
  layout at iContaining=0/10000. If the flex engine simply laid out
  under those widths, any item with flex-grow would inflate the
  "max-content" answer to 10000px and every shrink-to-fit ancestor
  (floats, inline-blocks, table cells) would explode. Hence the
  dedicated minmaxTest branch that sums item intrinsics and returns
  BEFORE any drawing (HtmlLayoutNodeContent asserts the canvas is
  empty under minmaxTest).
* In that intrinsic branch, a definite width/flex-basis must override
  the content measure, or `inline-flex` around fixed-width items
  shrink-wraps to the text width. Resolving PIXELVAL with a
  percent-of of PIXELVAL_AUTO conveniently turns percentages into
  "auto".
* **-reverse is not just item order**: the main axis flips, so
  justify-content's flex-start packs at the right/bottom edge. The
  implementation iterates items reversed AND swaps start/end before
  computing justify offsets; forget the second half and row-reverse
  packs on the wrong side.
* Items are drawn exactly like table cells: HtmlLayoutDrawBox() for
  the border-box (which is how stretch works - the box is simply
  drawn taller than the content), then DRAW_CANVAS of the content at
  the padding origin.
* The §9.7 loop distributes free space with a running remainder
  (share = remaining_free * weight / remaining_weight) so integer
  shares sum exactly; per-item violations are stored and only the
  matching sign is frozen each round.

Stage B (multi-line) additions:

* Lines are a partition of the (order-sorted) item array - each
  FlexLine is (iFirst, nItem) into aItem[], broken greedily on
  hypothetical sizes. The 9.7 resolution, auto-margin, and
  justify-content passes all run PER LINE on the subarray.
* Wrapping needs a definite main size; a wrap column with auto
  height stays single-line (browsers effectively do the same).
* **wrap-reverse flips the cross axis**, not just the line order:
  lines are stacked in reverse order AND align-content's
  start/end are swapped (first line ends up at the bottom edge
  under the default packing). Within-line item alignment
  (align-items) is NOT flipped - a documented approximation.
* align-content: stretch grows the LINES (items with definite
  cross sizes keep them and sit at their line's start); the other
  values reuse flexJustify() over lines. In a nowrap container
  align-content is ignored and the single line fills a definite
  cross size, as in stage A.
* Baseline alignment (row only): the item ascent =
  margin_top + border_top + HtmlDrawFindLinebox() y of the item's
  content canvas - i.e. the FIRST line box, which is what flexbox
  wants (inline-block wants the LAST; it computes its own). Items
  with no line box synthesize the baseline from the border-box
  bottom. Line cross size accounts for max-ascent + max-descent.
* A wrapping row's min-content width is the widest single ITEM
  (it can break between any two), not the sum - the intrinsic
  probe branch switches formula on eFlexWrap. This is what makes
  .col-md-* stacking work inside shrink-to-fit ancestors.

## :is() and :where() (css.c + cssparser.c)

Both are one CssSelector link of type CSS_SELECTOR_ISLIST /
CSS_SELECTOR_WHERELIST whose `pAlt` field holds the alternatives -
a chain of ordinary CssSelector structs linked by pNext that never
touches the selector chain proper.

* **Argument subset = the :not() subset**: type, universal, class,
  id, attribute selectors, :first-child/:last-child. The parser core
  is shared (parseSimpleSelector in cssparser.c) and the matcher is
  shared too (simpleSelectorMatch in css.c, OR over pAlt). If you
  extend one, the other two pseudo-classes get it for free.
* **Forgiving list (Selectors 4)**: an argument that fails to parse
  (unsupported pseudo, compound like `div.foo`, garbage) is dropped
  WITHOUT invalidating the rule - parseIsArgument() frees the partial
  selector and token-scans to the next comma (safe: commas inside
  strings/functions arrive as whole tokens). If every argument is
  dropped, pAlt stays NULL = "matches nothing", and the rule still
  parses (its group siblings survive). This is unlike :not(), which
  is strict per CSS3.
* **Specificity**: ISLIST adds the max over its arguments
  (id=10000 / class-attr-pseudo=100 / type=1 / universal=0);
  WHERELIST has no case in the specificity switch = adds zero.
* **Bucket anchoring**: both are in the anchor-skip list in
  cssSelectorPropertySetPair, so `.x:is(div)` anchors on `.x`; a bare
  `:is(...)` falls through to the switch default = universal list
  (same trap family as :not(), but automatic here because the new
  eSelector values hit `default:`).
* selectorFree() recurses into pAlt; HtmlCssSelectorToString prints
  the list by temporarily unhooking each alternative's pNext (they
  would otherwise render as one compound selector).
* Dynamic pseudos (:hover/:focus/:active) inside :is() are DROPPED by
  the forgiving parse, not wired to the dynamic-condition machinery -
  extend parseSimpleSelector + isDynamic propagation if ever needed.

## @layer (cssparser.c + css.c)

* **Sort key, not ordinal**: each layer name gets a key packing the
  per-sibling declaration index into one 6-bit field per nesting
  level (outermost = most significant, unused levels = 63). Plain
  integer comparison then reproduces CSS Cascade 5 order: later
  siblings higher, a layer above its own sub-layers ("un-nested
  styles come last" at every level), un-layered (key 0, mapped huge)
  above everything. A flat first-declaration ordinal gets the
  parent-vs-child case WRONG - that is why the key is hierarchical.
* ruleCompare() applies the key between the origin/importance step
  and specificity; for !important rules the comparison is reversed
  (earlier layer wins, layered beats un-layered). pPriority->
  important is trustworthy there because equal iPriority implies
  equal importance (newCssPriority's 1-5 encoding).
* **Block-state stack**: @media and @layer blocks are parsed inline
  by the top-level loop; opening one pushes {pMediaQuery, layer} onto
  CssParse.aBlock and the matching top-level '}' pops it. This is
  what lets @media nest inside @layer (Tailwind idiom) - the old
  code just zeroed pMediaQuery on every '}'. EVERY inline-parsed
  block must push, including matching bare-type @media, or the pops
  desynchronize.
* **Leave the brace current**: at-rule handlers must return with
  their last consumed token still current - the top-level loop
  advances before reading. Advancing past the '{' swallowed the
  first selector of minified blocks (fixed for @media in ac758b9).
* Layer identity is per stylesheet parse (registry in CssParse, freed
  after cssParse); same-name layers in different [.h style] calls do
  not merge - cross-sheet comparisons use the per-sheet keys as-is.
  Sheets are usually decided earlier by iPriority anyway (id-tail
  ties break AFTER specificity, matching the spec's order-of-
  appearance step).
* Not handled: `@import url(...) layer(x)` (the import drops via the
  existing media-list parse failure), `revert-layer`.

## Grid stage A (htmlgridlayout.c + htmlprop.c)

* **Properties**: `grid-template-columns/rows` are CUSTOM values
  storing a refcounted `HtmlGridTrackList` (px / pct*100 / fr*100 /
  auto entries; `repeat(N, ...)` expanded flat at parse time, cap
  512). Refcounting mirrors HtmlColor: "inherit" shares the parent's
  pointer + nRef++; the existing-hash-entry branch of
  HtmlComputedValuesFinish() and HtmlComputedValuesRelease()
  decrement. A freshly parsed list has a unique pointer, so it can
  never hit the existing-entry branch (identical templates on two
  nodes simply don't share a values struct - same trade-off as
  box-shadow colors). `grid-{row,column}-{start,end}` are CUSTOM
  ints: 0 = auto, +-n = line, GRID_SPAN_BASE+n = span n (macros in
  htmlprop.h). The `grid-column`/`grid-row` shorthands split at a
  top-level '/' and pass the parts through as raw text so "span 2"
  reaches the placement parser whole.
* **The 8-bit constant cliff** (hit by adding `grid`/`inline-grid`):
  eXXX computed values and the generated enumdata[] are unsigned
  char, and the alphabetically-numbered CSS_CONST_ space had crept
  to 254 - two more display keywords pushed `wrap-reverse` to 256,
  which truncates to 0 (the enum-list terminator). cssprop.tcl now
  numbers byte-context constants (E-line values + `EC`-declared
  keywords: vertical-align set, cover/contain) FIRST and errors out
  if those pass 255; int-compared constants (font-size keywords,
  color names) safely exceed 255 because CssProperty.eType is an
  int. When a CUSTOM handler stores a keyword into an unsigned char
  field, declare it with `EC`, not `C`.
* **Engine skeleton** = flexbox: HtmlLayoutNodeContent() dispatches
  by display; normalFlowLayoutFlex is shared (it is really
  "independent formatting context that fills the containing width");
  the no-element-children fallback contract is identical (text-only
  containers render via normal flow).
* **Track sizing (simplified)**: fixed px/pct first; auto tracks =
  max-content, shrinking proportionally toward min-content on
  overflow; fr tracks split the leftover with min-content floors
  (freeze-and-redistribute, like flex 9.7); remaining positive space
  stretches auto tracks equally - that last rule (css-grid 12.6) is
  what makes a template-less grid stack children full-width like
  blocks. Spanning items subtract spanned fixed tracks + in-span
  gaps, then spread their measure equally over the spanned non-fixed
  tracks.
* **Placement**: normalize each axis to (1-based line | auto, span)
  - negative lines resolve against the explicit grid (-1 = last
  explicit line). Then css-grid 8.5 sparse row flow: definite
  row+col first, definite-row/auto-col second, the rest cursor-based
  over a byte occupancy map. GRID_LAYOUT_MAX_LINE/SPAN/ROWS clamp
  adversarial placements (clamped items may overlap - degenerate
  but bounded).
* **Rows**: %/fr rows without a definite container height act as
  auto; row spans distribute their excess equally over spanned auto
  rows; fr rows with definite height take shares floored at their
  items' heights.
* Not implemented (stage B or later): minmax(), auto-fill/auto-fit,
  named lines/areas, grid-auto-rows/columns, grid-auto-flow
  column/dense, justify-items/self (auto width always stretches),
  auto-margin space absorption, dense packing. All unsupported
  *declaration forms* fail the parse so the cascade falls back.

## Scroll containers: overflow-x/-y, and overflow inside grid/flex

Added 2026-11 so that "app shell" pages (a viewport-high grid or
flexbox whose children scroll on their own) work. `tests/overflow.test`
is the executable spec; the host side of the story is in
host-application-contract.md.

**Properties.** `overflow-x`/`overflow-y` are plain ENUM longhands
(`eOverflowX`/`eOverflowY`); `overflow` is a shorthand (one or two
keywords) with readback special-cased in HtmlNodeGetProperty().
HtmlComputedValuesFinish() applies the Overflow-3 rule "one axis
visible, the other not => visible computes to auto", so a box is
visible on both axes or a clip/scroll container on both. Test with
`HtmlNodeIsScrollContainer(pV)` (htmllayout.h), which looks at one
axis only - that is why. One CanvasOverflow clip rectangle per box
remains enough.

**One function owns scrollbars.** HtmlLayoutOverflowContent()
(htmllayout.c) lays out the content of a non-visible box given its
used width and (optionally) an imposed height: per-axis scrollbar
decision (`scroll`, or `auto` + overflow; `hidden` only clips),
content narrowed by SCROLLBAR_WIDTH, createScrollbars(),
HtmlDrawOverflow(). Callers: normalFlowLayoutOverflow() (in-flow
blocks, incl. block-level flex/grid CONTAINERS via FT_OVERFLOW), the
grid engine and the flex engine (ITEMS). Floats, inline-blocks,
absolutely positioned boxes and table cells still do not get
scrollbars (abs-pos honours `hidden` only) - nobody calls it for them.

Traps:

* **Measure vs. final (`isMeasure`)**. The engines need an item's
  content-sized height before they know its used height, so they call
  the function twice. The measuring call must not touch the scrollbar
  widgets: a content-sized box never overflows, so it would destroy
  them - and with them the scroll POSITION - on every relayout (a
  hover restyle would snap every pane back to the top). Only the
  final call creates/destroys bars. overflow-4.6 guards this.
* **HtmlLayoutDiscard()**, not bare HtmlDrawCleanup(), for any layout
  you throw away outside a min-max test: absolutely positioned
  descendants have registered static-position MARKERS in that canvas
  on pLayout->pAbsolute/pFixed, and drawAbsolute() compares marker
  pointers. (The pre-existing overflow trial layout leaked these.)
* Scrollbars are Tk windows placed by drawScrollbars() when the
  container's CANVAS_BOX is painted. sorterCb() drops boxes without
  border/background from the paint list - it now keeps boxes of nodes
  with pScrollbar, or a plain `overflow:auto` div never showed its
  bar. The bar LENGTH is fixed up there too (padding box; layout only
  knows the content box).
* iVerticalMax is `vc.bottom` of the content canvas (+ the horizontal
  bar's height): bottom padding is not part of the scrollable extent
  (browsers include it). The clip rectangle is the content box, not
  the padding box. Both are long-standing simplifications.

**Nested containers (htmldraw.c).** searchCanvas() hands every
callback only the INNERMOST Overflow. It now folds the enclosing one
in when pushing: clip = intersection, scroll offsets accumulated. So
every consumer (paint, hit test, bbox, damage) gets nesting for free -
but `pOverflow->xscroll/yscroll` are cumulative, not the node's own
offset. Painting had one more hole: each Overflow may own a clipping
pixmap that is a COPY of the output; coming back to an outer region
after an inner one painted, the stale copy overwrote the inner
content (pixmapQuerySwitchOverflow() now refreshes it; overflow-3.7).

**Script interface.** nodeViewCmd (htmltree.c) -> HtmlNodeScrollSet()
does clamp + scrollbar callback + damage + `isBboxOk = 0` (bboxCb
subtracts scroll offsets, so cached boxes go stale).
`$html yview $node` = HtmlWidgetNodeTop() (LAYOUT coordinates: all
containers at offset 0) + HtmlNodeScrollIntoView(), which walks up
and scrolls each container by "position of the node less the offsets
already applied below, minus the container's clip top" - the first
version forgot the "less the offsets already applied" part and
over-scrolled every outer container.

**Sizing (the part that makes panes one viewport high).**

* *Containing height = the box's OWN height.* A nested flex/grid
  container reads `pBox->iContainingHeight` as its own definite
  height. Both engines used to pass their container's height down to
  item content, so a row-flex header inside a 600px column flexbox
  became 600px high. Items are now laid out against their own height
  (definite `height`, a flexed main size, a stretched cross size in a
  definite single-line row) or AUTO, with a second layout when
  flexing/stretching changes it (column flex items: when iMain !=
  content height; grid: only for items that are themselves flex/grid
  containers - plain grid items still see the container's height,
  the old approximation, to avoid doubling layout cost).
* *Zero means indefinite.* Callers with no height to offer
  (inline-block, abs-pos, table cells, min-max probes) leave
  iContainingHeight 0 after memset. Both engines treat `<= 0` as
  AUTO; before, a column inline-flex shrank all items to nothing.
* *min-width/min-height: auto* is a real value now (initial;
  PIXELVAL_AUTO; SZ_AUTO in the size mask). considerMinMaxWidth/
  Height map it to 0, so only flex and grid see the difference. It
  exists because the engines must tell `min-height:0` (the idiom that
  lets an intermediate wrapper shrink) from "unspecified". Automatic
  minimum: content size for a plain item, 0 for a scroll container; a
  specified min replaces it. Flex column measures the content height
  for this (flexColumnMeasure()) only when the main size is definite.
  Visible side effect: `$node property min-height` reads "auto"
  where it used to read "0px".
* *Grid rows* (css-grid 6.6, stage-A sized): with a definite height,
  auto rows shrink toward iMinContent proportionally to their room -
  the row twin of gridSizeColumns()' deficit step; fr rows floor at
  the same minimum. A stretched item with a reduced minimum takes the
  area height even when smaller than its content. Indefinite height:
  untouched.
* *Flex row line* (css-flexbox 9.4 step 8): single-line + definite
  cross size => the line IS that size (was: at least). Stretched
  plain items get the line height and their content overflows
  visibly. The Bootstrap snapshot pages were pixel-identical before
  and after.

Spec-conformant behaviour that looks like a bug: a fixed part of a
column flexbox written as just `height:50px` SHRINKS when a sibling
overflows (flex-shrink:1, automatic minimum = min(content, height)).
Browsers do the same; authors write `flex:none`. Two tests were
first written with the wrong expectation here. Likewise a
`flex:1` wrapper around scrolling children needs `min-height:0`, in
browsers and here.

Not done: programmatic scrolling of `overflow:hidden` boxes,
`overflow:clip`, `scrollbar-gutter`, `position:sticky`,
`scroll-behavior`, scrollbars on floats / inline-blocks / abs-pos
boxes / table cells, wheel/key routing (host), percent-height
re-resolution for plain items stretched in an auto-height flex row.

## details/summary (html.css + htmltree.c + tkhtml.tcl)

* **State = the standard `open` attribute**, like the pre-existing
  `dialog[open]` rule. UA rules in html.css:
  `details:not([open]) > *:not(summary) { display:none }` plus a
  `::before` disclosure marker (`"\25B6\A0"` / `"\25BC\A0"` - dequote
  eats ONE whitespace char after a hex escape, so NBSP via `\A0` is
  the safe separator) and `cursor: pointer`. This is the only design
  under which real-world author CSS written against `details[open]`
  re-matches on toggle.
* **Why a new primitive was needed**: `$node attribute NAME VALUE`
  already existed and already calls HtmlCallbackRestyle, but there
  was no removal - and `[open]` is a presence test that matches an
  empty value (`<details open>` stores zValue="", non-NULL), so
  "close" cannot be expressed by setting. `$node attribute -remove
  NAME` (removeNodeAttribute in htmltree.c) rebuilds pAttributes
  without the entry (case-insensitive match; NULL result for the last
  attribute is valid), frees pStyle when "style" is removed, and
  restyles.
* **Click wiring stays host-side**, like :hover - the C layer only
  re-targets X events (docwinEventHandler) and never interprets
  them. `::tkhtml::details_toggle $node` (tkhtml.tcl, embedded via
  mkdefaultstyle) is the shared helper: it walks up from the clicked
  node, requires passing through a `summary` before reaching the
  `details` (so clicks on open content are ignored, return 0), and
  toggles via set/remove. Presence is tested with
  `[catch {$n attribute open}]` - no sentinel default needed.
* **Rejected design**: a dynamic-flag pseudo-class (`:open` via the
  reserved-but-unused HTML_DYNAMIC_USERFLAG). Real CSS targets
  `details[open]`, and the initial `<details open>` state would need
  a parser hook; the attribute design strictly dominates.
* **Known limitation**: bare text children of a closed details (not
  wrapped in any element) stay visible - `*:not(summary)` can only
  hide elements, and text nodes are laid out via the parent's inline
  context. Hiding them would need a details-specific skip in the
  layout child walk; deliberately not done.
* Drive-by fix: `$node property -before PROP` used objv[2] (the
  literal string "-before") as the property name; now uses the
  shifted aArg[0]. `-before`/`-after` return "" when no generated
  content exists - modern-19.6 relies on both facts.

## Test-design traps discovered while testing all this

(also see testing.md)

* The initial value of border-*-width is "medium" = 2px, not 0 -
  don't pick 2px as a test value, and prefer 'color' /
  'background-color' for match/no-match assertions.
* 'color' INHERITS - a :root color test must use background-color or
  the whole document turns the test color.
* Resize-dependent behaviour (media queries, vw) is testable under
  tcltest: `wm geometry . 400x300; update`, and after the resize give
  the restyle callback a beat: `after 200 {set ::x 1}; vwait ::x;
  update`. Restore with `wm geometry . {}` so later tests see the
  natural size.
* Synthetic wheel events to a Tk 9 Scrollbar without a preceding
  <Enter> die on an uninitialized tk::Priv(xEvents) - always
  `event generate $sb <Enter>` first (real pointers always do).
* A Tcl list whose FIRST element begins with "#" (e.g. a hex color)
  gets brace-quoted in its string representation - write the tcltest
  expectation as {{#ff0000} black ...}, or order the list so a
  non-color comes first.
