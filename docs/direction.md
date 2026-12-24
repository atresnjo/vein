# Right to left

A view written for left to right is right in both directions. Its author never swaps sides; an app says once which way
it runs.

## For an app

```blood
v.col("root", vein.Style { h: .Fill, dir: .User }) { mut v => .. }
```

- `Style.dir` is the direction of what is **in** a view: `.Inherit` (the default), `.Ltr`, `.Rtl`, or `.User`, which is how
  the user's first language is written. Children inherit it, it may change with any frame, and `.User` follows a change
  of language by itself, the user's or the app's own (`i18n.set_language`).
- Without it an app runs left to right, as it always did, also on a device set to Arabic. So a right-to-left app is
  asked for: translate the words ([translations.md](translations.md)), then set `.User` on the outermost view.
- An overlay, a sheet and a window start with the direction of the view that describes them.
- Text finds the direction of each paragraph by its own first letter. The direction of the view says on which side it
  stands, and where an empty field has its caret.

## The rule

Blood counts from the side a container starts from. In one that runs right to left everything called left, `l`, `x`,
`.Start`, `PIN_L`, `Side.Left`, `.Left` or `"left"` is on the right:

| | |
|---|---|
| Layout | rows, wrapping, grids, `align`, `justify`, `text_align`, `pad`, margins, pins, borders, corners |
| Grids, sizes | the columns of `View.tracks` and `Cell.col`, `x` of `on_size`, the sides of `clip_to`, the lean of `skew` |
| Overlays | `side`, `align`, anchors, the way submenus open, drawers |
| Scrolling | position 0 is the right end; `scroll_to`, `ScrollAt`, snapping, sticky headers, swipe actions, swiping back; on the Mac the scroller is on the left, which AppKit leaves to the app's language and Vein turns itself |
| Pointer | `Pointer.x`, `dx`, `vx`, drags, pinches, drops, carets, hit slop |
| Keys | in `View.keys` `"left"` is the arrow toward the start: the right one |
| Motion | `Transform.x`, `ox` and `turn_y`, in drives and presence too |
| VoiceOver | columns and order go with what is drawn |

The sides are swapped in one place, on the way to and from the host: `vein/direction.blood`, after layout. Facets with
sides in them and events with an x are turned where Blood writes and reads them. The hosts know only left and right, and
hear of a direction for what the system draws or scrolls itself (facet 420, `veinDirection:`).

A view's own place goes by the container it is in; what is in it, its padding, borders, corners, keys and pointer, by
its own `dir`. `transform` moves the view, so it goes by the container around it.

## For the author of a control

- Write it for left to right and leave `dir` alone. **Do not swap anything**: that would do it twice.
- `v.rtl()` tells the direction, for what cannot turn by itself:
  - a canvas, a shader and a gradient draw as told. `v.across()` is the angle of a gradient from start to end.
  - symbols: name them `chevron.forward`, `arrow.backward` and they turn. A control whose look must not depend on the
    device's language asks for `base.chevron_on(v)`. `chevron.right` always points right.
  - an upright slider gets `"left"` for the right arrow, which still raises it (`base/slider.blood`).
- `v.rtl_around()` is the same for the container the view is in.
- What always runs left to right gets `dir: .Ltr`: code, charts, maps, players. `v.ltr(style)` gives that to a
  style and keeps its padding and alignment on the side they are on around it: a code of six cells, a time, an address.
  Put content of the app's inside back with `dir: .Rtl`, if `v.rtl()` was true outside.
- `v.env.safe` is by left and right. In padding and pins use `v.safe()`.
- Bytes you read yourself from `v.ev_body` are the host's: turn an x with the width beside it, `if v.rtl() { x = w - x }`.
  The same goes for facets and native arguments you write yourself.
- A native view that draws or scrolls answers `veinDirection:` (`host/shared/direction.blood`). System controls are told for you.

## Nothing to pay

A frame remembers whether anything in it runs right to left (`Frame.turned`). Without it `mirror` is not called, facet 420
is not written, and `rtl_around` answers at once. What is left is a bool a node takes from its parent.

## What stays

Code and code editors, diffs, charts and their axes, times, codes, numbers being typed, hex colors, pictures
and canvases, shadows, clockwise turns, the keys of menu items and `View.command`. A Mac window's buttons stay on
the left, and its toolbar goes by the system's language.
