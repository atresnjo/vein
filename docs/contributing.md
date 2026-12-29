# Changing Vein

For whoever adds to Vein itself. The [README](../README.md) tells how to make an app with it, and
[How the host works](blood-host.md) has the details of the native half, [the Windows host in Blood](windows-blood-host.md) those of Windows,
and [Vein on Android](android.md) those of Android, where most of the host is Java.

Everything is [Blood](https://blood-lang.org), also the hosts for the Mac, iOS and [Windows](windows.md). An app has a `State`, a `Msg`, `view(s, mut v)` and
`on(mut s, msg, mut c)`, as `apps/counter` shows.

## Layers

| Package | What | Look |
|---|---|---|
| `vein/` | boxes, text, scrolling, layout, events, motion, overlays | the app's |
| `native/` | the system's own controls behind one API | the system's |
| `base/` | controls with behaviour, keyboard, focus and accessibility, each part styled by the app | the app's |
| `host/` | thin: applies operations and reports events. No app logic, and nothing that `vein/` can decide | |

Good ones to read first: `base/press.blood`, `base/switch.blood`, and `native/slider.blood` with
`host/mac/native/slider.blood` and `host/ios/native/slider.blood`.

## How a frame comes about

- An event runs `view` once more with the event in hand. The node it belongs to queues a message with `v.send(msg)`; no
  handler is ever stored. Then `on` changes the state, and one new frame is described, laid out and compared with the last.
- **A frame that changes nothing allocates nothing.** In `view`, borrow instead of building strings, vectors or maps, use
  `text_bytes`, or write into the frame. Take text as `str`, and make structs that are passed to components `Copy`.
- `v.local()` and `v.remember(l)` are a small memory for each node: open or closed, the highlighted row, where a drag
  began. What belongs to the app stays in its `State`. `remember` works only while an event is answered.
- `v.on_last { mut v => … }` gives facets to the leaf described last, or reads its events.

## Between `vein/` and the host

`host/shared/plug.blood` has the host's side of all of these. A host file registers what it offers in its `load`. On Windows
`host/win/blood.blood` has it, in Blood's way of writing: `host.on_facet`, `emit`, `on_native`, `on_call`, `reply`, `on_source`, `on_kind`.

| | In Blood of `vein/`, `native/`, `base/` | In the host |
|---|---|---|
| A rare property of a node | `v.facet(here(v), ID) { mut o => put_… }` (`vein/facet.blood`) | `VeinOnFacet(id, block)` |
| An event of your own | `if v.hears(CODE) { … v.ev_b … v.ev_body.view_of() }` | `VeinEmit(slot, code, b, body)` |
| A native view | `v.native(key, "name", style) { mut b => put_… }` | `VeinOnNative(name, class)`, a class that adopts `VeinNative` |
| A service | `c.call("name", args, .Msg)`, `c.tell`, `v.tell` | `VeinOnCall(name, block)`, answered with `VeinReply` |
| A source: a timer, a socket, a sensor | `v.listen(key, "name", args) { code, bytes => .Msg }` | `VeinOnSource(name, block)` |
| An overlay, a window | `v.overlay`, `v.window` | `VeinOnKind(kind, class)`, a class that adopts `VeinHolder` |

Both sides read and write the same fields in the same order.

**Ids.** A component's own facets have ids from 100 (`FACET_OWN`) to 1023, and its events have codes from 1000 (`ON_OWN`). Nothing
stops two components from taking the same one, so search `vein/`, `base/`, `native/`, `plot/`, `system/`, `desktop/`,
`mobile/` and `host/` for the number first.

## Rules

- Views are touched on the main thread only. No cycles of strong references; observers and timers end in `veinGone`.
- Respect Reduce Motion.
- Write views for left to right and never swap sides yourself; `Style.dir` turns them. `v.ltr(style)` or `dir: .Ltr` is for what
  stays left to right. [Views from right to left](direction.md) has the whole rule.
- Words that a component says by itself can be replaced by the app, and those of the host are translated:
  [Texts in several languages](translations.md).
- Use the system's public API only.
- Names are short. `///` on public things says what they do in plain words. No comment repeats the code.

## Traps of the compiler

Seen with Blood 0.0.23:

- A `view str` field of a struct cannot have a literal as its default (`= ""`). Give it a function, as `base.no_words()`.
- In a function with type parameters, as most components are, `blood check` misses that one, and even a build only finds it
  once something uses the function. So use every new component in the Gallery, and build that.
- Functions that take a block are `@inline`. Such a function cannot hand its block on as it is: write `inner({ k => f(k) })`,
  not `inner(f)`. Blood 0.0.26 takes both.
- The name in `if x is .Some(it)` is a copy that cannot be changed: `let mine = it` first.

`blood guide` tells about the language, and `blood check base` checks one package.

## Before a change goes in

```sh
bin/vein host                   # checks the host for every system and runs its tests, in some seconds
bin/vein build gallery          # finds what a check does not, such as a missing symbol
bin/vein build gallery --ios
bin/vein build gallery --windows   # after a change to host/win, also with --x64
bin/vein build gallery --android   # after a change to host/android, jvm or what vein/ asks of a host
bin/vein build gallery --linux     # after a change to host/linux, gtk or what vein/ asks of a host, also with --x64
bin/vein test                   # logic without a window; tests are in *_tests.blood beside the code, and
                                # vein.Probe tests an interface there (docs/ui-tests.md)
bin/vein check                  # the Gallery off the screen, page by page; --ios for the simulator
```

What users can see gets a place on a page of `apps/gallery`. A new page is listed in `PAGES` in `apps/gallery/gallery.blood`
and needs a line in `apps/gallery/checks`. The subject of a commit names the area first: `Lists: what changed`.
