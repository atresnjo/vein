# In another app

An existing Mac or iPhone app can show a Vein app in a part of its own window: one screen, one tab, a card. The Vein app
becomes a framework, and the app around it adds one view or view controller.

```sh
bin/vein library counter          # for a Mac app
bin/vein library counter --ios    # for an iPhone or iPad app, and the simulator
```

Each prints the path of an `.xcframework`. Drag it into the app's target in Xcode, under Frameworks, and choose *Embed &
Sign*. Its module is called what `NAME` in `vein.conf` says, without what is not a letter, a digit or `_`.

## On the iPhone

```swift
import counter

let page = VeinMakeViewController()
navigationController?.pushViewController(page, animated: true)
```

It is a view controller like any other, also as a child of one that gives it less room. In SwiftUI:

```swift
struct Counter: UIViewControllerRepresentable {
    func makeUIViewController(context: Context) -> UIViewController { VeinMakeViewController() }
    func updateUIViewController(_ c: UIViewController, context: Context) {}
}
```

## On the Mac

```swift
import counter

let pane = VeinMakeView()
pane.frame = box.bounds
pane.autoresizingMask = [.width, .height]
box.addSubview(pane)
```

It has no size of its own: give it a frame, or constraints on all sides. In SwiftUI an `NSViewRepresentable` makes it.

## Talking to each other

A name and a text go either way. For more than a word, make the text JSON.

```swift
VeinSetTold { name, text in if name == "done" { self.close() } }
VeinTell("user", "Mina")
VeinOpen(URL(string: "counter://day/3")!)    // system.on_link
```

```blood
pub fn view(s: State, mut v: vein.View<Msg>) { system.on_host(mut v) { name, text => .Host(name, text) }; .. }
pub fn on(mut s: State, move msg: Msg, mut c: vein.Cmds<Msg>) { .. system.tell_host(mut c, "done", "") .. }
```

What the app is told before it listens waits for it, up to 16 of these. Run on its own, the same app hears nothing and
tells nobody.

## What to know

- **There is one of it.** The app starts when its view first shows and keeps its state for as long as the program runs,
  also while no view shows it. Of several views the newest has it, and the others are empty.
- **One Vein framework in an app.** Two would bring the same classes twice. Put both parts in one Vein app, and tell it
  which to show.
- **A trap ends the whole app,** as in any framework: an index out of range in Blood stops the app around it, too.
- **What it keeps is its own:** its files, settings and passwords lie under the other app's ID and its own.
- **Permissions are the other app's.** Texts such as `NSCameraUsageDescription` go into its `Info.plist`, and
  entitlements into its own; `PLIST`, `SCHEMES` and `*.entitlements` of the Vein app are not used.
- **The window is the other app's.** Its title, size, buttons and full screen do not change, nor do the menu bar, hiding,
  quitting and updating. Menu items the Vein app describes have their shortcuts while the focus is in it. A sidebar or
  toolbar puts its buttons in the window's toolbar only if there is none.
- **The look** set with `system.appear` is for its part alone. Otherwise it follows the view it is in.
- **Overlays, sheets and its own windows** open as they do on their own, over the whole window or screen. On an iPad
  windows open as pages, not as scenes.
- **Notifications** it sends show, but a tap on one goes to the other app, which can pass it on with `VeinTell`. The
  device token for push is told to the other app as well.
- **On the iPhone** the status bar and rotation are for the view controllers around it to say.

## From an earlier Vein

The framework has functions where it had classes, because its classes are made while the app runs and Swift cannot link to them.

| Before | Now |
|---|---|
| `VeinView(frame: r)` | `VeinMakeView()`, an `NSView`, then `frame` |
| `VeinViewController()` | `VeinMakeViewController()`, a `UIViewController` |
| `VeinApp.tell(name, text)` | `VeinTell(name, text)` |
| `VeinApp.told = { … }` | `VeinSetTold { … }` |
| `VeinApp.open(url)` | `VeinOpen(url)` |

A subclass of one of the two is no longer possible: put the view in a view of your own, or add the controller as a child.
