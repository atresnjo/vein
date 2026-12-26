# Tests of the interface

A `vein.Probe` runs an app in a plain Blood test, without a phone, a simulator or a window. It uses the app's real
`view` and `on`, Vein's real layout and diff, and a host that stands in for the system's. A test taps, types, scrolls and
lets time pass as its user would, then checks what the window shows and what the app's state is. `bin/vein test` runs
such tests with the others, in seconds. A normal build of the app has none of it: only tests use it.

## An example

Pulse, in `apps/pulse/pulse_ui_tests.blood`:

```blood
namespace pulse

impl vein.App<Msg> for State {
    fn init(mut s: State, mut c: vein.Cmds<Msg>) { init(mut s, mut c) }
    fn view(s: State, mut v: vein.View<Msg>) { view(s, mut v) }
    fn on(mut s: State, move m: Msg, mut c: vein.Cmds<Msg>) { on(mut s, move m, mut c) }
}

const PHONE: vein.Env = vein.Env { w: 402.0, h: 874.0, platform: .Ios, now_ms: 20460 * 86400000 }

test "a habit is added through the sheet and kept in its file" {
    let t = vein.Probe.open<State, Msg>(State { book: Book { habits: [] } }, PHONE)
    t.answer("habits.json", 1, "")           // there is no file yet
    t.tap("Add a habit")
    assert !t.enabled("save")
    t.fill("name", "Read ten pages")
    t.tap("save")
    assert !t.shows("sheet")
    assert t.text("habit-1/name") == "Read ten pages Start a streak today"
    assert t.file("habits.json").contains("Read ten pages")
    assert t.state().book.habits.len() == 1
}
```

The `impl` is written once per app. It hands the probe the app's three functions.

## Starting

`vein.Probe.open<State, Msg>(state, env)` starts the app as the host does, in the window that `env` describes: `w` and
`h`, `safe`, `dark`, `platform`, `text_scale` and `rtl`, and the time in `now_ms` and `tz_min`. `t.set_env(env)` changes
it later: a rotation, dark mode, larger text. The probe runs the app as a development run does, so two siblings that
share a key fail the test, as they fail `bin/vein check`.

## Naming things

A target is a string, as the steps of a `bin/vein check` script name things:

- a key, or a `View.test_id`;
- `a/b`: a `b` inside an `a`, as `Cmds.measure` reads it. Each part may be any of these three;
- else the text something shows: a text, a field's text, the title of a button, of a segment or tab, of a menu item;
- else the name assistive technology hears: what `View.access` was given, or a button's label.

When nothing has that name, the test fails and prints the window as a tree: each thing with its kind, key, text, name,
place and size. When several things that show have it, the test fails and lists them with their paths. Name one by
something it is in.

## Acting

| | |
|---|---|
| `t.tap(target)` | a button, a row, a card, a switch, a segment or tab by its title, an item of an open menu. A text taps what holds it |
| `t.hold(target)` | a long press: opens a context menu, or tells `View.hold` |
| `t.fill(target, text)` | puts text in a field, in place of what is there, as typing does |
| `t.submit(target)` | Return in a field |
| `t.set(target, value)` | a switch or checkbox on (1) or off (0), the position of a segment or menu entry, a slider's or stepper's value |
| `t.scroll(target, y)` | scrolls a scroll view or list, as far as it goes |
| `t.scroll_to(list, target)` | scrolls from the top, a screen at a time, until `target` shows: for long lists, whose rows exist only near what shows |
| `t.key(chord)` | `"cmd+s"`, `"esc"`, `"down"`: the menu command with that shortcut, else what has the focus (`View.keys`) |
| `t.back()` | closes the overlay or sheet on top, else the top page of a navigation stack |
| `t.custom(target, code, b, body)` | an event of a component's own |

Tapping something disabled fails the test. Assert `!t.enabled(target)` instead.

## Time and the world

The probe has a clock of its own. `t.wait(ms)` lets that much time pass at once. What `Cmds.after` and `View.every` wait
for happens in its order, a motion tells `View.settled` once its `Motion` time is over (0.2 seconds without one), and a
new day draws again.

Nothing outside the app answers by itself. A request waits until the test answers it with a status and the bytes of a body:

```blood
assert t.waiting("habits.json")
t.answer("habits.json", 0, "{\"next\":1,\"habits\":[]}")   // Cmds.load, by the file's name or "load"
t.answer("notice.permission", 0, granted)                   // a service of Cmds.call, by its name
t.answer("http", 0, response)                               // system.fetch, whose body system.answer reads
t.answer("exec", 0, "output")                               // Cmds.exec, by "exec" or the program
```

For a source of `View.listen`, such as `system.fetching`, the status is the event's code. `t.file(name)` gives what the
app saved last with `Cmds.save`. The probe answers `Cmds.measure` itself, and carries out the scrolls that the app asks for.

## Checking

| | |
|---|---|
| `t.text(target)` | its text, or the texts of all it holds, with spaces between |
| `t.shows(target)` | in the window and in its scroll views, not transparent or hidden, not a page under the top of a stack, not in a closed menu |
| `t.has(target)` | described at all, shown or not |
| `t.enabled(target)` | not disabled |
| `t.value(target)` | a field's text, `"on"`, `"off"` or `"mixed"`, the chosen title, a slider's number, or the value given to `View.access_with` |
| `t.place(target)` | a `vein.Rect`: where it is in the window after layout, scrolled as it is, and its size |
| `t.state()` | the app's state |
| `t.tree()` | the window as text, to read while a test is written |

## What a stand-in host cannot prove

The probe tests the app's Blood. The host's half is tested by `bin/vein check`, which drives the real app off the screen.

- **Fonts.** Text is measured as `vein.Measure.Grid` measures it: each byte half the font size wide and a line 1.5 times
  its size. Places and sizes follow from that. They are not the system's, so test what the layout does with a size, and
  do not test the numbers a font gives. `text_scale` makes text larger only where Vein's Blood does it, as on Windows and
  in `Type`, never where the system's own controls do it.
- **Native controls.** Every native view measures 100 by 30. The probe sends what a host sends for a switch, slider,
  segments or menu, but it does not draw them, and it does not know what a native view does by itself.
- **The system's gestures.** No hit testing: a tap goes to what the target names, even under a sheet. Drags, swipes,
  pinches, the speed of a scroll, the keyboard's focus order and what scrolls into view for a field are the system's,
  and they do not happen here. `t.back()` stands for the back gesture and the back key.
- **Animations.** Frames are the final ones at once. Only the end of a motion is told, after the motion's time.
- **Assistive technology.** Names and values are read from what Vein tells the host, not from the system's
  accessibility tree.
- **Services and threads.** Files, the network, permissions and programs are only what the test answers. Work of
  `Cmds.work` is not done.
