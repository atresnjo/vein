# Vein on Linux

The Linux host is `host/linux`, beside those for the Mac, iOS, Windows and Android, and speaks the same protocol. All of it is
Blood, which calls the C interfaces of GLib, GTK 4, GSK, Pango and Cairo itself: there is no C or C++ in it. This is for whoever
changes it or adds a part. How to build, run, test and package an app for Linux is in [linux-build.md](linux-build.md).

> **Young.** The core stands; what is not done yet says so once, in the log, as `vein: not on Linux yet: …`, and goes on.

## The toolkit: GTK 4

GTK 4 (4.14 or newer, as in Ubuntu 24.04), for these reasons:

- **It fits Vein's nodes.** Each node is a widget of its own, a `VeinView`, placed at the frame the app's Blood laid out and
  drawn into GSK's render nodes. The app decides the layout, GTK only applies it: no layout of GTK's own runs against Vein's.
- **What a desktop expects comes with it**: text fields and input methods, the clipboard, drag and drop, file dialogs through the
  desktop's portals, accessibility through AT-SPI, light and dark, the scale of the screen, Wayland and X11 alike, a touchpad's
  smooth and kinetic scrolling.
- **The rest of the desktop is built on it**: WebKitGTK 6 for web pages and GStreamer for media plug into the same widgets.
- Qt would mean C++ at every call, which Blood cannot make. Drawing everything ourselves, as on Windows, would mean doing all of
  the above again.

| Library | For | Needed by |
|---|---|---|
| GTK 4, GDK, GSK | windows, widgets, input, drawing | every app |
| GLib, GObject, GIO | the main loop, objects, files, settings, portals | every app |
| Pango, PangoCairo | text | every app |
| Cairo | pictures, canvases | every app |
| WebKitGTK 6 | web views | only an app that shows one: loaded at the first call |
| GStreamer | sound, video, recording | only an app that plays or records: loaded at the first call |
| libsecret | secrets | only an app that keeps some: loaded at the first call |

A library that only some apps need is never linked into all of them, and yet its functions are declared and called as all others: the link puts a
few instructions in their place that load it at the first call. Ask `vein_has_webkit()` and the like before. See [Libraries](linux-build.md#libraries).

## What is where

| Place | What | Whose |
|---|---|---|
| `gtk/` | the bridge, package and namespace `gtk`: the C functions, structs and constants of the libraries, callbacks (`gtk.Fn`), the state of the process (`gtk.Fixed`, `gtk.Table`, `gtk.Buffer`) | all; one line per function |
| `gtk/rt.blood` | glibc, `gtk.Obj`, `gtk.Kit`, `gtk.log`, `gtk.z` | core |
| `gtk/glib.blood`, `gtk.blood`, `gsk.blood` | GLib, GObject and GIO; GTK and GDK; GSK and graphene | core, and whoever needs a line more |
| `gtk/pango.blood`, `gtk/cairo.blood` | Pango; Cairo | text; drawing |
| `gtk/text.blood` | what the text part calls of Pango, Cairo, GTK, GLib, fontconfig and Enchant, with addresses as `u64`, and its own exports; in `gtk.Kit` as `gtk.Text` | text |
| `host/linux/api.blood` | `host.linux.All`, the app's functions (`App`), the shapes of what parts register (`Hooks`, `Run`), the host's own kinds | core |
| `host/linux/bridge.blood` | `host.Reader`, `host.Color`, `host.Paint`, `host.Text`, `host.log`, `vein_function` | core |
| `host/linux/main.blood` | `vein_main`, the start | core |
| `host/linux/loop.blood` | the protocol: events out, operations in | core |
| `host/linux/plug.blood` | what parts register for: facets, kinds, components, calls, sources; readers of fields | core |
| `host/linux/node.blood`, `view.blood` | nodes by slot, and `VeinView`, the widget of every box | core |
| `host/linux/about.blood` | who the app is: `about.value("id")` and the others of `app.conf` beside the program, and its folder | build |
| `host/linux/script.blood` | `VEIN_SCRIPT`, which `bin/vein check` drives an app with; a part adds a verb with `script.on_verb` | build |
| `host/linux/window.blood` | the main window, windows of `View.window` (facet 17, `ON_WINDOW`), `window act`, `place` and `rect`, full screen | core |
| `host/linux/pointer.blood` | presses, taps, double clicks, drags, holds, hovering, cursors; `ON_POINTER` (facets 5, 14, 16, 110, 111, 401) | core |
| `host/linux/scroll.blood` | scroll views: the wheel, the touchpad and its glide, `OP_SCROLL_TO`, the service `scroll`, stops, insets and the rest of facet 12, headers that stick (211), the bar, `EV_SCROLL`, what the keyboard focuses brought into sight | core |
| `host/linux/swipe.blood` | rows that slide sideways under two fingers to show their actions (facet 212, `ON_SWIPE`) | core |
| `host/linux/inside.blood`, `gesture.blood` | a press or the focus anywhere inside a container (facets 640, 641); pinch and turn (112, 113) | core |
| `host/linux/keys.blood`, `focus.blood` | shortcuts (facets 4 and 400, Ctrl as the main key), typed text, Tab, focus stops and traps (facet 3), `ON_FOCUS` | core |
| `host/linux/extent.blood` | `base.extent` (facet 410): a view hears its own size once it is laid out, for charts, docks and sheets | drawing |
| `host/linux/looks.blood` | tells `draw/box.blood` when the pointer or the focus changed what state a node is in | core |
| `host/linux/color.blood`, `look.blood`, `env.blood` | vein's system colors as Adwaita has them; light or dark, the text scale and less motion from the desktop; the environment's bytes | core |
| `host/linux/time.blood` | `OP_AFTER`, frames of the clock | core |
| `host/linux/text/` | measuring, drawing and editing text: `measure.blood` has the `vein_host_*` exports, `text.blood` the text nodes | text |
| `host/linux/draw/` | how nodes are drawn: fills, borders, corners, gradients, shadows, filters, materials, masks, transforms; canvases, plots, shaders, motion, zoom; see [Drawing](#drawing) | drawing |
| `host/linux/picture/` | pictures and animations, SVG, PDF, symbols: loading, keeping and drawing them | drawing |
| `host/linux/system/` | `ops.blood` answers the operations of the protocol for files, programs, links, the clipboard; and the services | system |
| `host/linux/update/` | The updates of an app its user installed: `update.blood` fetches and unpacks, `home.blood` tries the new version and goes back when it does not start ([linux-build.md](linux-build.md#updates)) | build |
| `host/linux/media/` | web views, video, sound, recording, camera, map, location, speech | media |
| `host/linux/overlay/` | overlays and sheets in a layer above each window (`layer.blood`, `place.blood`), or in popovers that may leave it (`popup.blood`); what closes them, the focus they take and give back; the menu bar, commands, context menus, the menus of texts and `native.held` as GTK's menus (`menu.blood`, `held.blood`) | overlays |
| `host/linux/native/` | the components of `native/` as GTK's own widgets, the kinds `K_BUTTON`, `K_SWITCH`, `K_SEGMENTS`, `K_SPINNER` and `K_TABS`; navigation (`VeinNav`: stacks, tabs, split views) and the toolbar in the window's `GtkHeaderBar`. One namespace, `host.linux.native`; `c.blood` has `gtk.Ui` | controls |
| `host/linux/term/` | the terminal (`view.blood`, `ink.blood`, on the model of `host/win/term`) and the programs of `system.spawn`, with pipes or a pseudo terminal (`process.blood`) | terminal |
| `host/linux/drop/` | rows of a list dragged to another place (`lift.blood`, facet 210); files into the app and out of it (`files.blood`, facets 13 and 230), and what parts take themselves (`take`) | drag and drop |
| `host/linux/<part>/use/NAME.blood`, `NAME_….blood` | the same, only in apps that name `NAME` in `USES` | the part's |
| `tools/linux/host.sh` | puts the package `host` for Linux together and builds it (`stage_linux`, `linux_host`) | core |

The core owns `gtk/rt.blood`, `glib.blood`, `gtk.blood` and `gsk.blood` and the files of `host/linux` itself. A part adds lines to the
lists in `gtk/` where it needs them, each at its place in the alphabet: a change of a few lines that rebases well. A part keeps to its own
folder; what it needs of the core is a small commit of its own.

## The package and the start

`host` is one package for Linux, as for the other systems: `stage_linux` puts `gtk/`, `host/linux` and the parts an app names in `USES`
together in `build/…`, adds `host/consts.blood` (the `pub const`s of `host/shared/api.blood`, which `vein/` and the host share) and writes
`host/load.blood`. It is built for `aarch64-unknown-linux-gnu` or `x86_64-unknown-linux-gnu` as a static library with a runtime of its
own (`--rt-prefix vein_hostrt`); the app's Blood is another (`--rt-prefix vein_app`). Both are linked into one program on Linux, with
the libraries of `tools/linux/libs`, and `-Wl,-u,vein_main -Wl,--defsym=main=vein_main`: Blood keeps the name `main`, so the program begins at
`vein_main`. `vein_ground`, 64 zeros the state of the process lives in, is assembled from `ground.s`, which `linux_host` writes.

`vein_main` (`host/linux/main.blood`) runs `host.load()`, which calls the `pub fn load()` of every file, `host/linux/base.blood` first and then
the others in the order of their paths; then `gtk_init`, the main window, and GLib's main loop. A file of a part has a `load` too; it is in
an app as long as its file is staged, and a file under `use/` only when the app names it.

`bin/vein host` checks the Linux host with the others, on the Mac.

## A part registers

In its `load`, with closures that capture nothing (their arguments bring what they need), made into addresses by `host.linux.Hooks`:

```blood
namespace host.linux.system.clipboard

pub fn load() needs { host.linux.All, std.Unsafe } {
    host.linux.plug.on_call("clipboard.read", host.linux.Hooks.call({ request, move r => read(request, r) }))
}
fn read(request: u32, r: host.Reader) needs { host.linux.All, std.Unsafe } {
    …
    host.linux.loop.reply_text(request, 0, text)
}
```

| What | Register | Answer or tell |
|---|---|---|
| A facet: a rare property of a node | `plug.on_facet(id, Hooks.facet({ slot, view, move r => … }))` | |
| A component, `v.native(…, "name", …)` | `plug.on_native("name", plug.Component { made, set, size, gone })` | `made` gives the widget |
| A service, `c.call("name", …)` | `plug.on_call("name", Hooks.call({ request, move r => … }))` | `loop.reply(request, status, bytes)` once |
| A source, `v.listen(…, "name", …)` | `plug.on_source("name", plug.Source { start, gone })` | `loop.emit(slot, code, b, bytes)` until `gone` |
| A kind of node of its own: a window, an overlay, a sheet | `plug.on_kind(kind, Hooks.kind({ slot, kind => … }))` | the widget its children go into |
| The words or the value of a node of a kind | `plug.on_text(kind, …)`, `plug.on_value(kind, …)` | |
| Drawing into a node's view | `view.on_draw(slot, Hooks.draw({ slot, view, snapshot, w, h => … }))`, 0 to stop | |
| The color of words and lines in a look | `draw.box.tint(slot)`, none when no look around them has one | the node's own color stands without |
| Frames of the clock | `time.frames(Hooks.tick({ micros => … }))`, `time.stop_frames()` | one part at a time; a node's next frame: `draw.frames.next(WHO, slot)`, a `WHO` for each part |
| After the batch is applied | `plug.after_commit(Hooks.slot({ slot => … }), slot)` | |
| Keys before the app's shortcuts, while the node has the focus | `keys.on_own(slot, Hooks.key({ slot, keyval, keycode, state => … }))`, 0 to stop | true: the key goes on to the node's widget, and to nobody else |
| Motion | `plug.on_frame`, `plug.on_paint`, `plug.on_remove` | |

The fields are read in the order Blood's `put_*` wrote them: `plug.int(mut r)`, `float`, `flag`, `color`, `text`, `bytes`, `run`. Take a copy
first: `let a = r`. What nobody registered is said once (`plug.not_yet`) and answered quietly: a component is an empty box, a service answers
127, a source never reports.

## How a view is drawn

- Every box is a `VeinView`, a subclass of `GtkWidget` that `host/linux/view.blood` registers with GObject at the start: it writes its own
  `snapshot`, `size_allocate`, `measure` and `dispose` into the class (the places are in `gtk/gtk.blood`, for GTK 4 on 64 bits).
- The main window's child is the root view, slot 0. A node goes into the view of its parent (`gtk_widget_set_parent`), in the order of
  `OP_ORDER`. Every widget in the tree knows its slot: `host.linux.view.mark` and `slot_of`.
- `size_allocate` places each child at its frame, in points, less how far its parent is scrolled. GTK's lengths are points; the scale of
  the screen is GTK's affair, and `host.linux.env.density()` says it for pictures.
- `snapshot` draws the paint (fill, rounded corners, opacity), then what a part drew for the slot (`on_draw`: text, a picture, a canvas),
  then the children, cut at the rounded edge when the node clips, then the border.
- A widget of a part (a text field, a web view) is a child like any other and is placed the same way.

## Drawing

`draw/box.blood` draws every node, in this order: what is behind it (a material, a blend), its shadow, fill, gradients and shader, what a
part drew, the children, a border, all of it under its opacity, filter and mask. It draws with nodes of GSK; only canvases, plots, symbols and
borders that are dashed or bent go by way of Cairo.

| File | What |
|---|---|
| `draw/api.blood`, `gl.blood` | the C of GTK, GSK and Cairo that only drawing needs; OpenGL by GTK's own libepoxy |
| `draw/box.blood`, `paint.blood`, `tone.blood`, `blur.blood`, `words.blood` | a node's decoration and its looks for hover, press and focus (facets 1, 8, 200 to 206, 610 to 612); the fills and edges it is made of |
| `draw/place.blood` | where a node is drawn, as the transform its widget is placed with; what lies below one that looks through (`below`) |
| `draw/frames.blood` | the next frame, for whoever moves something |
| `draw/moving.blood`, `driving.blood`, `leaving.blood` | motion (facets 6, 11, 130, 131, 412), what a clock, a scroll view or a drag moves (15, 413), nodes on their way out |
| `draw/over.blood` | covers, exits and materials of overlays and sheets, and what comes and goes through a shader (411, 601) |
| `draw/zoom.blood` | scroll views that zoom (600) |
| `draw/canvas.blood`, `canvas_node.blood`, `pen.blood`, `reader.blood` | canvases, and their shapes on the way (208) |
| `draw/plot.blood`, `plot_node.blood`, `shade.blood` | charts; the fields of color pickers |
| `draw/glsl.blood`, `shader.blood`, `shaded.blood`, `fill.blood`, `effect.blood` | the apps' shaders: from Metal's language to OpenGL's, their programs, a node's fill (207), effects over nodes and windows (603) |
| `picture/` | `loading.blood` and `web.blood` get pictures, `decode.blood` and `gif.blood` read them, `image.blood` and `icon.blood` are the nodes, `symbol.blood` draws symbols |

- **The numbers are shared with Windows.** What a gradient, a spring, a chart or a symbol comes to is worked out by files of `host/win` that
  call nothing of Windows. `tools/linux/shared` names them, and the package for Linux takes them as they are, under their own names
  (`host.win.draw.gradient`). A file listed there must stay free of Windows' calls; those go into a neighbour whose name ends in `_win`.
- **State that is not `Copy`** is in a `host.win.code.kept.Kept`, one for each slot: `read`, `edit`, `drop`. Nothing in an open one may call back into it.
- **While GTK draws, nothing is told to the app**, for that would change the tree being drawn: `g_idle_add` tells it after.
- **What looks through** (a material, a blend, a shader that reads its background) draws what is below it once more, from the window's ground up
  to itself: `place.below(slot, reach)`, only what comes within `reach`. It is drawn again when something there changed, which `place.begins`
  finds out as the window begins to draw: so ask for a redraw by `node.redraw`, not of GTK. `place.looks_through` says who looks through.
- **A shader** is compiled the first time it is seen, by OpenGL 3.3 or OpenGL ES 3. Without OpenGL, or with a source that does not compile, the node
  shows without it, and the log says why once. One that nobody sees, or that is paused, asks for no frames.
- **With less motion** (`draw.frames.reduced()`) what would move fades, and loops and shaders by the clock hold still.
- **A page that comes or goes through a shader**: the stack (`native/nav.blood`) calls `draw.over.had(stack, picture)` and
  `draw.over.pass(page, stack, back)` in place of a motion of its own, and draws by way of `draw.over.through` while `draw.over.passing(stack)`.
- **PDF** needs Poppler, which is under the GPL: an app has it when its `vein.conf` says `LINUX_PDF=poppler`, else a PDF does not load.
- **Not here**: a material that shows the desktop behind the window, which GTK has no way to; and most symbols are one layer, so a palette gives
  them one color, as on Windows.

## Threads and lifetime

- Everything runs on GTK's main thread. An event goes to the app's Blood at once (`loop.event`), and the operations it answers are applied
  before the handler returns. A part that works on another thread comes back with `g_idle_add`.
- The app's Blood runs beside the host's with a runtime of its own; nothing goes from one to the other but `vein_open`, `vein_send`,
  `vein_take` and the `vein_host_*` exports.
- A GObject the host keeps past the call it came in is a reference of ours: `gtk.keep(o)` (which sinks a floating one) gives a `u64` to put
  in a `Fixed` or a `Table`, `gtk.let_go` gives it back. `Option<gtk.Obj>` holds nothing.
- A node's widget is kept by its node: `OP_REMOVE` takes it out of its parent, forgets the nodes of all in it, and lets go. A `VeinView` that
  goes takes its children out first.
- `gtk.Fixed`, `gtk.Table` and `gtk.Buffer` are the values of the process, zeros at first, named after their file: `gtk.fixed("linux.node.all")`.

## Calling C

```blood
gtk.Gtk.gtk_window_set_title(w, gtk.z(title))
let id = gtk.connect(w, "close-request", gtk.Fn.i_uu({ _w, _data => closing() }), 0)
let _ = gtk.GLib.g_timeout_add(ms, gtk.Fn.i_u({ data => fired(data) }), request.to_u64())
```

- Declarations have C's names and sit in the list of their library, at their place in the alphabet. A pointer is `Option<gtk.Obj>`, a
  function, user data or plain memory `u64`, `gboolean` and `int` `i32`, `GType` `u64`, a struct passed by address `@ptr x: [gtk.Rect]`
  called with an array of one, a C string `std.ffi.CStr` for a literal or `@ptr s: [u8]` for `gtk.z(text)`, an `int *` written to `mut n: i32`.
- A callback is a closure that captures nothing, made into an address by `gtk.Fn`; its letters are what comes back and the arguments. A
  shape that is missing is added there.
- A function of a library loaded later is declared the same way: [Libraries](linux-build.md#libraries). Only a variable of such a library needs `dlsym`.

## Seeing what is there

`VEIN_OUTLINES=1` draws the edge of every view: red boxes, blue texts, green scroll views. What nobody registered yet is said once in the
log, `vein: not on Linux yet: facet 206`, and the app goes on.

## Texts, and what other parts ask of them

The text part (`host/linux/text/`) answers for text nodes, fields and areas, and the code editor. Two parts build on it.

**Menus of texts** are the overlays part's: it shows the popover, the text part says what is in it.
`host/linux/text/acts.blood` has the interface:

- The overlays register what opens a menu: `host.linux.text.acts.on_menu(host.linux.Hooks.call({ _, move r => … }))`. Its fields, read
  with `plug`: the slot, `x` and `y` in the slot's view, whether a key asked for it (1) or the pointer (0), and the link under the
  pointer (`plug.text`, "" for none). A text node asks on a press of the menu's button. The code editor asks after its app has heard of
  the press, and only if the app shows no menu of its own.
- The entries are `text::Act`s, numbered as `host.Act_*`: Undo 0, Redo 1, Cut 2, Copy 3, Paste 4, Delete 5, Select All 6.
  `acts.can(slot, act)` says whether one does something now; `acts.act(slot, act)` does it. Both work for text nodes, fields and areas,
  and code editors.
- Fields and areas are `GtkText` and `GtkTextView` and show GTK's own menu until the overlays give them theirs.

**Assistive technology** reads text nodes through `host/linux/text/reads.blood`:

- `is_text`, `words`, `selectable`, `selection`, `select`, `boxes(from, to)`, `at(x, y)`, `line(at)`, `links`, `follow(n)`.
- Places are bytes of the words. Boxes are points in the node's view.
- Fields and areas are GTK widgets and speak through GTK's own accessibility.
- A code editor's view has the data `vein-edits`; `code_value(slot)` gives its text.

## Names and roles for assistive technology

A screen reader gets the tree over AT-SPI, from GTK. `host/linux/access/` keeps it: from the nodes and their facets (2, 180 to 188) it
works out which are elements, by the rules of `host/win/access/said.blood` and `roles.blood`, and answers GTK's own questions for
the parent, the first child, the next one and the place of a widget. Nothing is worked out before somebody listens.

| What a part has | What it does |
|---|---|
| a view (`VeinView`) whose app says what it is | nothing: roles, names, values, states and actions come with the facets |
| a view that draws what only it knows, a level or a chart | `access.tree.tells(slot, Hooks.slot(…))`; asked, it answers `access.tree.tell(About { role, name, value, … })`. `access.tree.changed()` when that is another now |
| a widget of GTK's inside a node's view | `access.shape.face(slot, widget)`: that widget is the node's element, and gets the names and states of the node |
| such a widget that has no role in GTK, or the wrong one | `access.shape.made_as(widget, role)` right after it is made; GTK keeps a role once it is asked for |
| a view that draws a text of its own, a terminal or an editor | its view from `view.make_text(slot)`, then `access.words.reads(slot, role, Hooks.slot(…))`; asked, it answers `access.words.read(text, anchor, caret, locked)`, or `read_units` for UTF-16. What was typed, deleted and selected since is found and told |
| something that happened and shows nowhere | the app's service `announce`; from the host, `access.live.say(words, soon)` |

- Do not call `gtk_accessible_update_*` for a node's view or its face: `access/put.blood` tells GTK, and only what changed.
- `bin/vein script` with `ax FILE` writes the tree as a screen reader gets it. Look at it once a part is done.
- The links in a text node are elements of their own, small widgets that draw nothing (`access/piece.blood`); following one is pressing it.
- A field for a password is a `GtkPasswordEntry`, whose letters reach nobody as they are: GTK's own tells them, so ours answers in dots.
- Overlays need nothing: they are read after the window's own nodes, and under one that is modal it is all there is.

GTK 4.14 does not tell assistive technology these, so Vein cannot on Linux:

- Tables as tables: there is no `Table` interface. Rows and cells are there, each with its place (`rowindextext`, `colindextext`).
- The level of a heading or of a tree's row, and which of how many an element is.
- A value that is words for what is no slider, progress or the like: it is the first part of the description.
- The name of a button for another action than the press as the app gives it: the action is there, with a full stop after its name.
- Setting the caret, selecting or scrolling to a place in a text, and moving the focus, by assistive technology.
- Where a character of a text is on the screen: GTK asks for that from 4.16 on.
- A node that takes no keys cannot be gone to (`access-focus`): what it says is read aloud instead.

**The user's settings** reach the app while it runs: less motion from `gtk-enable-animations` (GNOME's `enable-animations`), more contrast from
the portal's `contrast` or a theme of high contrast, the size of text from `gtk-xft-dpi` (`text-scaling-factor`), and whether a screen reader is on
from `org.a11y.Status`. X11 has them only with a desktop's settings daemon. As on the other systems, a text grows if it has a `Type`.

**Trying a screen reader** needs no sound: `apt-get install orca python3-pyatspi` in the box, start the app on X11 (`VEIN_X11=1`), as Orca wants
its keyboard, and beside it `orca --replace --debug-file=/tmp/orca.log`. After some `act --x11 key Tab`, the lines with `SPEECH OUTPUT` are what it said.

**What the editors carry** (`host/linux/text/carry.blood`): the rich text editor copies and pastes its own form, HTML, text, files and
pictures (a picture is written to a file first), and both editors drag their selection out and take what is dropped, by GDK's clipboards
and drags, as host/win/drop does on Windows. Spelling is Enchant's (`spell.blood`), for areas and the rich text editor. `VEIN_TEXT_TIMES=1`
logs every two seconds how long the editors took to handle keys, draw, settle and scroll.
Pictures among the words of a text (`attached.blood`) come from the loading of `picture/`, and the core measures again once one is there.

**What the core has for them**: a view a part places itself, as the rich text editor does the views of its atoms, has the data
`vein-places` (a `Hooks.slot`): `OP_FRAME` then gives it only its size, and the hook hears when that changed. `plug.on_scrolled` tells a part
that a scroll view moved what is in it, for a view taller than its window that draws only what shows. `pointer.button_down` says whether a
button is down, which GDK's state of the pointer does not on Wayland; a menu waits for it to come up.
A box that hears of nothing is not there for the pointer (`pointer.there`, which our views answer GTK's `contains` with), as on the Mac: what is
behind it gets the press. Texts, icons and canvases still are, as GTK finds what is at a point for a screen reader the same way.

## Where the others stand

| Part | Folder | Begins with |
|---|---|---|
| Build | `tools/linux/`, `bin/vein`, docs/linux-build.md | `--linux` for `build`, `run`, `package`, `test`, `check`; the container with a virtual display |
| Text | `host/linux/text/` | `measure.blood` with Pango; drawing text nodes with `view.on_draw`; text fields as GTK's own |
| Drawing | `host/linux/draw/`, `host/linux/picture/` | see [Drawing](#drawing) |
| Accessibility | `host/linux/access/` | the section above; `tree.blood` finds the elements, `shape.blood` answers GTK, `put.blood` tells it |
| System | `host/linux/system/` | `ops.blood`, then the services by `on_call`; see [The desktop and its services](#the-desktop-and-its-services) |
| Media | `host/linux/media/` | see [Web, video, sound, camera, map, place and voice](#web-video-sound-camera-map-place-and-voice) |
| Overlays | `host/linux/overlay/` | a layer of no node's, last in each root view; popovers without `autohide` unless the user just opened one, which then takes the keyboard; menus at the pointer once the press ends |
| Controls | `host/linux/native/` | each control GTK's own, measured by a widget of it that is never shown; what the user does is told, and the control shows the app's value again |
| Terminal | `host/linux/term/` | `term` by `on_native`, facet 570; the source `program` and the calls `program.*` |
| Drag and drop | `host/linux/drop/` | facets 13, 210 and 230; the rows it drags are moved by `host.linux.scroll.shift` |

## The terminal and drag and drop

**The terminal** draws what `host/win/term/term.blood` keeps of Blood's screen: the same model on Windows and Linux. Each character is put at
its own cells as GSK text nodes, rows of ASCII from a table of glyphs made once for each face, others shaped by Pango with the fonts that have
their characters; what a row is drawn with is kept while it shows, so that output that scrolls only shapes the rows that are new. The keys
are the terminal's before the app's shortcuts (`keys.on_own`): Ctrl+C goes to the program unless something is selected, Ctrl+Shift+C and V copy
and paste, as do Ctrl+Insert and Shift+Insert, and Ctrl+V goes to the program, as in the terminals of Linux. Shift with Page Up, Page Down,
Home and End scrolls what is kept. What is selected is the primary selection, which the middle button pastes, and Ctrl with a click opens
the link under the pointer. Input methods compose at the cursor (GTK's `GtkIMMulticontext`).

**Programs** (`system.spawn`) start with `posix_spawn` in a session of their own, with pipes or a pseudo terminal; a guard ends the session
when the app dies. What they write is read when nothing else waits, so that frames come first while a program writes fast.

**Dragging** a row of a list (`List.reorder`) is the list's once the mouse moved it 4 points along: a drag gesture of the list's view in the
capture phase takes the press, the row is drawn on the list's ground with a shadow, the others make room, and near the edges the list
scrolls on. Files come in from other apps through a `GtkDropTarget` that also takes a picture or a text, written to a file of the app's first;
files go out through a `GtkDragSource` with the node as their picture. Sortable lists and grids, trees and dock tabs are Blood's, on the
pointer's drags. Selected text drags in and out of fields and areas as GTK's own. A list that runs sideways scrolls on sideways.

**A dock's tab torn off** (facet 522, `tear.blood`): the tab follows the pointer as Blood draws it, inside the window; a controller of the window
in the capture phase hears first where the main button goes up, and a tab let go outside the area over no group is `DockAsk.Outside` with
that point. On X11 it is the screen's, in points, as on the Mac and Windows. Wayland tells an app nothing of where its windows are and lets
it place none: there the point is the one from the window's top left (which may lie outside it), and the desktop places the window the app
opens. Escape ends the drag, also with nothing focused (`keys.tell_from` from the tab).

**The terminal's menu**, by the right button or the Menu key: Open Link and Copy Link for a link under the pointer, Copy and Paste with the
keys of a terminal, Select All. It is shown by the overlays' `host.linux.overlay.menu.popup(model, view, x, y)`, with actions of a group
`term` of its own on the window. A terminal the app gave a menu of its own (`View.menu`) shows the app's instead.

### What a part takes itself

- `host.linux.drop.files.take(slot, view, code)`: from now on the view takes what is dropped on it itself; 0 stops it. `code` is a
  `host.linux.Hooks.call`. Its request is the phase, `ENTER` 0, `MOVE` 1, `LEAVE` 2 or `DROP` 3, and its fields, read with `plug`: the slot
  (`int`), x and y in the view (`float`), whether they are files (`flag`), and the text (`text`): the paths with a line between them, or the
  words. A picture from another app is a file written first. Every kind is taken; files that the app wants of the node (facet 13) go to the
  app instead.

The code editor and the rich text editor carry more than words, as on Windows: `host/linux/text/carry.blood` copies, pastes, drags out
and takes their own form, HTML, text, files and pictures, and moves text within an editor.
The terminal takes its drops by `take` and types them.

## The desktop and its services

`host/linux/system/` has a file for each: `kit.blood` is what they share (memory in `Fixed`s, threads for the disk, those who listen, D-Bus with
values written as GLib writes them), `portal.blood` asks the desktop's portal. Nothing here waits on the main thread but calls to the bus that
are answered at once. What another program answers may be anything: `kit.child`, `text_at` and the like answer nothing for what is of another kind,
where GLib would end the app. A service that this desktop has not answers `Unsupported` with words that say what is missing; an app shows them or hides
the button.

| What | How | Where it is missing |
|---|---|---|
| Files | `~/.local/share/ID` (`$XDG_DATA_HOME`), `~/.config`, `~/.cache`; `VEIN_DATA=FOLDER` puts all of them there | |
| Watching | inotify through GIO; what the app itself writes is told too | folders on some networks tell nothing; a file whose folder is not there yet is told some seconds late |
| Settings | the file `settings.kept`, written a moment after a change and when the app ends; a damaged one is set aside | |
| HTTP, WebSocket | libsoup 3, loaded at the first request | without libsoup the answer says so |
| Clipboard | GDK. A kind of the app's own is `application/x.KIND` there, as other apps would take a bare name for a target of X11 | Wayland takes a copy only after a key or a click in the app |
| Dialogs for files | the portal, else GTK's own. A dialog has either files or folders: an app that takes both asks which first | |
| A color from the screen | the portal | on desktops whose portal has no `PickColor` |
| Alerts, color and font panels, printing | GTK's. A picture, a text or the window is printed as a PDF made for the paper | |
| Quick Look | GNOME's Sushi, else the app for that kind of file | |
| Secrets | libsecret, loaded when used: GNOME Keyring, KWallet (which is started when needed). The first secret of all may let the desktop ask for a password for the new keyring; closing that is a cancel | without a keyring |
| Confirming it is the user | polkit with the action `ID.confirm`, which the `.deb` of an app with `NSFaceIDUsageDescription` in its `PLIST` installs, and an administrator for the `.tar.gz` (docs/linux-build.md); a secret for the owner alone asks each time. KDE does not tell a closed question from a wrong password: both are not allowed | until then, in a sandbox, and in a session that is not at the computer itself |
| Notices | `org.freedesktop.Notifications`. An answer in words is asked for in a window of the app, unless the desktop has a field for it. A picture is shown, a video is not | |
| Notices for later | kept in a file and shown while the app runs, or at its next start if they came due before | with the app closed |
| One copy, links, files | the name `ID` on the session's bus; another copy hands over what it was started with, and ends. `app.desktop` has the schemes and kinds (`SCHEMES`, `FILES`) | |
| Start at login | `~/.config/autostart/ID.desktop` | |
| Items in the tray | StatusNotifierItem, each on a connection of its own; menus over `com.canonical.dbusmenu`. Words beside the picture show on Ubuntu's desktop, elsewhere the pointer reads them, and an item of words alone shows the app's icon or its first letter. GNOME opens a menu at a press, so what a press does stands first in it there | GNOME without the extension AppIndicator: it is logged once, and the item comes as soon as there is a tray. Do not hide an app where the user cannot get it back |
| Its popover | a small window, under the pointer on X11; on Wayland the desktop places it, mostly in the middle | |
| Badge, progress, menu in the dock | Unity's `LauncherEntry`, which Ubuntu's dock and KDE show; a badge is a number | GNOME without a dock |
| Shortcuts in every app | X11: from the server. Wayland: the portal's `GlobalShortcuts` (KDE, GNOME from 48), which asks the user and may give other keys | told as taken |
| Displays | GDK's monitors. A name of the screen itself is its id | the room panels take is known on X11 alone |
| Power, sleep, network | UPower, logind, NetworkManager and GIO's network monitor | |
| The performance monitor | `monitor.blood`: `--fps`, `VEIN_FPS` and `system.set_monitor`; the main thread's work is the time between two waits of GTK's loop. The panel is a popover, which is not counted | the refresh rate where the desktop does not say it |
| Alarms, a share sheet, a sensor for fingers | | everywhere: `Unsupported` |

A script (`VEIN_SCRIPT`) asks the user nothing and leaves nothing on the desktop: dialogs answer as cancelled, items of the tray do not show.
`VEIN_ASKS=1` lets it. In the box, `act notices`, `act press-notice` and `act tray` see what the app sent.

## Web, video, sound, camera, map, place and voice

`host/linux/media/`. What Windows' host has of the same without anything of Windows in it, Linux takes: the times and texts of a player's
controls, which code was seen before, and all of a map but its drawing (`tools/linux/shared`).

| What | How | Where it is missing |
|---|---|---|
| `web` | WebKitGTK 6. With `decide` a page is stopped and asked about before it goes anywhere; one in a frame is asked about as the page itself, as WebKit does not tell them apart. Pages keep their data in the app's folder | without WebKitGTK the view says so |
| `video`, `audio` | GStreamer. The screen stays on while a picture moves, as with `mobile.awake`: by `org.freedesktop.ScreenSaver`, else the portal's `Inhibit`. The controls are widgets of GTK's; the whole screen and the small window are windows of the app | Wayland lets no program keep the small window in front. H.264 and AAC need `gstreamer1.0-libav` or a plugin like it: without one the view says which kind of media is missing |
| Sounds | GStreamer, kept in memory once loaded | |
| `recorder` | AAC in an M4A file; it is finished if the app ends meanwhile | without an encoder for AAC |
| `camera` | the desktop's portal, which asks the user, then PipeWire; outside of a sandbox, where the portal does not give it, what GStreamer finds itself. A photo is a picture of the running video. Codes are read by GStreamer's ZXing or ZBar plugin | the portal does not say which camera is which: `front` does nothing there; no torch |
| `map` | tiles, drawn here, as on Windows: from OpenStreetMap, or from a server that the app names in `resources/maps.txt`; see [Maps](#maps). A screen reader finds a button for each marker, which chooses it, and a link for who made the map: buttons of GTK's that show nothing (`Piece` in `map.blood`), there only while somebody listens. Of more than 200 markers it is those in sight | satellite pictures without a server for them |
| The place | the portal, else GeoClue. All who listen share one search, as the portal of Ubuntu 24.04 tells only an app's first. GNOME has the place switched off at first: the answer is `Denied`, with words that say so, and `mobile.ask` tries again | |
| The voice | speech-dispatcher, which the desktop's screen reader speaks with too, by its own lines over its socket; it is started when it does not run. It gets one sentence after the other, for it cannot hold one: `hold_speech` stops at once and goes on with the sentence it was in. Voices have ids that begin with `speechd:` | without speech-dispatcher |
| Speech understood, motion, the photo library, a phone's camera and scanner | | everywhere: `Unsupported` |

WebKitGTK shuts its pages into namespaces, and ends the app where the system forbids those: in containers, and on Ubuntu from 24.04 for programs
that have no AppArmor profile. The `.deb` brings one (docs/linux-build.md). The host looks first and says so in the view. Only `tools/linux/display` switches that off, for tests.

A widget of a component's own goes with its node; what has to be finished as the app ends, such as a recording, registers with `plug.at_end`.
In the box: `videotestsrc` of PipeWire is a camera, `/etc/geolocation` a place, and what sounds can be recorded from `silent.monitor`.

### Maps

Without `resources/maps.txt` the tiles come from OpenStreetMap, under its [tile usage policy](https://operations.osmfoundation.org/policies/tiles/).
What it asks for, the host does:

- The User-Agent names the app: `NAME/VERSION (ID)`, from its `vein.conf`. Give the app a name and an id of its own.
- "© OpenStreetMap contributors" is always in the corner and opens the page about it.
- Only what is in sight is loaded, at most six at a time, the middle first, and nothing ahead; a server that fails is asked ever less often.
- Pictures lie in the app's cache (`maps`), each with a note of what its server said: they are used as long as `Cache-Control` or `Expires` allow,
  a week if it says nothing, and then asked for with `If-None-Match` and `If-Modified-Since`. Without a network the old ones show. What was not
  asked for in two months is deleted.

**That server is a gift, not a service: an app with many users must name its own**, one it runs or pays for. So must one that loads maps for later, which
the policy forbids there. The file is the same as on Windows and Android:

```
standard=https://tiles.example.com/{z}/{x}/{y}.png
standard.by=© Example
standard.link=https://example.com/about
standard.most=18
```

The kinds are `standard`, `muted`, `satellite` and `hybrid`, also with `.dark` behind.
