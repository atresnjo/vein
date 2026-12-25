# Vein on Windows

`host/win` is the third host beside `host/mac` and `host/ios`: in Blood, for Windows 11 on ARM64 and x64, speaking the same
bytes with the app. One file is C++, `core/crash.cpp`: it runs when Blood no longer can. Plain Win32 windows; drawing with Direct3D 11, Direct2D and DirectComposition; text with DirectWrite.
`host/win/node.blood` and `blood.blood` are the contract every part is written against, `host.…` in the code. This page says how it is meant, and
what is different on Windows; [the Windows host in Blood](windows-blood-host.md) says how such code is written.

**It runs in a virtual machine; no real PC has had it yet.** All of its [parts](#parts) are written, and every page of the Gallery
works in Windows 11 on ARM64. [State](#state) says what was tried there, what is left out, and what only a real PC can show. A
name that nobody registered says so once in the log.

More: [building](windows-build.md), and [what the Blood side expects](windows-blood.md) of the platform, the title bar and
the keys.

## State

**Left out on Windows**, against the Mac. More of it stands with each [part](#parts).

- Views in another program's window (`vein library`, the service `host`).
- Notices from a server, the photo library, sensors and what else only an iPhone has: they answer "not supported".
- One backdrop for a whole window: every material in it is the same Mica, and it does not go through shaders or lie over video.
- Services, Look Up, Writing Tools and Hide others; handles at the ends of a selection; pulling to refresh with a mouse or a touchpad.
- Maps have no satellite pictures of their own, do not turn or tilt, and need a server for tiles in an app with many users.
- Scanning knows no PDF417, Aztec, Data Matrix or Code 93. HEIC, AVIF and WebP need the codecs of the Store.
- The system's dialogs for colors, fonts, printing and alerts stay light in a dark app, and the color dialog has no opacity.
- Screen readers cannot ask for the rows of a long list that are not described yet.
- Facets such as taps and dropped files directly on the body of a `window` hear nothing; on a box in it they do.
- Packages are signed only with a certificate of the app's maker (`WINDOWS_CERT`); without one Windows warns before it starts them.

**What has run**: the Gallery, built for ARM64, in a virtual machine with Windows 11 (26100) on a Mac: one screen of 1920 × 1080 at 100, 125 and
150 percent, drawn by the processor (Microsoft Basic Render Driver), without sound, camera or microphone. The x64 build runs there under
Windows' emulation, and all its pages open. `bin/vein check gallery --windows` passes, also from right to left.

| | Tried there | Still to try |
|---|---|---|
| Start | `proof.exe` on ARM64, the Gallery on both architectures | A PC with an Intel or AMD processor |
| Windows | Resizing, maximizing, Snap Layouts, minimizing, full screen, the place it comes back to, closing in the middle of anything | Two screens of different scale |
| Pages | All 37, looked at one by one; some of them dark and in a contrast theme | |
| Drawing | Everything, by the processor | A graphics card: its colors, speed and smoothness; a driver that restarts under load; screens of 120 Hz and HDR |
| Mouse and touch | Clicks, drags out of the window, the wheel; one and two fingers, as Windows injects them | A touchpad, a real touch screen, a pen |
| Typing | English in fields, areas and both editors, undo, emoji with Win+. | Japanese and Chinese input methods, dead keys |
| Exchange | Text with Notepad, files with the Explorer | Edge and Word |
| Settings | Dark mode, contrast themes, the text size, the scale, while it runs | |
| Interruptions | Win+Ctrl+Shift+B | Sleep, the lock screen, Remote Desktop |
| Screen readers | Narrator: controls, menus, tables, trees, both editors, the title bar | NVDA, Accessibility Insights |
| Desktop | Notification area, recent files, notices, links, a second start, hot keys, starting at login | |
| Media | The pages media and system; without a device, sound and microphone say so | Sound, camera, microphone, dictation, the place |
| Terminal | PowerShell and `cmd`; closing while a program runs | `pwsh`, `wsl`, a program that fills the screen |
| Installing | The installer, an update from a signed feed, removing it: nothing is left but what the app saved | Programs signed with a certificate |
| Developing | `vein dev` with a save and a mistake, `script`, `check`, through a tunnel | Over a network |

## Building

```sh
tools/windows/setup                       # once per Mac: clang, lld and the Windows SDK
bin/vein build gallery --windows          # build/gallery-windows-arm64/Gallery
bin/vein build gallery --windows --x64    # build/gallery-windows-x64/Gallery
```

Every `.blood` file in `host/win` is compiled into the app, and `core/crash.cpp`. The libraries of Windows that they call are named in
`win/api/libs`. What only some apps use lies in `host/win/PART/use/NAME.blood`, with more of it in `NAME_….blood`, and is there when the
app names `NAME` in `USES`.

An app may have functions in C or C++ that its own Blood calls: every `.cpp` in `apps/APP/native/win` is compiled and linked with it,
without any header of the host. [More](windows-build.md#functions-in-c-of-an-app).

## Folders

| Folder | What is there |
|---|---|
| `host/win/node.blood`, `blood.blood` | the contract: nodes, drawing, input; registering, threads, the app |
| `host/win/host.h`, `blood.h`, `core/blood.h`, `text/blood.h` | structs, numbers and the functions with C names that parts offer each other. Nothing is compiled from them: `tools/windows/bind` writes `api.blood` from them |
| `host/win/core/main.blood`, `time.blood` | `wWinMain`, the start and the end, the log, the message loop, the app's name and folders, the environment; `post`, timers and the frame clock |
| `host/win/core/loop.blood` | the conversation with the app's Blood: events in, operations out; slots; what the parts registered |
| `host/win/core/node.blood`, `color.blood`, `draw.blood` | boxes, their looks and hit testing; colors; devices and drawing the tree |
| `host/win/core/paint.blood` | what a window shows: which part is drawn again, and the sheets around visuals of other devices (window.blood has a window's painter made, and holds it) |
| `host/win/core/window.blood` | windows, their title bar, places, full screen, panels, screens, the environment. A `host.Window` is the address of its state here |
| `host/win/core/pointer.blood`, `focus.blood`, `keys.blood`, `scroll.blood` | the mouse, fingers and pens; focus and Tab; keys and shortcuts; scroll views and their bars |
| `host/win/core/app.blood`, `work.blood`, `script.blood` | appearance, languages, the app's life; `Cmds.work`; `VEIN_SCRIPT` and its verbs |
| `host/win/core/calls.blood`, `hooks.blood` | what the core asks a node, and what decorates one, as traits with their explanation; who listens to what goes on in every window |
| `host/win/core/monitor.blood`, `crash.cpp` | the performance monitor and its panel; what is left of an app that crashed |
| `host/win/text/` | In Blood: `layout.blood` sets, measures and draws every text, with `style.blood` and `cut.blood`; `text.blood` is the text node and what Blood asks while it lays out; `fonts.blood`; `edit.blood` with `editor.blood` and `bounds.blood` has the letters, selection, undo and keys of a text that is edited; `input.blood` is the store of input methods; `field.blood` fields and areas, their paragraphs `sheet.blood`; `select.blood` selecting text nobody types in; `acts.blood` the menu of texts; `spell.blood` misspelled words; `attached.blood` pictures among words. |
| `host/win/overlay/` | In Blood: `menu.blood`, the host's own menus, for every part that opens one; `overlay.blood`: what floats above a window; `words.blood`: Windows' words for menus and keys |
| `host/win/system/` | In Blood: `common.blood`: the ear, queues of work off the main thread, mail, what Windows says of the program and of errors; `files.blood`: files and their places; `http_win.blood`: requests, for every part that loads something; `dialogs_panel.blood`: the color and font panels, also for controls. |
| `host/win/picture/` | In Blood: `pic.blood`: a decoded picture, its frames as `bits.blood` objects (pixels in memory of their own), and their bitmaps on the device. `loading.blood`: what is in memory and loads that several wait for, decoded on the threads of `workers.blood`; `web.blood`, `web_win.blood`: downloads and what is kept on the disk; `decode.blood` (with `decode_reel.blood` for animations and `decode_pdf.blood` for PDF pages through WinRT), `svg.blood`, `hash.blood`: files to pictures; `pixels.blood`: codecs, pixels to files, turned and softened; `easel.blood`: drawing off the main thread; `shrink_win.blood`, with `shrink.blood` for what it decides without Windows: the services `picture.shrink`, `picture.kind` and `picture`; `held.blood`: pictures by their source held and drawn, for the Blood of other parts; `image_node.blood`: the component `image`, with `image.blood` for what it decides without Windows; `symbol.blood`: symbols. |
| `host/win/draw/` | `art.blood`: shapes, pens, gradients, recordings of what a node draws, words; `trace.blood`: paths; `canvas.blood`, `glyph.blood`: canvases; `looks.blood`, `looks_win.blood`: what decorates a box; `filter.blood`, `filter_win.blood`: filters and backdrops; `hlsl.blood`, `shader.blood`: the apps' shaders, with `shader_logic.blood`; `effect.blood`: shaders over nodes, windows, and what comes and goes, with `effect_logic.blood`; `plot.blood`, `plot_marks.blood`: charts; `shade.blood`: the fields of color pickers |
| `host/win/desktop/` | In Blood: the app among others: `app.blood` one copy and quitting, `taskbar.blood`, `status.blood` the notification area, `registry.blood`, `icon.blood`, `hotkey.blood` |
| `host/win/drop/` | `board.blood`: the clipboard and what a drag carries; `formats.blood`: how each format is written; `drop.blood`: drops; `carry.blood`: dragging out |
| `host/win/media/` | `media.blood`: media views by their key, addresses, what the user allows, pictures loaded in the background; `sound.blood`: short sounds and the voice; `mobile.blood`: "not supported"; `use/`: web, video, map, camera, recorder, dictation, the place |
| `host/win/motion/` | `clock.blood`: curves, springs, a number on its way; `motion.blood`: the motion of a node, with `moves.blood`, values on their way; `drive.blood`: what a clock, a scroll view or a drag moves, scroll views by their id and the drags that are followed |
| `host/win/controls/` | In Blood: `look.blood` and `paint.blood`, Windows 11's look (colors, shapes, words, glyphs), for every part that draws one; `control.blood`: what all controls do alike; `button.blood`, `menus.blood`: buttons, and menus at a control; `flyout.blood`: a panel beside a control; `entry.blood`: a line that is typed in, inside a control |
| `host/win/nav/` | In Blood: `room.blood`, what pages, tabs and columns share; `stack.blood`, `tabs.blood`, `split.blood`, `toolbar.blood` |
| `host/win/term/` | `launch.blood`, `launch_win.blood`: what is started and how, in a job that ends with the app; `process_win.blood`: the threads of programs, with `process_run.blood`, which says what each does next, and `process_pipe.blood`; `term.blood`: what the terminal shows and does, with `rows.blood`, `keys.blood` and `compose.blood`, all without a call to Windows; `term_win.blood`: its node; `rows_win.blood`: how its rows are drawn |
| `host/win/code/` | The code editor, in Blood. Without Windows: `mirror.blood`, the text; `laid.blood`, the letters of a row; `sheet.blood`, rows and places; `ink.blood`, what is drawn; `code.blood`, keys, the pointer and what is told; `typing.blood`, input methods; `words.blood`, assistive technology; `diff.blood`, selecting in a diff view. With it: `code_win.blood`, the node, and `laid_win`, `ink_win`, `words_win` and `diff_win` for the others. `kept.blood`: what a node remembers when it has lists |
| `host/win/rich/` | The rich text editor, in Blood: `story.blood`, its text, read paragraph by paragraph and set only where it changed, and where everything in it is; `story_win.blood` and `draw_win.blood`, setting it with DirectWrite and drawing it; `editor.blood`, `hands.blood`, `reads.blood`, `board.blood`, what the document says and hears, keys and the pointer, assistive technology, copying, pasting and RTF, none of which knows Windows; `node.blood` with `node_talk.blood`, `node_hands.blood`, `node_reads.blood` and `board_win.blood`, the same asked of Windows |
| `host/win/touch/` | In Blood: `finger.blood`: what a finger or a pen is for, with `gesture.blood`, what it decides without Windows; `slide.blood`: scroll views under it; `roll.blood`: what scrolls itself; `zoom.blood`, `swipe.blood`, `lift.blood`, `refresh.blood`: two fingers, and what a list does with one. Nothing for other parts: what they need is in `node.blood` |
| `host/win/core/use/` | only with `--dev`, which names the part `dev`: `dev.blood`, taking new code, rounds that may trap and the bar that shows errors; `dev_link.blood`, the program that fetches what the Mac built and starts it as the app; `dev_line.blood`, their connection, with `dev_order.blood`, what goes over it, without Windows. `VeinUseCode` puts it between loop.blood and the app |
| `host/win/update/` | In Blood: `update_win.blood`: feeds, downloads and installing, with `fetch.blood` and `archive.blood`, what they decide; `trust.blood`: whose signature a program has; `swap_win.blood` with `swap.blood`: putting a new version in the place of the old; `setup_win.blood` with `setup.blood`: installing and removing; `words.blood`: what they say. The installer is a program of its own, `tools/windows/installer.blood`, with `installer.blood`, what it decides |
| `host/win/access/` | `speakers.blood`, `words.blood`, `about.blood`: how a node describes itself to screen readers; `tree.blood`: which elements there are; `provider.blood`, `range.blood`: UI Automation's questions about them and their text; `notice.blood`: what is told without a question; `roles`, `said`, `changes`, `units`: the rules without Windows |

## How it starts and ends

1. `wWinMain` has the host's Blood ready, and each file registers itself in its `load`. No window or device exists yet: a file may only call
   `host.on_facet`, `on_kind`, `on_native`, `on_call`, `on_source` and what else registers, and the `VeinHook…` functions.
2. `VeinHookInstead` may do something else with the program and end it: installing and removing (`--vein-install`, `--vein-uninstall`,
   `--vein-remove`), and the line of `vein dev`. Then OLE, the clock, and what `host.at_launch` was given (one that answers `false` ends the app at once: a second instance).
3. The devices, the window class, and the first window, still hidden, so that Blood hears its real size.
4. `vein_open`, then `EV_START` with the environment. Blood answers with the first tree.
5. The window shows, already drawn.

`quit()` ends without asking: views hear it (`life`), windows hide and keep their places, what `host.at_end` was given runs, and the process
goes while threads may still run. Closing the last window asks `VeinHookMayQuit` first, and `VeinHookKeepsRunning` whether
the app goes on without one. A trap in Blood is logged, shown when nobody reads the log, and ends the process.

## Registering

- **Facets**: `host.on_facet(id, { slot, n, move bytes => … })`, one handler per id. `bytes.has()` is false when the node lost the
  facet. It comes before the node's first frame. `n` can be `host.NONE`.
- **Kinds**: `host.on_kind(host.K_FIELD, { slot, parent => … })` makes the node for a kind; without a maker it is a box.
- **Components** (`View.native`): `host.on_native("name", make)`, or `on_sized("name", make, size)`. `make` gives a new node with calls of its own, which hears
  `args` with all its arguments each time they change; `size(args, maxW)` is its natural size, asked while Blood lays out.
- **Services**: `host.on_call("name", { request, move args => … })`, answered once with `host.reply(request, status, body)` on the main
  thread; a request of 0 wants no answer. A name nobody registered is answered with 127.
- **Sources**: `host.on_source("name", start, stop)`, which report with `host.emit(slot, code, b, body)`. `stop` gets what `start` gave.
- **Operations that are not about nodes**: `VeinHookExec` (20), `VeinHookPickFolder` (25), `VeinHookCopy` (26) and `VeinHookWatch` (32) of
  `host/win/blood.h`, with one owner each. `VeinHookRound` tells what a round with Blood cost, `VeinHookComing` a batch's operations before they
  are applied, for the effects, and `VeinHookSettled` that Blood answered all events.
- **What looks into every window**: the other `VeinHook…` functions, whose table is `core/hooks.blood`. `MayQuit`, `KeepsRunning`, `Message` (every
  window message first), `Key` (every key first), `Stage` (what lies on top and keeps Tab to itself), `Moving`, `Changing` and `Look` (a
  frame, a paint, pose or text about to change; how a node shows), `Scrolled`, `Pointer` (the left button), `Object` (what is in a
  window, for assistive technology), `Instead` (another use of the program, before it is an app), `Focused` (another node or window has the
  focus). `MayQuit`, `KeepsRunning`, `Stage`, `Moving`, `Changing`, `Look`, `Leaves`, `Object` and `Plates` have one owner, whom the table under
  [Parts](#parts) names; the others take a listener more with each call.
- **Verbs of a script**: `host.on_verb("mark", { move words => … })`, for what only a part can do to its own nodes.

All of this is for the files of the host. An app adds what it needs in Blood of its own, and calls [functions in C](windows-build.md#functions-in-c-of-an-app).

What nobody registered never fails: `vein: not on Windows yet: <what>` is logged once (`host.not_yet`), and the app goes on. Parts
call `host.not_yet` for what they leave out of a facet they have.

## Nodes and drawing

There is one `vein::Node` per slot (`at(slot)`), and no child window for Vein's own content. A part's subclass overrides what
the operations do (`setText`, `setValue`, `setContent`, `args`), how it draws (`draw`) and what it hears (`press`, `key`,
`message`). `inside()` is where children go. Data of a part's own on any node is an `Extra` (`node->ensure<T>()`),
destroyed with it. `parent` is the node it lies in; a kind that floats (a window, an overlay, a command) has none, and
`outward()` goes on to the node it was described in.

Each window draws into a swap chain, once per composition while something asked for it, and only what changed.
**`node->redraw()` says that a node looks different, is somewhere else or has something else in it.** Then what it covered and
what it covers now is drawn again, by every node that lies there. So a part calls `redraw` on the node that changed, never on
the window, and three things have to be true: `draw` gives the same picture until `redraw`; `reach` of a node and of what decorates it say how
far outside of the node is drawn; `Decor::reads` says how far around itself it looks at what lies below it. For each node, in its
place, with its opacity:

1. `Decor::push` of its decorations;
2. the shadow of `F_SHADOW`, then `Decor::under`;
3. the fill, unless a `Decor::fill` drew it, then `Decor::filled`;
4. `draw`, its content;
5. the children, clipped when it clips (facet 206, or rounded corners); what sticks to an edge comes last;
6. `Decor::over`;
7. the border, unless a `Decor::edge` drew it;
8. `Decor::pop`, then its focus ring or outline.

A decoration may put a context of its own into `Draw::dc` in its `push`, and has to put the old one back in its `pop`: all in
between is drawn into it, for a filter or a mask to take. So a part draws with `d.dc` as it finds it, each time.

`node->outline(inset)` is its shape with its corners, for decorations, clips and hit testing to agree. `drawn` is where it is
drawn, which differs from `frame` on the way to a new one; `state` has `S_HOVERED`, `S_PRESSED`, `S_FOCUSED` and
`S_WITHIN`; `fade` is a share of its opacity for what comes and goes; at 0 it takes no press either. Text and symbols ask
`tint(node)` of `core/node.blood` for the color a pressed or hovered box around them gives.

What another device draws (a web page, video) is a composition visual: the node returns it from `visual()`, the core puts it in
the window and calls `placed(Placement)` after each frame that moved it. It covers what is drawn before it. What comes later in
the tree and lies over it is drawn into another sheet above it, as large as the window, and so is the border of a box around it,
or a decoration whose `tops` says so. Round corners of the boxes around it are cut by the core.

**Backdrop.** Windows draws Mica or acrylic behind a whole window. A `K_MATERIAL` is a hole through which it shows; `punch(d, node)` of `core/draw.blood`
makes one for a decoration. Inside a node that is translucent or cut to round corners, or above a video, there is none, and it is
a plain color.

**Devices.** `gfx()` has one Direct3D 11 device, its Direct2D device and context, and one DirectComposition device. When the
device is lost the core makes them all anew, a few times over a few seconds if it must, and `gfx().generation` grows. Whatever a
part made from them (bitmaps, brushes, effects, visuals) it makes again when the generation is another. DirectWrite and WIC
objects stay good. `brush(color)` is one shared brush: set, used at once, never kept.

## Sizes, colors, threads

- **Points.** Blood speaks points, y down, from the top left of the parent's inside. `window->scale()` is pixels per point.
  The process is aware of the DPI of each monitor. A window that comes to another one gets a surface of the new DPI, and Blood
  the new size. `n.local(p)`, `n.to_window()` and `w.screen(p)` turn one kind of point into another.
- **Colors.** `host.win.core.color.shown(c)` and `host.color(c)` resolve a color for how the app shows now: light or dark, a system color, a mix. A
  part that keeps a resolved one compares it in `draw`.
- **Blood lays out on the main thread and asks the host while it does**: for text the functions in `text/text.blood`, for a
  component the `size` given to `host.on_sized`. What is measured is what is drawn: both go through `text/layout.blood`.
- **Threads.** All of `host.…` is for the main thread unless it says otherwise. Work elsewhere comes back with `host.post`.
  A thread that ran Blood calls `blood_thread_leave` at its end.
- **Events and batches.** `host.event` and `host.emit` reach the app at once, or after the batch being applied (`host.C.VeinBusy()`). `host.after_commit`
  runs when the batch is in: frames are set and children exist. **What waits for the user opens from `post`**, never from an
  event's own call: while a dialog runs its loop inside an event, Blood hears nothing.
- **Lifetime.** A removed node hears `gone()` after its children, then its extras do, and it is destroyed once no message is
  being handled: what told Blood of a press may be the node that went, and can finish. It is no longer `live()` then, and what it tells is dropped. Across batches, timers and threads keep a `Ref`, never a `Node *`. Stop timers, frame tickets and sources in `gone`.
- **Leaving.** `leaves` (or `VeinHookLeaves`) may keep a removed node until `release`: it is drawn as before, `leaving` is
  set, and it hears `gone` only then. Blood gives its slot to another at once, so it has one of the host's own from then on.
  What is kept by a slot has to go by `node->slot` or a `Ref`, not by a number written down before.
- **Motion.** `frames(tick)` calls before each composition while it answers true. Respect `reduce_motion()` of `core/app.blood`. `way` stands in for
  the matrix of the pose while it is drawn, `rests` for the pointer; `matrix` of `core/pose.blood` is the matrix of a pose.
- **Pictures.** `picture(node)` of `core/draw.blood` records what a node with all in it draws, for a cross-fade or a drag.
- **Paper.** `for_paper(dc, window)` there draws a window for a printer, always light. `Draw::paper` is set then: leave out what only
  makes sense on a screen, as the core does with scroll bars, shadows, focus rings and materials.

## What Blood hears

The codes and bytes are the Apple hosts'. The environment has 60 bytes: w, h, the safe area (left, top, right, bottom), dark,
platform 3, the time in milliseconds (8), the zone in minutes, the text scale, right to left, the emoji version, and the
language of the app's own words (byte 56, for Windows only). The first window has a title bar of its own, drawn by the
host, so the safe area is 32 at the top (`desktop.Look.bar`, and at least 48 with a toolbar) and 138 at the right.

Modifiers with a pointer: Shift 1, Ctrl 2 (where the Mac has Command), Alt 4. Keys are told to the app in the way it wrote
them; `Key.chord`, for parts, is as `View.keys` writes one, in the order ctrl, alt, shift, win.

## What is there

- **Operations**: all of them.
- **Kinds**: button, switch, segments, tabs, spinner, box, text, field, area, symbol, canvas, scroll view, material (the window's Mica through a hole), listener, window, command, overlay, sheet, menu item.
- **Facets**: 1 to 17, 110 to 113, 130, 131, 150, 170 to 173, 180 to 188, 190, 200 to 208, 210 to 212, 220, 230, 231, 400, 401, 410 to 413, 420, 440, 460, 470, 520, 522, 530, 531,
  540 to 543, 560, 570, 600, 601, 603, 610 to 616, 630, 640, 641, 680, 681.
- **Components**: `button`, `button_menu`, `checkbox`, `code`, `color`, `color.shade`, `combo`, `date`, `disclosure`, `effect`, `font`, `form`, `gauge`, `held`, `image`, `navcolumn`, `navitem`, `navpage`, `navsplit`, `navstack`, `navtab`, `navtabs`, `navtoolbar`, `pages`, `path`,
  `plot`, `popup`, `progress`, `pulldown`, `radio`, `refresh`, `rich`, `rich_node`, `rich_spot`, `row`, `search`, `section`, `segmented`, `share`, `slider`, `spinner`, `status item`, `stepper`, `switch`,
  `term`, `tokens`, `wheel`; for apps that name them in `USES`: `web`, `video`, `audio`, `map`, `camera`, `recorder`; `photos_picker` ("not supported").
- **Services**: `access-focus`, `announce`, `appear`, `blur`, `clipboard`, `clipboard.read`, `clipboard.write`, `font`, `haptic` (does nothing), `i18n.language`, `scroll`, `tab`, `vein.warn`, `zoom`, `window act`,
  `window place`, `window rect`, `work`; `http`, `http.cancel`, `monitor`, `socket.send`, `socket.close`, `tcp.send`, `tcp.end`, `tcp.hold`, `tcp.close`; `file.read`,
  `file.write`, `file.delete`, `file.folder`, `file.move`, `file.list`, `pick`, `pick.save`, `pick.reopen`, `pick.release`, `recents note`,
  `recents clear`, `recents get`, `alert`, `color sample`, `quick look`, `share`, `print`; `image.size`, `image.headers`, `image.prefetch`,
  `image.clear`, `picture`, `picture.kind`, `picture.shrink`, `place`, `place.reveal`; `app activate`, `app bounce`, `app hide`, `app keep`, `app policy`,
  `app quit`, `app relaunch`, `app single`, `login get`, `login set`, `login settings`, `notice.permission`, `notice.show`, `notice.cancel`, `notice.clear`,
  `setting.set`, `setting.unset`, `setting.clear`, `setting.all`, `secret.keep`, `secret.get`, `secret.forget`, `biometry`, `biometry.confirm`, `about`, `open`,
  `locale`, `locale.dates`, `power`, `mobile.awake`, `mobile.browse`, `mobile.review`, `mobile.settings`; `program.write`, `program.end`, `program.signal`,
  `program.stop`; `media.do`, `sound.play`, `sound.load`, `sound.stop`, `speech.say`, `speech.hush`, `speech.hold`, `speech.voices`,
  `allow.camera`, `allow.microphone`, `allow.speech`, `allow.location`, `allow.location_always`, `mobile.locate`, `mobile.speech.stop`; `network`, `rich_board`; `update check`, `update download`,
  `update install`, `update stop`; those of a phone alone answer "not supported" or do nothing (`media/mobile.blood`).
- **Sources**: `assist`, `clipboard`, `color panel`, `diff.advance`, `dock`, `every`, `events`, `file.watch`, `font panel`, `hotkey`, `http`, `i18n`, `launched again`, `life`, `link`, `locale`, `menu bar`, `monitor`,
  `network`, `notice`, `opened`, `power`, `program`, `quitting`, `reopened`, `screens`, `socket`, `tcp`, `update progress`; `mobile.location`, `mobile.speech`.
- **Text**: families, weights, slants, digits, small caps, spacing, line height, rules, shadow, justified, cut at the end, start or
  middle, shrinking, stretches with looks of their own, raised and lowered, links, views and pictures among the words, fonts of the app.

**The performance monitor** is on with `VEIN_FPS=1` (`collapsed`, `hidden`), `--fps` or the service `monitor`. It writes a line to the log each
second and shows a panel at the top right of the window in front, which a click makes small. It does not count what it draws itself.

**When the app crashes**, `crashes` in its cache folder (`%LOCALAPPDATA%`, by the app's id) gets a `.txt` with the reason and the stack, and a
`.dmp` for WinDbg or Visual Studio; the newest five stay, and the next start names the last one in the log. Functions and lines have their
names when the `.pdb` lies where the build puts it, or beside the program. What Windows ends at once (a fast fail, such as a broken heap
or stack cookie) leaves nothing here, only in Windows' own error reports.

**Scripts** (`VEIN_SCRIPT`) know the Mac's verbs: `type`, `key`, `focus`, `sel`, `click`, `pull`, `link`, `dark`, `ax`, `runs`, `clip`, `setclip`, `resetstats`,
`stats`, `scrollbench`, `mark`, `unmark`, `markover`, `commit`, `predict`, and `finger` and `pen` (`finger down 1 100 200`, `finger move 1 100 120`, `finger up 1`: which one, and where in the first window), beside those that name an event. Keys and the mouse come as messages to the window. `cmd` is Ctrl. A field, an
editor or the terminal is found and read through its `WordsCalls`. Not here: `do` and `calls`, which name what only a Mac has.

For Apple only, and to stay so: facets 150 (but for its flag that Escape asks first), 300, 521 and 523; `keyboard_bar`; notices from a server, the photo library, sensors,
and what an iPhone's screen can do (`mobile.push*`, `mobile.pick`, `mobile.badge`, `mobile.turn` and others). The Mac answers those with
"not supported" (`host/mac/media/mobile.blood`), and so does Windows (`media/mobile.blood`).

## Parts

All are written. The contract and `core/` belong to all of them, and a part keeps to its own files otherwise. For each the Mac's files are the
example of what exactly happens.

| | Part | Files | Gallery pages |
|---|---|---|---|
| 1 | The core's rest | `core/*`, `node.blood`, `blood.blood`, the `.h` files | all |
| 2 | Text input and selection | `text/*` | text, forms, direction, markdown |
| 3 | Pictures and symbols | `picture/*` | images, places, press, chips |
| 4 | Painting: canvas, charts, decorations, shaders | `draw/*` | drawing, charts, effects |
| 5 | Motion | `motion/*` | motion, overlays, effects |
| 6 | Overlays, menus, sheets, tooltips | `overlay/*`, `desktop/menu.blood` | overlays, menus, sheets, dates |
| 7 | Clipboard, drag and drop | `drop/*` | system, desktop, lists, pointer |
| 8 | Touch, pen and list gestures | `touch/*` | pointer, lists, direction |
| 9 | Files and dialogs | `system/files*`, `system/dialogs*`, `system/watch*.blood` | system, places, desktop |
| 10 | Network | `system/http_win.blood`, `socket_win.blood`, `tcp_win.blood`, `network.blood` | system, translations |
| 11 | The app on the desktop | `desktop/*`, `system/settings_win.blood`, `settings_hello.blood`, `notices*.blood`, `device.blood`, `cookies.blood` | desktop, system |
| 12 | Web, video, sound, recording | `media/*`, `media/use/*` | media, mobile, system |
| 13 | Controls with the system's look | `controls/*` | controls, pickers |
| 14 | Navigation with the system's look | `nav/*` | navigation, layouts |
| 15 | Accessibility | `access/*` | all |
| 16 | Rich text editor | `rich/*` | rich text |
| 17 | Code editor and differences | `code/*` | code editor, code, diff |
| 18 | Programs and the terminal | `term/*` | terminal |
| 19 | Development, packaging, updates | `bin/vein`, `tools/windows/*`, `core/use/*`, `update/*` | desktop |

### 1. The core's rest

Mac: `host/mac/window.blood`, `script.blood`, `desktop/look.blood`, `host/shared/system/monitor.blood`, `host/mac/desktop/panel.blood`.

Written, and tried as [State](#state) says. What differs from the Mac, or is left out:

- **Embedding in another program's window** (`host/mac/guest.blood`, service `host`) is left out: it is for programs that are written in
  Swift or Objective-C and show a view of Vein's, and there is no `vein library` for Windows.
- **Backdrops**: Windows has one kind for a whole window, so all materials in it are the same Mica. What the app itself draws is blurred
  by facet 204 and under overlays.
- **On every desktop** (facet 231): Windows keeps a window on one. Ours moves to the desktop where a window gets the keyboard, so it is
  missing on an empty one.
- **Without a shadow** needs a window without the system's title bar. It has square corners then.
- **`ax`** does not write the range an input method is composing.

### 2. Text input and selection

Mac: `host/mac/field.blood`, `input.blood`, `ink.blood`, `prose.blood`, `host/shared/input.blood`, `across.blood`.

Written, and tried as [State](#state) says: `K_FIELD` and `K_AREA` with facets 171, 172 and 173 (events 2701 to 2704), `EV_TEXT` and
`EV_SUBMIT`; every input method through the Text Services Framework; spelling in areas; text dropped into fields and dragged out of
them; selecting plain text (flag 32 of a `Type`), across texts (680, 681, 5502) and in prose (530, 531, 6300), with the menu and the
tooltip of links; pictures among words (6301), which `attached.h` loads once for all texts.

What other parts build on, all in `host/win/text/`:

- **An editor of its own** (16, 17): an editor of `edit.blood` (its `EditorCalls` is what it asks of its node) has the letters, the selection, undo, the clipboard and all
  keys of Windows, and asks it where things are (`placeAt`, `caretAt`, `lineAt`). `key` and `press` go to it from the node's own.
  After `type` and `replace` the caller tells the app itself; keys and the clipboard call `edited` and `moved`. It is Blood
  (`edit.blood`): what the class reads (`value`, `caret`) is a copy, told when each call ends; `edited`, `moved` and `pasteOther`
  come after that and may call the editor again. Caret and word stops are ICU's, as in the rest of Windows.
- **Input methods**: the same node's object is a `TypedTextCalls` too (`input.blood`), and has a text store from `input.made`
  (`input.blood`), which it lets go of with `close` in its `last`. `focus`, `changed`, `placed` and `finish` say what happened; an input
  method answers with `type_`. The methods get no node, so the object keeps a `host.Ref` to it, and they do nothing once that is
  gone. Plain typing comes as `WM_CHAR` to `message`.
  `types()` answers true, so that letters go to the node and not to the shortcuts around it.
- **Edit menus**: a node whose object is an `ActsCalls`; `acts.menu` opens the menu of a text, `acts.open` one with entries of its own. What is selected in texts
  is Blood (`select.blood`, with the rules in `across.blood`), and hears Ctrl+C, Ctrl+Insert and Ctrl+A itself.
- **Text that is only read** (17): a text (`text.blood`) takes part in the selection of its view; select.blood asks it by `selectable`, `place_at` and the others there.
- **Setting words**: `text/layout.blood`; facet 10 is kept by `text.blood` for any node, and tells fields and areas.

The selection in texts needs no focus: it hears its keys through `VeinHookSelected`, after the node with the focus and before the
shortcuts around that. A press on something that does nothing takes it away; a press on a button leaves it. A view among the words hears by
`Lit` that it is selected, so that a formula has the color of the letters around it. Scripts have `mark`,
`unmark`, `markover`, `commit` and `predict`, which do to the field with the focus what an input method would.

Missing:

- Of facet 171 the touch keyboard hears which one is wanted, as an input scope. Capitals and the look of the return key have
  no counterpart on Windows.

### 3. Pictures and symbols

Mac: `host/shared/image.blood`, `image_hash.blood`, `place.blood`, `host/mac/image.blood`, `host/shared/system/image.blood`, `picture.blood`.

Written, and tried as [State](#state) says: `K_ICON` with facet 190; the component `image` with event 2900; `image.size`, `image.headers`,
`image.prefetch`, `image.clear`, `picture.kind`, `picture.shrink`, `place`, `place.reveal`. The service `picture` is in
`picture/shrink_win.blood`, and draws with `draw/canvas.blood`.

What other parts build on, in Blood:

- **A picture in something you draw** (4, 16): keep a `host.win.picture.held.holding()` and call `held.get` with the source and the box in
  each `draw`. It answers with what there is, loads what is missing, and tells the `Waiter` when there is more: redraw your node then.
  `held.cached` and `held.at_once` (which reads and decodes one that needs no download, for a drawing that cannot wait) answer at once,
  `loading.get` loads one without a drawing. `held.draw` draws one into its box.
- **A picture** is an object of `host.win.picture.pic`: `pixels`, `points`, `frames`, `frame_at`, `cost`, `alone`, `facts`; `draw` draws a frame
  and `bitmap` gives a bitmap of today's device, made when it is asked for and dropped when nothing asked for a while: do not keep it.
  `pic.made` makes one of frames.
- **Pixels** are an object of `host.win.picture.bits`: BGRA, premultiplied, sRGB, rows without gaps; it never changes, and threads share it.
  `made`, `of_bytes`, `at`, `size`, `bytes`; `decoded` a file, `drawn` draws anything, `of_image` draws an image, `png` a file of it.
  Its memory is its own: what there is no memory for is none, and never ends the app. **The alpha of drag images**: pixels are
  premultiplied everywhere but in the `HBITMAP` of `bits.hbitmap`, since `IDragSourceHelper` multiplies by itself.
- **Symbols**: `host.win.picture.symbol.draw`, and `symbol.has`. `size` is that of the letters beside it; the symbol's square is
  1.3 times as large (`symbol.size`). Pass `mirrored` for right to left: only those that point along the text turn around.

**Symbols** have SF Symbols' names. `symbol_names.blood` has about 1300 of them: a sign of Segoe Fluent Icons, or a path of Fluent UI
System Icons (`symbol_paths.blood`) where Segoe has none, or where a filled one and its outline would not match. Names it does not have
are put together: `NAME.circle.fill`, `NAME.square`, `NAME.slash`, `NAME.badge.plus`, `12.circle`. For the rest the nearest name stands in
(`car.side.air` shows a car), or a dashed square, and the log says so once. To add one, write a row; for a new path, the `d` of the
icon's 24-point file times 50. `wifi`, `speaker.wave.*` and `cellularbars` take a value; other symbols ignore it.

**Pictures**: PNG, JPEG, GIF, BMP, TIFF, ICO, JPEG XR and DDS are always there; WebP, HEIC and AVIF need the codecs Windows 11 usually has
from its store. PDF pages come from Windows, SVG is drawn by us in software. Of downloads, 256 MB are kept in the cache folder.

Not there: a HEIC or AVIF that moves shows its first picture; in SVG, text along a path and the filters `feImage`, `feTile`,
`feTurbulence`, lighting and displacement; symbols thinner than the regular ones; colors of their own for all but some 45 symbols.

### 4. Painting

Mac: `host/shared/decor.blood`, `draw.blood`, `plot.blood`, `effect.blood`, `shader.blood`, `color.blood`, `host/mac/decor.blood`.

Written, and tried as [State](#state) says: `K_CANVAS` with 208; facets 200, 201, 202, 612 (gradients, edges, shadows, insets), 203, 204
(filters, backdrop), 205 (masks), 207 (a shader as a fill); the service `picture`; the components `plot` (event 6000), `effect` with
601 and 603, and `color.shade`.

What other parts build on:

- **Pages that pass through a shader** (14), in `draw/effect.blood`: ask `passes(page)` before you move a page. When it says yes, leave
  your motion out and call `pass`; `end` ends one early. Overlays do it by themselves.
- **What a decoration draws with** (`draw/art.blood`): `take` and `Taking.end` take what a node draws from its `push` to its `pop`; `record`
  and `recorded` take any other drawing; `below` reads what lies under it; a `Trace` is a path, `shape` makes it one of Direct2D's, with `style`
  for its pen and `brush` for a gradient; `say` and `Said.draw` are a line of words. A new look of a box goes in `Looks` of
  `draw/looks_win.blood`: one decoration for all of them, so that they keep their order.
- **Formulas** draw letters by their names in the font, STIX Two Math. Windows does not have it: the app brings it in its `fonts` folder.

**Shaders** are written in Metal's language. `hlsl.blood` makes HLSL of them, word by word, and `d3dcompiler_47.dll`, which is part of Windows,
compiles that on another thread the first time. Lines keep their numbers, so what the log says about a shader is about the app's own source.
Each one is an effect of Direct2D. Not translated: templates, `auto`, textures and samplers of its own, and pointers other than to its
numbers. One that does not compile draws nothing, and what it lies over shows as it is.

What differs from the Mac, or is left out:

- **What lies below** (204, and a shader that reads the backdrop) is what this window drew. Neither the desktop nor another device's visuals are in
  it. In a picture, inside a node with a filter or a mask, and above a video there is none: 204 draws its color then, and a shader reads clear.
- **An effect over a window** has the window's color behind it: Mica does not go through a shader.
- **Panels** (detached overlays) come and go without their shader, and one that a finger swiped away goes as every other does.
- **Conic gradients** are pictures, as Direct2D has none; the last 24 are kept.
- **On paper** there are no shadows, no backdrops and no shaders over the whole window, and the marks of a chart have all arrived.

### 5. Motion

Mac: `host/shared/motion.blood`, `host/mac/motion.blood`. Written: facets 6, 11, 15, 130, 131 (event 2300), 412, 413, 613 and 614.

One tick before each frame asks every motion where it is and writes `drawn`, `way` and `rests`; colors and opacity are mixed in
`VeinHookLook`. Unlike on the Mac, what leaves is the node itself and not a picture of it. Pictures are only for the cross-fades:
Reduce Motion, and a text whose color changes.

What a node keeps for it lies in one piece of memory of its own (`Moves`), and each frame goes only through the nodes that move, so a frame
allocates nothing; a node at rest costs a look into its decorations when it is drawn.

What other parts need to know, in `motion/motion.blood`, `motion/drive.blood` and `motion/clock.blood`:

- **Draw by `drawn`, not by `frame`**, and a node's motion needs nothing else. Do not set `way`, `rests` or `drawn` of a node yourself.
- **Overlays**: a kind that overrides `leaves` calls `leave_within`, which releases the node when its exit is over; `exit_left` says how long
  its shadow and backdrop have. `driven` of overlay.blood is told the share of the backdrop a drag leaves (412).
- **Numbers of a part's own**, such as a thumb or an indicator: `Number`, with `spring`, `curve`, `comes` or `goes`, inside a `frames` tick. It does
  not look at Reduce Motion: `set` it then.
- **Effects** that let a node come and go through a shader say so with `takes` of `draw/effect.blood`, and its presence stays out of the way.
- **Touch and pen** come through the core's press, so the drags that are followed hear of them as of the mouse, also while a scroll view has the finger.
- **Shapes that grow with a frame**: `frame_way` is the motion it travels with.

### 6. Overlays, menus, sheets, tooltips

Written, in Blood. `overlay.blood` has `K_OVERLAY`, `sheet.blood` `K_SHEET`, `frost.blood` acrylic within a window, `context.blood` the
context menu of `F_MENU`, `bar.blood` the menu bar and the reading of described menus, `menu.blood` the menus themselves.

- **Overlays.** Blood's node is the *plate*. It lies in a *box* that the host places, in a layer at the top of the window or, with
  `DETACH`, in a *panel*, and it leaves from there with its own motion. `around(node)` finds it, `top_modal(window)` the
  one that lets nothing under it be used, and `cover` is its backdrop: what an effect that takes the whole overlay along needs.
  They are placed before each frame of their window (`VeinHookDrawing`), so nobody has to say that an anchor moved.
- **Panels** (`open_panel`, `place_panel`, `close_panel` in `core/window.blood`) are windows without a frame. They are in `host.windows()`, and
  `w.panel()` tells them from real ones; `host.front()` and `host_of` answer the real one. Presses do not activate them; `focus` of a node in
  them gives them the keyboard, and the window they belong to goes on looking active. Tab, `outward()` and slides
  go across them. `VeinHookClosing` says that a window goes, for what floats over it.
- **Material.** A panel has Windows' own acrylic, corners (8 or 4 points) and shadow. Within a window it is what lies below, blurred
  and tinted. Both are a plain color without transparency effects. On its way out a panel has that color as well, since Windows' does
  not fade. `carries_material` in a panel gives the plain color.
- **Menus.** Drawn by the host after Windows 11: Windows' own menus are light in a dark app. `menu.open(items, at, who)` returns at
  once. A control opens one with `controls.menus.open`, with side `.On` over what is chosen now; others give a `Where` with `anchor_of(node)`. An
  icon in the notification area has no window: leave `over` out, and give its rectangle. `overlay.entries.items` turns what `desktop.Menu`
  wrote into items. A menu gets every press and key until it closes; the press that closes it does nothing else. `is_open()` is for
  who looks at messages before.
- **The menu bar** shows for as long as Alt or F10 asks for it, over the top of the window; Alt with a letter opens a menu. Its shortcuts work
  all the time, after a `View.command` with the same keys. Exit, Undo to Select all and Paste as plain text show their keys, but
  what has the focus hears them itself. `Recents` is what Windows keeps for the app; without files it cannot be opened.
- Left out: Services, Hide, Hide others, Show all and Bring all to front, which Windows does not have, and the search field of a `HELP`
  menu. A sheet's sizes and finger are a phone's.

### 7. Clipboard, drag and drop

Mac: `host/mac/system/clipboard.blood`, `host/mac/desktop/drop.blood`.

Written, and tried as [State](#state) says. A picture is copied as its own file, as a PNG and as a bitmap on white (`CF_DIB`); one that is
pasted comes as the file it was, or as a PNG when it was a TIFF or a bitmap.

What other parts need to know:

- **Copy and paste**: `pasted()`, `copy_text(…)` and `has_text()` of `host.win.drop.board`, or `reading({ what => … })` for other
  formats: what the clipboard has is there for as long as that runs, and no other app gets at it meanwhile. `Clip` is what goes
  onto it. Lines end with "\n" on our side and "\r\n" on the clipboard. Types have the Mac's names (`public.html`,
  `public.png`); any other name is a format of the app's own.
- **Drops** on a node that takes more than files, a text or an editor: `host.win.drop.drop.takes(n, …)` with an object that has
  `TakesCalls`, all four methods of it. It reads what is dragged as it reads the clipboard. A step it answers with 0 goes to the
  node around it.
- **Dragging out** of one: `host.win.drop.carry.carry_text(…)`, from its `press` once the pointer went a few points. It hears
  `P_CANCEL` then, and its `TakesCalls` hears `carried` when the drag is over. A node with `focusable()` keeps the presses in it
  from an outer `View.drag_files`.
- Files another app only promises are written into a folder of their own in the temporary one; `Drop` comes once they are there.
- A window gets its drops with the first node that wants some. Windows of other parts (overlays) need nothing for it but
  `window`, `hwnd()` and `root()`.
- **With a finger or a pen** carrying works the same. Windows begins no drag from their messages, so the mouse goes where the finger
  is, presses there and follows it (`SendInput`) until it is lifted.

### 8. Touch, pen and list gestures

Mac and iOS: `host/mac/pointer.blood`, `scroll.blood`, `host/shared/scroll.blood`, `host/ios/gesture.blood`. Written, and not tried on
Windows yet.

`WM_POINTER` of fingers and pens ends in `finger.blood`, so Windows makes no mouse messages of it. A press runs in the core like the
mouse's, and waits while it may be something else: nothing looks pressed for 130 ms, and a tap is told when the finger is lifted. Past 6
points (a pen 4) it is, from the inside out, the drag of what it is on, a swipe of a row with actions, a scroll, or else a drag all the
same. After half a second at rest it selects a word, carries what can be dragged out, lifts a row, or opens the context menu. A pen hovers, and
its barrel button is the right one. Two fingers pinch, turn and zoom; so does the wheel with Ctrl, which is also what a touchpad sends for two.

Scrolling is our own, not DirectManipulation: it needs no second kind of layer, and what sticks, drives and Blood hear each step.

What other parts need to know, all in `node.blood` and `core/calls.blood`:

- **A node that follows a drag itself** (a slider, a map, a color field) answers `drags` with the ways it wants: 1 sideways, 2 up and
  down. With both it hears `P_DOWN` at once. A drag any other way is that of the scroll view around it, and the node hears of the press
  late, or `P_CANCEL` after it. `press.hand()` tells a finger and a pen from the mouse.
- **A node that scrolls by itself** (an editor, a terminal, a list in a control) says so with `rolls`, and gets a finger as `P_WHEEL` with
  `press.hand()` set, also while it glides after that: each step is shown at once, without smoothing.
- **A node that zooms by itself** (a map) answers `pinch`. A view of another library's that wants fingers whole (a web page) takes
  them in `VeinHookHand`, before any of this.
- **A text** is known by `types()` or the text cursor (`cursor` 2). A finger that rests on it presses with two `clicks`, and once lifted,
  without having moved, with the right button, for its menu.
- `pointer_at()` of `core/pointer.blood` is where the user pressed last, by finger too. `GetCursorPos` is where the mouse was left.
- `VeinHookMessage` gets `WM_LBUTTONDOWN`, `WM_MOUSEMOVE` and `WM_LBUTTONUP` for the first finger as well: who answers true to the first gets
  the others, and nothing below is pressed.
- `press_taken()` there ends a press for a drag that a part takes over; `ask_menu(node)` asks for a context menu.
- **Scroll views** (`core/scroll.blood`): `hold` and `place_held` move one past its ends, `room` gives it room at the top, `zoom_to` its scale.

Left out: refreshing with the mouse or a touchpad, for Windows does not say when fingers leave a touchpad; handles at the ends of a
selection; the pressure and tilt of a pen, which Blood has no events for.

### 9. Files and dialogs

Mac: `host/shared/system/files.blood`, `access.blood`, `host/mac/system/dialogs.blood`, `host/mac/watch.blood`, `host/mac/desktop/panel.blood`.

Written, and tried as [State](#state) says. A dialog runs on a thread of its own with the app's window as its owner, so Blood goes on
while it is open; those that hold up the window come one after the other. In a scripted run none opens.

What other parts need to know:

- **Files and their places** are `system/files.blood`: `file_of`, `read`, `write`, `make_folder` and `disk`. A path that
  leads out of the app's folders names no file.
- **`host.win.system.dialogs.ask(request, state, { over, s => … })`** is for a dialog of a part's own: it waits for its turn in the line of
  dialogs. `system/dialogs_panel.blood` opens the color panel and the font panel for part 13's `color` and `font` controls too.
- **`host.win.system.common.owner`** is the window a dialog goes over: never a panel, and NULL when none is on the screen.
- **`sys::claim`** is for a source that shows something there is only one of, such as a panel: when Blood describes it anew, it stays.
- **Folders** are watched with all in them, by `ReadDirectoryChangesExW`. Git's own files are told apart from the others, as on the Mac.
- **Recents** are in a file of the app's own, at most 10, and told to Windows with `SHAddToRecentDocs`. The jump list shows only files
  whose type is registered for the app: that, and the list itself, are part 11's.

What differs from the Mac, or is left out:

- **The color panel has no opacity**: Windows' dialog has none. It logs so once and keeps the opacity it was given.
- **Alert**: the button that destroys something looks like the others, for a task dialog cannot color one.
- **Share**: the sheet comes in the middle of the window; facet 220 only says which window.
- **Dark mode**: the color, font and print dialogs and the alert stay light, as Windows draws them.
- **A look at files** is a window of ours with Windows' preview handlers, else a thumbnail, else the icon.
- **Printing**: the window, PDFs, pictures and text are drawn by us, everything else goes to its own program, which may not ask how.
  Pages cannot be chosen, and web pages and video in the window stay empty.
- **`pick.reopen`** finds a file by its path, else by its number on the disk, which not every file system keeps.

### 10. Network

Mac: `host/shared/system/http.blood`, `socket.blood`, `tcp.blood`, `network.blood`.

Written, and tried as [State](#state) says: `system/http_win.blood`, `socket_win.blood`, `tcp_win.blood`, `network.blood`. Certificates are checked as Windows
does it by itself, and no option here changes that. Other parts load with `fetch` of `system/http_win.blood`,
and it has the app's one session with its cookies and the user's proxies, follows
redirects, and saves into a file. Whether Windows knows of no way out is `offline` of `system/network.blood`.

What differs from the Mac, or is left out:

- **Cookies** are the host's own (`system/cookies.blood`), as WinHTTP's end with the app. They go along with requests, their redirections and
  WebSockets, before them what the app writes into `Cookie` itself. Those with an end that lies ahead are kept between starts, sealed for the user,
  for 400 days at most. Which domains are public (`co.uk`) is what Windows knows of them. Of two copies that run at once the last
  one to write is kept.
- WinHTTP has no cache, so an answer is loaded anew each time; pictures have a cache of their own (part 3).
- A secure request is not redirected to an address that is not secure; the redirect itself is the answer then.
- **Pings of a WebSocket**: WinHTTP answers those of the server, but neither lets us send one nor tells of a pong. TCP's keep-alive does the
  asking, with the app's times. It notices a network that went away; it does not notice a server that hangs while its computer, or
  a proxy before it, still answers. WinHTTP keeps that setting per session, so it holds for what is opened after it too.
- Windows' data saver, and a connection near or over its limit, count as `constrained`; a metered one as `expensive`.

### 11. The app on the desktop

Mac: `host/mac/desktop/app.blood`, `dock.blood`, `status.blood`, `hotkey.blood`, `host/shared/system/settings.blood`, `notices.blood`,
`device.blood`, `host/mac/system/app.blood`.

Written, and tried as [State](#state) says. For others in it:

- **`desktop/app.blood`**: the app to the front, whether a window shows, whether it is packaged, icons from drawings, and
  `start_next`, which opens another copy that waits until this one is gone (for updates).
- **`sealed`, `kept` and `keep`** of `system/settings_win.blood`: bytes only this user of this computer can read, and small things by name.
- **One copy.** The first one of an app has a mutex and a title on its hidden window by which others find it. One started with
  links, files or a task of the jump list hands them over and ends. One started with nothing does so when the app wants a single
  copy (`app single`), or when the first one shows no window; else it goes on beside it.
- **Links and files.** At each start the app writes into the user's part of the registry which schemes (`SCHEMES`) it opens, and which types of
  files: those of `CFBundleDocumentTypes` in `PLIST`, as on the Mac. It is offered for them, and what opens them stays the user's
  choice. The jump list shows only documents of these types. An uninstaller has to take away what lies under
  `HKCU\Software\Classes`: the schemes, `ID.file` with its `.EXT\OpenWithProgids`, `AppUserModelId\ID`, and the notices' class in `CLSID`.
- **A package (MSIX)** says in its manifest what else goes into the registry: links, types of files, the start at login, and the class that hears
  presses on notices, whose number `class_of` in `system/notices.blood` makes from the app's id.

What differs from the Mac, or is left out:

- **The Dock** is the button in the taskbar. A badge has room for two digits ("99+" beyond); of a longer word there is a dot, and the
  word for screen readers. The menu is the jump list: without its roles, headers and items that are disabled, submenus as
  "Menu › Item". It stays when the app ends, and an item then starts it.
- **An icon in the notification area** has no words beside it. A title of up to three letters stands in the icon, a longer one in its
  tooltip. Windows hides new icons behind the arrow until the user takes them out.
- `Hidden` is `Accessory` that never comes to the front. `app hide` minimizes the windows, or hides them when the taskbar does not have them.
- **Notices**: Windows does not ask, so `NotAsked` is never the answer. It has nothing that repeats: two weeks of hours, two months of days,
  a year of weeks, two of months and five of years are planned, and more at each start and twice a day. A sound of the app's own (.wav) comes only with
  a notice shown now, and `group` does nothing. Five buttons at most.
- **Windows Hello** has no place for the app's reason where a secret is opened, and there is no other way in without it.
- A shortcut for all apps hears of the release by looking 50 times a second while the key is down.
- `power` never says how hot the computer is. `life` says `Background` while no window shows, minimized ones too.

### 12. Web, video, sound, recording

Mac: `host/shared/media/`, `host/shared/system/sound.blood`, `host/mac/media/`.

Written, and tried as [State](#state) says. How each is made:

- **`web`**: WebView2, which comes with Windows 11; without it the view says so (3406). A page is a visual of its window
  (`visual`), and gets the mouse, fingers and pens from here; the keyboard goes to a hidden window of WebView2's. Pages of all
  views share one folder of data, `WebView2` in the app's. With `decide` a page is stopped and asked about before it goes anywhere;
  a form that is sent and pages in frames wait at their request instead, as they could not be sent again.
- **`video`, `audio`**: Media Foundation's engine, whose pictures are drawn with the rest. Its controls, the floating window and
  the full screen are drawn in `video_screen.blood`, the last two in panels.
- **`camera`**: Media Foundation. A photo is a picture of the running video, up to 1920 by 1080. Codes are read by Windows' own scanner
  in software (`PointOfService`), which knows QR, EAN, UPC, Code 128, Code 39 and ITF; the others are logged as missing.
- **`map`**: Windows has no map for programs, so tiles are drawn here. They come from OpenStreetMap, whose
  [rules](https://operations.osmfoundation.org/policies/tiles/) ask that who made the map stays visible, that the app has a name of its own,
  and that it does not load much. **An app with many users names a server of its own** in `resources/maps.txt`:

  ```
  standard=https://tiles.example.com/{z}/{x}/{y}.png
  standard.by=© Example
  standard.link=https://example.com/about
  standard.most=18
  ```

  The kinds are `standard`, `muted`, `satellite` and `hybrid`, also with `.dark` behind. Satellite pictures need such a line; without it the
  standard map shows. The dark and the muted look are made from the standard one.
- **`recorder`**: AAC in an M4A file. **Sounds**: XAudio2; **the voice**: SAPI, with Windows' newer voices too. **Dictation**: Windows' own,
  which needs its online speech recognition switched on. **The place**: Windows' location service.
- Windows asks nobody for the camera or the microphone on behalf of a program that comes from no store: its settings say yes or no
  for all of them, and `allow.*` answers with that.

What other parts need to know:

- Editions of Windows without media (N) lack Media Foundation: ask `media::ready()` before calling it, and say `NO_MEDIA`.
- `key_to` (`core/keys.blood`) is for a view with a window of its own that gets keys: the app's commands hear them first.
- Fingers and pens on a web page are the page's, from the first touch to the last, so that it can be pinched and hears of touches:
  `web_input.blood` takes them in `VeinHookHand`, before `touch/` does. When WebView2 does not take one, it comes as a wheel (`rolls`).
- A map drags (`drags`) and is pinched (`pinch`) by itself; of a video only the time does, and all of its floating window.
- The display stays on during a video by itself (`PowerSetRequest`).
- Whoever ran `tools/windows/setup` before WebView2 was a part of it runs it again.

Not there: turning and tilting a map; satellite pictures that come with it; PDF417, Aztec, Data Matrix and Code 93; photos larger than the video;
a web page's elements in the tree of `access/` (they are WebView2's window's).

### 13. Controls with the system's look

Mac: `host/mac/native/*` without `nav.blood`.

Written, and tried as [State](#state) says: all kinds and components, drawn by us after Windows 11 in light, dark and the contrast themes, with
the user's accent and text size, from right to left too, and described to assistive technology.

What other parts build on, all in `host/win/controls/`:

- **The look** (`paint.blood`): `palette()` has every color for the appearance that is on, `look(kind, state)` the fill, words and edges of
  a button in a state; `plate`, `ring`, `check`, `spin` and others draw. In a contrast theme `palette().plain` is set and nothing is see-through.
  Ask for them in each `draw`, and keep none: they change with the appearance.
- **A control** (`control.blood`): an object with `ControlCalls` says which part a point is on (`partAt`) and what a part does (`act`). Hovering, pressing, Space
  and Return, repeating, the ring of the focus and small labels (`tip`) are done for it; `how(node, part)` is the state to draw. `fade` has a color
  change over a few frames, `glide` a number.
- **Words**: `Label` for a short text, `Caption` for a symbol with words, as `title_of` reads them; `glyph` for Windows' own symbols.
- **Menus** (`menus.blood`): `entries` reads a menu that the app wrote, `open` opens it at a control.
- **Panels** (`flyout.blood`): one at a time, for what is no menu. The keyboard stays with the control, and its keys go to the panel first.
- **Typing** (`entry.blood`): a line in a control, with input methods, undo and the clipboard; the control hands its events on.

The core has for it, and for others: `contrast()` and `contrast_color` (`color.blood`), `text_scale()` (`window.blood`), `VeinHookUnused` (a key that nothing took: Return for the
main button), and `seat` (a slot for a node of the host's own, so that it lies among Blood's and not above them). In a contrast theme a box
filled with `FILL` gets a line around it (`core/look.blood`), as these themes have no second shade. Fills that an app mixes itself stay as they are.

A control shows what the app says: after a change by the user it goes back unless the app takes it over. What differs from the Mac:

- **`date`**: Compact is a field with a calendar beside it, Graphical a calendar with the time below, for there is no clock with hands. The order,
  the names, the first day of the week and 12 or 24 hours come from the region of the app's language.
- **`color`** opens a picker of its own, with the opacity where the app wants it; the end of an Expanded well opens the system's panel, which has none.
- **`font`** opens the system's panel.
- **A menu entry's second line** stands behind its title, for a menu's entries have one line.
- **A slider** does not show its value while it is dragged.

### 14. Navigation with the system's look

Mac: `host/mac/native/nav.blood`.

Written, and tried as [State](#state) says: `navstack`, `navpage`, `navtabs`, `navtab`, `navsplit`, `navcolumn`, `navtoolbar`, `navitem`; facet 460;
events 3500 to 3506 and 5600.

- **Rooms.** Blood lays a page, a tab or a column out at the size of event 3500. In `VeinHookSettled` each `Owner` places its rooms and tells
  those that changed, until nothing does. The safe area is what the window's title bar covers of a page or a column.
- **Pages.** The top one shows, the others are `hidden`. One that Blood takes away stays by `leaves` until it is out of sight and is
  released then; also when a push or a pop comes in between, for that ends the one that runs first. `Move.Default` is Windows' own: the page
  rises a little and fades in. With Reduce Motion pages fade. A page with `page_through` goes through its shader instead
  (`pass` of `draw/effect.blood`). Back go the mouse's button, the key of a keyboard, a swipe to the right on a touchpad or the screen, and Escape
  and Alt+Left, which Blood hears itself while the focus is in the stack.
- **Tabs** are a row along the top, with those there is no room for in a menu. The arrows, Home and End choose, and Ctrl+Tab and
  Ctrl+Page Down from anywhere in them.
- **Columns.** The sidebar is on the window's backdrop (Mica), the others on a layer over it. Where the split is too narrow for all of them the
  sidebar lies over the others until the user goes on beside it. Widths are kept by the split's name, in the file `columns`; whether the sidebar shows is the app's
  to keep. Its width does not follow frame by frame while it slides: the others get their new size once.
- **The toolbar** is one for a window, that of the last page, tab or view that has one and shows. In the first window it is in the title bar, which is
  48 points high then; other windows have it below the system's. What does not fit goes into a menu at its end. Labels stand beside the symbols.

What other parts build on:

- **`set_toolbar`** (`core/window.blood`) lays a node of the host's along the top of a window. `titleBar()` counts it in the first window, and `titleButtons()`
  is what the window's buttons take of its end. In a view's window Blood's nodes are in a page of their own below it, so `WindowNode::inside()` is not `root()`.

Without a meaning here, as on the Mac: what `Page` says of a bar, `Split.front`, `Tabs.sidebar` and `minimize`, `Item.place`, `alone` and `always`.

### 15. Accessibility

Mac: `host/mac/access.blood`, `host/shared/access.blood`.

Written: a UI Automation provider for every window and panel over the tree of nodes, with the rules of the Mac for what is one
element and how it is called. Facets 2 and 180 to 188 with the patterns their roles have: Invoke, Toggle, ExpandCollapse,
Selection and its items, Value, RangeValue, Scroll and its items, Grid, Table and their cells, Text. Events 2800 to 2802,
`access-focus`, `announce`, live regions, the source `assist`, and the script's `ax FILE`, an outline of what a screen reader
meets. Changes are found by comparing the elements with what they were, a moment after each batch, and only while somebody
listens. With a modal overlay (`VeinHookStage`) only what lies above it is there. The buttons of the title bar are Windows' to list,
by the style of the window; a maximized window with a backdrop is without that style, and lists them itself (`listsCaption`).

**What the other parts do.** A node that draws a control or words of its own has an object with `host.SpeaksCalls` beside its `NodeCalls`,
which access/speakers.blood finds:

- `axAbout` says its role, name, value and states; what Blood says of the node counts before that. `axPress`, `axSet`, `axStep`,
  `axSelect` and `axExpand` do what the user asks for. All are asked again each time, so nothing has to be kept up to date.
- Tabs, segments, days, links and menu items that are no nodes are *parts*, by numbers of their own: `axPieces`, `axPlace`.
- What is edited, selected or read by letters, words and lines gives its `WordsCalls` from `axWords`: fields, editors, the
  terminal. Without it a field has a name but no text. `text/text.blood` is an example.
- It says what changes without Blood with the functions of `host.win.access`: `changed`, `words_changed`, `selection_changed`, `focus_moved`; and `highlighted` for the item of
  a menu that gets its keys through `VeinHookKey`, as the keyboard stays elsewhere then.
- `host.win.access.is_asked()` is true while something is done for assistive technology: a menu opens at its node then, not at the pointer.

Unlike on the Mac: the actions of facet 184 are buttons in their node, as UI Automation has no list for them; a slider that Blood
steps is set by stepping until it is near enough.

A range of a text that is edited moves along when the text before it changes, in texts of up to 262144 letters. What an input method
composes is told (TextEdit) for fields and editors, not for the terminal, whose text it is not in yet.

Missing: rows of a long list that are not described cannot be asked for (ItemContainer, VirtualizedItem). A web page tells of what is in it
through the hidden window WebView2 has in ours; here it is one document with its title.

### 16. Rich text editor

Mac: `host/shared/rich.blood`, `host/mac/rich.blood`.

Components `rich`, `rich_node`, `rich_spot`; `rich_board`; events 6500 to 6514 and 7600 (6550 to 6555 are Blood's own, from the parts of
a table). Written, and tried as [State](#state) says.

The document is Blood's. Letters typed within a paragraph go in at once and are told with a number; until the document has counted it, what
it says of the text is not looked at. What goes over the end of a paragraph, a picture, a table or a rule is asked of the document as a key
or an edit, and shows with its answer. Each paragraph has a layout of its own, and one that stayed as it was is not set again.

HTML that is pasted goes to the document as it came, which takes text, marks and links out of it, as on the Mac: nothing in it is run or
loaded here. RTF is read by a small reader of our own, and only when there is no HTML: letters, marks, paragraphs and web links.

What differs from the Mac, or is left out:

- The menu also has Undo, Redo, Paste as plain text, Delete and Select All, and for a link Open and Copy.
- Ctrl+click opens a link while the text is edited, a click alone where it is only read. Ctrl while text is dragged copies it.
- Text that is dragged out goes as plain text and HTML, without the pictures in it.
- Windows has its suggestions for misspelled words in the menu, and corrects none by itself; it does not replace quotes and dashes.
- The look and the capitals of the keyboard on the screen are not an app's to choose on Windows.
- For a finger the grip of a block comes beside the one it pressed. Handles at the ends of a selection are left out, as in all text here.
- Looking a word up by a deep press, Writing Tools and the Services menu are the Mac's alone.

What other parts need to know:

- A node that keeps views of Blood's among its own content gives them a node of its own as `inside()`, and moves them there itself:
  `rich_node` takes only its size from Blood. A press on one is not the editor's, which asks `under` whether it was meant.
- What a node tells Blood from `press` or `focus` has to wait until the core is done with it, for the app may take the node away: `say` in
  `node_talk.blood` posts it then, and keeps the order of all that is told.

### 17. Code editor and differences

Mac: `host/shared/code.blood`, `host/mac/code.blood`, `diffpick.blood`, `host/shared/diffadvance.blood`.

Component `code` with facets 540 to 542 and 543 (its keys, for Windows only: `base/code_keys.blood`), events from 6400; facet 560 with
6600 to 6603, the source `diff.advance`. Written, and tried as [State](#state) says.

Blood has the text, the carets and all that is done with them. The host has a copy of the text, which facet 540 keeps in step, and the
rows around what shows. Places are bytes of UTF-8 there; what counts in UTF-16 (input methods, assistive technology, a diff's lines)
goes through `Mirror::units` and `place`. Long files and long lines stay fast because a row's letters are set once for as long as they look
the same, in pieces of at most 1024, and a piece in plain ASCII of a monospaced font only when it is drawn.

What differs from the Mac, or is left out:

- It scrolls by itself, both ways, with bars like those of scroll views, and glides with a wheel. A finger scrolls it, and selects after
  a moment at rest.
- The menu also has Undo, Redo, Delete and Select All, as in all text here.
- Text is dragged out of the selection, and dropped at a place, where it is selected then; moving it within the editor is one step of
  undo.
- After Escape with nothing to do, Tab leaves the editor instead of indenting.
- In a contrast theme all is in its colors: syntax is not told apart, a found place has a frame, what is selected its own letters.
- In a diff view the context menu copies what is selected across rows too, and selects all of a side.
- Looking a word up by a deep press and the Services menu are the Mac's alone.

What other parts need to know:

- `focuses` answers false for a press that leaves the focus where it is (a fold in the margin of the editor).
- The diff view selects over texts by itself, so Copy, Select All and the menu of a text ask it first (`mine`, `can` and `act` of
  `diff_win.blood`). `VeinSelectClear` also ends the drag of a press that is still held, and `presses` of `select.blood` says whether there is one.

### 18. Programs and the terminal

Mac: `host/mac/process.blood`, `host/shared/term.blood`, `host/mac/term.blood`.

Written, and tried as [State](#state) says: the source `program` with its services, `VeinHookExec`, and the component `term` with facet 570,
events 6700 to 6708 and its keys as [the Blood side](windows-blood.md) says.

- **Nothing outlives the app.** Each program starts in a job of its own that ends all in it with its last handle, which only the app has: so
  also when the app is killed or crashes. It is put there as it is made, and runs only once that is certain. What `Cmds.exec` runs is in one job for
  the whole app. Only what a service of Windows starts for a program (a scheduled task, an app of the Store) is not in it.
- **Being asked to end** needs a console on Windows, so a program on pipes gets one nobody sees. Through it come Ctrl+C and Ctrl+Break,
  and its end tells the program to end too. After a quarter of a second the job ends what is left.
- **`launch_win.blood`** starts any program that way: `start` with a `Command`, in a job from `new_job`; `pipe` is for pipes that are read and written
  without waiting, by `process_pipe.blood`.
- **A thread waits for one program**, runs Blood, and knows nothing of the main thread but its orders: `Run` (`process_run.blood`) hears what happened and
  says what to do, without a call to Windows, so it is tested on a Mac.
- **The terminal's selection is Blood's**, for it goes into lines the host does not have. So it has `ActsCalls`, for menus, and no
  text of `text.blood`'s: it does not join the selection of the texts around it, on the Mac neither.
- **Its cells are whole pixels wide**, so the same size may have another number of columns on a screen of another scale.
- **Files dropped on it** are pasted as paths, unless the app takes files there itself (`wants_files` of `drop/drop.blood`).

Unlike on the Mac: a program's `Terminate` closes its console for good; `User1` and `User2` do nothing; the shell is not a login shell, which
Windows does not have.

### 19. Development, packaging, updates

Mac: `host/shared/dev.blood`, `bin/vein`, `host/mac/desktop/update.blood`, `trunk/`.

The line between the two machines, the installer and an update have run ([State](#state)). How to use
them, and what an update has to pass, is in [windows-build.md](windows-build.md). For others in it:

- **The app's Blood is called through `send`, `take` and the others of `loop.blood`**, which `vein dev` exchanges with `VeinUseCode`: never call `vein_send` by name.
  A piece of `Cmds.work` that is on its way ends in the code it began in, so old code is never unloaded.
- **New code is a `.dll` that shares the program's runtime**: `tools/windows/shared.pl` turns Blood's variables per thread and its runtime into imports. With
  `--dev` the program exports what begins with `blood` and `vein_`, and the [C functions of the app](windows-build.md#functions-in-c-of-an-app). A new function in the host that Blood calls
  is there by itself when it is named `vein_...`.
- **After a trap** Blood's functions answer 0 and keep a code for the thread. The core asks for it after each call and ends the
  app with it (`VeinAppTrap`).
- **An uninstaller has to know what is written.** Who writes something more for the app into the registry, or a file outside of its data folder, takes
  it away in `forget` in `update/setup.blood`, and in `carry_out` of `setup_win.blood` when it is of a new kind.
- **The installer** has the bridge in it and the files of `update/` that `INSTALLER` in `bin/vein` names. They must not need anything else of the
  host. `swap_win.blood`, the exchange of two versions, is one of them, and the same for the app's updates. What the app alone does with Windows
  is in `setup_win.blood` and `update_win.blood`.
- `VeinHookInstead` runs before OLE, windows and the single copy. Arguments that begin with `--vein-` are the host's.

What differs from the Mac, or is left out:

- **No MSIX.** Its files belong to Windows, so the app could not update itself, and a package that is not signed cannot be installed at all.
  The host copes with being in one (`desk::packaged`): `update check` says that it cannot install, and Windows updates the app.
- **Only for the user** who installs, not for all of a PC.
- `vein check` has no list of functions that were never called, which needs the Mac's `calls`, and no pass with less motion.
- The update's archive is a `.zip`, unpacked by the `tar.exe` of Windows.
- An update that waits for the app to quit is put in place as it ends, and not when Windows kills it; the next check offers it again.
