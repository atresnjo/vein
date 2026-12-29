# Vein

Vein is to [Blood](https://blood-lang.org) what React Native is to TypeScript: you write your app in Blood, and it shows real
UIKit and AppKit views on iPhone and Mac. You describe the window from the app's state, and Vein changes the views on the
screen to match.

Vein and Blood are both young: expect things to change and to break.

## How it compares to React Native

What is alike:

- You describe the interface in code. When the state changes, Vein compares the new description with the last one and changes
  only the views that differ.
- Switches, sliders, date pickers, text fields, menus, scrolling and an iPhone's navigation are the system's own.
- You lay out boxes with flexbox and style them yourself.
- `bin/vein dev` shows every save in the running app, on the Mac and in the iPhone simulator; with `--linux` it starts the app anew.

What differs:

- An app is pure Blood, compiled to machine code. No JavaScript engine runs it, and there is no bridge to one.
- The host, the part that talks to UIKit and AppKit, is Blood too. There is no Objective-C in it, and Swift only in two
  small files, which are built only for an app with [alarms](docs/alarms.md) or with [Swift of its own](docs/extensions.md).
- It runs on iPhone, Mac and Windows 11. Apps build for Android too, and the Gallery has run on the Android emulator
  (Android 15 and 9), not yet on a phone; see [Vein on Android](docs/android.md). The [Windows part](docs/windows.md) is
  new: it has run in a virtual machine, and on no real PC yet. There Vein draws the controls itself, after those of
  Windows 11. The host is Blood too, but for the file that reports a crash. It runs on Linux with GTK 4 as well, so far only
  tried in containers; see [Vein on Linux](docs/linux.md).
- Vein draws some things itself: charts, drawings, formulas, the code editor's text, and on the Mac also plain text.
- It is young, and there are far fewer libraries.

Vein is a project of its own, not connected with React Native.

## What you need

- A Mac with Apple silicon
- [Blood](https://blood-lang.org) 0.0.26. With another version installed, `blood toolchain install 0.0.26` puts it beside
  that one, and `bin/vein` finds it there
- Xcode, for its compiler tools, its simulator and signing

Apps run on macOS 15 and iOS 17.4 or later, and on Windows 11. Apps for Windows are built on the Mac too, with a few more
[tools](docs/windows-build.md). `bin/vein doctor` checks the tools.

## Make an app and run it

```sh
git clone https://github.com/atresnjo/vein.git && cd vein
blood pkg fetch                 # once in a fresh clone, before the first build
bin/vein new hello              # makes apps/hello
bin/vein dev hello              # runs it on the Mac and shows every save
bin/vein run hello              # builds and opens it on the Mac
bin/vein run hello --ios        # the same on the simulator that is open
bin/vein run hello --device     # the same on a connected iPhone
bin/vein build hello            # only builds, and prints where the app is
bin/vein build hello --windows  # a folder with an .exe, for ARM64; with --x64 for Intel and AMD
```

For an iPhone, put your Apple team in `apps/hello/vein.conf` or `local.conf`, as `TEAM=<your team id>`. The certificate and the provisioning
profile have to be on this Mac.

`bin/vein help` lists the other commands, such as `package` for a disk image and `library` for a framework.

## An example

This is all of `apps/counter/counter.blood`:

```blood
namespace counter

pub enum Msg { Add, Reset }
pub struct State { count: u64 = 0 }

pub fn init(mut _s: State, mut _c: vein.Cmds<Msg>) {}

pub fn view(s: State, mut v: vein.View<Msg>) {
    v.col("root", vein.Style { h: .Fill, gap: 16.0, align: .Center, justify: .Center, bg: vein.WINDOW }) { mut v =>
        v.text("${s.count}", vein.Style { font: vein.font(64.0, 700) })
        v.row("buttons", vein.Style { gap: 8.0 }) { mut v =>
            v.primary("add", "Add one", vein.Style {}, .Add)
            v.button("reset", "Reset", vein.Style { disabled: s.count == 0 }, .Reset)
        }
    }
}

pub fn on(mut s: State, move msg: Msg, mut _c: vein.Cmds<Msg>) {
    match msg {
        .Add => s.count += 1
        .Reset => s.count = 0
    }
}

// What the native host calls.
@export("vein_open") pub fn vein_open() -> u64 { vein.open<State, Msg>(State {}) }
@export("vein_take") pub fn vein_take(app: u64, mut out: [u8]) -> u64 { vein.take<State, Msg>(app, mut out) }
@export("vein_send") pub fn vein_send(app: u64, events: [u8]) -> u64 {
    provide { vein.HostText, vein.Measure.Native } { vein.send<State, Msg>(app, events, init, view, on) }
}
```

`State` is what the app knows. `Msg` is what can happen. `view` describes the window, and `on` changes the state.

## Settings of an app

`vein.conf` in the app's folder has its name, ID, version and window size. Three more are for what the system guards:

- `USES` names the parts the app needs: `video`, `web`, `map`, `camera`, `microphone`, `photos`, `location`, `speech`,
  `push`, `time-sensitive`, `motion`, `alarms`.
- `PLIST` is XML for `Info.plist`, such as the text the system shows when it asks for the camera. Windows takes the types of
  files the app opens from its `CFBundleDocumentTypes`.

- `GROUP=yes` lets the app and its extensions share settings and files.

`apps/gallery/vein.conf` uses the first two, `apps/tally/vein.conf` the third. What only concerns you, such as your team at Apple, goes
into `local.conf` beside it, which git leaves out.

Widgets, share extensions and other parts of an iPhone app are folders in the app's `extensions/`, and what Apple offers to Swift alone
can be a few Swift files in its `swift/`: [App extensions and Swift files](docs/extensions.md).

On the Mac and iOS the build warns of a part for `USES` that the app seems to use but does not name. Of the other parts of the
host, such as controls of the system, editors and services, an app has those its code uses, by itself.

## Tests and checks

`bin/vein test` runs the tests without a window, in a few seconds. Among them can be tests of an app's interface: a
`vein.Probe` starts the app in a plain test, taps, types, scrolls and lets time pass, and checks what it shows, as
[Tests of the interface](docs/ui-tests.md) tells. `bin/vein check` (about a minute) builds the Gallery for
development and drives it off the screen: it opens every page of `apps/gallery/checks`, looks for the texts that line
names in the accessibility tree, and does the steps below it, such as Shift and the arrows by emoji in the code editor, a
drag with a tick, jumps to a list's ends, sheets, menus and links. It also has the running app check every method the host
adds against the types Apple declares, every message with fixed types against the methods of that name, and in the
simulator each view that is used again for another node with a new one. It fails on a
crash, a hang, a missing text or a check that does not fit, and names the page and step. `bin/vein check --ios` does the
same in the booted simulator (or `VEIN_SIM`), also right to left and with Reduce Motion, before a release; while it runs,
the simulator's apps tell assistive technology of their native controls, as they do once something asks. A new page needs
one line in `apps/gallery/checks`: its name, `:`, and texts it shows, between `|`.

## What is where

| Folder | What |
|---|---|
| `vein/` | boxes, text, lists, layout, events, motion |
| `native/` | the system's own controls |
| `base/` | controls you can style yourself, tables, editors, Markdown |
| `plot/` | charts |
| `system/`, `desktop/`, `mobile/` | files, network, menus, camera and other things of the system |
| `i18n/` | texts in several languages |
| `host/` | the part that makes the views |
| `objc/`, `apple/` | Apple's frameworks, for Blood |
| `apps/` | example apps; `gallery` shows the components |

## More

- [App extensions and Swift files](docs/extensions.md)
- [Tests of the interface](docs/ui-tests.md)
- [An app in another app](docs/embedding.md)
- [Texts in several languages](docs/translations.md)
- [Views from right to left](docs/direction.md)
- [Notifications](docs/notifications.md)
- [How the host works](docs/blood-host.md)
- [Vein on Android](docs/android.md): the plan, and what is built so far
- [Changing Vein](docs/contributing.md)

## Credits

Vein is highly inspired by [nsh](https://github.com/longbridge/nsh) and its approach, and takes many ideas from it. Some parts
are translated from its code; see [THIRD_PARTY.md](THIRD_PARTY.md).

## License

Vein is under the [MIT License](LICENSE). The parts listed in [THIRD_PARTY.md](THIRD_PARTY.md) keep their own licenses.
