# App extensions and Swift files

Widgets, share extensions, notification services, the parts of Screen Time: iOS starts these by itself, as small
programs of their own inside the app. An app declares each with a folder. `bin/vein` builds it, puts it into the app and signs it. Some of what
Apple offers can only be reached from Swift, so an app and an extension may bring Swift files, as few as they need. An app with
neither is built as before and needs nothing more.

`apps/tally` uses everything on this page.

```
apps/tally/
  vein.conf                      GROUP=yes
  tally.blood  package.blood     the app
  swift/ring.swift               Swift of the app: a SwiftUI view, a call
  extensions/widget/             becomes io.github.atresnjo.vein.tally.widget
    extension.conf               KIND=widget
    package.blood  widget.blood  its Blood
    widget.swift                 its Swift
  extensions/share/              one in Blood alone
```

## An extension

The folder's name is the last part of its bundle ID, after the app's ID: letters, digits and `-`. `extension.conf` in it is like
`vein.conf`:

| | |
|---|---|
| `KIND` | what it is, one of the list below, or Apple's own name of the extension point, `com.apple.…` |
| `CLASS` | the class Apple makes, without its module: a Swift class of the extension, or one made in Blood. Kinds that begin at `@main`, as widgets do, have none |
| `PLIST` | XML for its `Info.plist`, as in `vein.conf`. It joins what is there, so `<key>NSExtension</key><dict><key>NSExtensionAttributes</key>…</dict>` adds to `NSExtension` |
| `SWIFT` | Swift files from elsewhere in the app's folder that it shares, such as `swift/doors.swift` |
| `NAME` | what people see, if not the app's name |
| `PROFILE` | its provisioning profile, if it does not lie with the others |
| `KIT=1` | an extension point of ExtensionKit that is not in the list |

| `KIND` | Extension point | Needs `CLASS` |
|---|---|---|
| `widget` | `com.apple.widgetkit-extension` | no |
| `share`, `action` | `com.apple.share-services`, `com.apple.ui-services` | yes |
| `notification-service`, `notification-content` | `com.apple.usernotifications.service`, `….content-extension` | yes |
| `keyboard` | `com.apple.keyboard-service` | yes |
| `activity-monitor` | `com.apple.deviceactivity.monitor-extension` | yes |
| `shield`, `shield-action` | `com.apple.ManagedSettingsUI.shield-configuration-service`, `com.apple.ManagedSettings.shield-action-service` | yes |
| `activity-report`, `app-intents` | `com.apple.deviceactivityui.report-extension`, `com.apple.appintents-extension` (ExtensionKit) | no |

Beside it may lie `package.blood` with Blood, any `.swift` files, `resources/` and `ios.entitlements`. Version and build number are the app's.

**Keep it small.** iOS gives some extensions only a few MB of memory. So an extension has none of Vein and none of the host: its
package names only what it uses, such as `group`. It is always built small, also in a development run.

### Its Blood and its Swift

Swift sees each `@export` of the extension's Blood as a function; Blood writes the header itself. Text goes as an address and a length:

```blood
@export("tally_count") pub fn tally_count() -> u64 { provide { group.Apple } { std.num.parse_u64(group.get("count")) ?? 0 } }
@export("tally_line") pub fn tally_line(count: u64, mut out: [u8]) -> u64 { .. }
```

```swift
let n = tally_count()
let line = textOfBlood { tally_line(n, $0, $1) }        // text from Blood
"work".blood { words, n in monitor_began(words, n) }    // text to Blood
```

The other way round, a Swift function marked `@_cdecl("st_shield") public func …` (or `@c` from Swift 6.3 on) is an `extern service` in Blood:

```blood
pub extern service Doors { fn shield(store: [u8], chosen: [u8]) -> i32 = "st_shield"; }
```

### In Blood alone

An extension without Swift says in Blood where it starts, since its class has to be there before iOS looks for it: it exports
`vein_extension(argc, argv)`, makes its class with `objc.kind` and calls `NSExtensionMain`. It also exports three functions the
package `objc` calls by name, `vein_add_method`, `vein_function` and `vein_trapped`. `apps/tally/extensions/share/share.blood` is a whole one
to copy from. It only works for kinds whose class Objective-C knows, such as `share`, `action` and the notification ones. Widgets and what
belongs to Screen Time need Swift.

### Code for several

Code both the app and its extensions use is a package of its own in the app's folder, `apps/tally/rules/package.blood`, which
their packages name in `deps`; Swift they share is named in `SWIFT`. The name of a package has to be the only one in Vein. A trap in Blood
ends the call, which answers 0, and not the extension. `bin/vein test APP` runs the tests of the extensions too.

## What they share

`GROUP=yes` in `vein.conf` gives the app and all its extensions the app group `group.` and the app's ID; `GROUP=group.my.name` another one.
The entitlement is written for you.

| | In the app | In an extension, package `group` |
|---|---|---|
| Keep a setting | `system.set_shared(mut c, "count", "3")` | `group.set("count", "3")` |
| Read | `system.get_shared(mut c, .Found)`, then `system.settings(c.reply)` | `group.get("count")` |
| A file | `system.write(mut c, "group:today.json", bytes, .Kept)` and all others of `system/files.blood` | `group.write("today.json", bytes)`, `group.read`, `group.remove` |
| The other side changed something | `system.on_shared(mut v, .Read)` | iOS starts it when it has to |

On the Mac, where there are no extensions, the app's side works the same and keeps it for itself.

Swift reads the same with `UserDefaults(suiteName:)`; the name of the group is `VeinGroup` in `Info.plist`.

## Swift in the app

Files in `apps/APP/swift/` become a part of the app. They have to have one function, which fills in what Vein can ask for:

```swift
import SwiftUI
import WidgetKit

@MainActor func veinParts() {
    Vein.view("ring") { text, say in Ring(text: text) { say("tapped") } }
    Vein.answer("widgets") { text in WidgetCenter.shared.reloadAllTimelines(); return "done" }
}
```

```blood
// A view, sized and placed as any other. It says "tapped".
native.swift(mut v, "ring", "ring", "3/8", vein.Style { w: .Fixed(200.0), h: .Fixed(200.0) }) { said => .Rang(said) }

// A question, answered now or later: c.reply.text(). What Swift throws is `.Failed`, with its words.
system.ask_swift(mut c, "widgets", "", .Asked)

// What Swift says by itself, from anywhere: Vein.tell("picked", "3")
system.on_host(mut v) { name, text => .Heard(name, text) }
```

- The view gets each new text and keeps its `@State` meanwhile. For more than a word, make the text JSON.
- A width or height the style leaves open is what the view needs for its text. One that grows by its own `@State` has to say so, or have a size.
- Light and dark, text size and right to left are those around it. A UIKit view goes in a `UIViewRepresentable`; Apple's own pickers go
  in as they are.
- Swift can call the `@export`s of the app's Blood as well.
- The same files are built for the Mac. What is only on iOS goes between `#if os(iOS)` and `#endif`.

## On an iPhone

`bin/vein run APP --device` builds, signs and starts it, `bin/vein package APP --ios` makes the `.ipa`. The app and each extension need a
provisioning profile of their own. Who signs is not for a repository, so it goes into `apps/APP/local.conf`, which git leaves out, or the environment:

```sh
TEAM=<your team id>                # VEIN_TEAM
PROFILE=/path/to/folder            # VEIN_PROFILE: a folder with all profiles. Without it those that Xcode keeps are used
ID=com.example.tally               # VEIN_ID: an ID of your own, when the app's belongs to someone else
```

`bin/vein doctor APP` says for the app and each extension which profile it would take, or what is wrong with those it found: another
team, expired, no certificate, or a right that is missing, such as App Groups. Signing says the same, all at once.

At developer.apple.com, for each of the IDs: register it, switch on what its entitlements name (App Groups with the group, Family
Controls), and make a profile.

## On the Mac

The app's Swift files, `native.swift` and `system.ask_swift` work on the Mac too. Extensions are for the iPhone only so far. What a Mac
app would need: the build for the Mac into `Contents/PlugIns`, the App Sandbox entitlement, without which macOS takes no extension, and a
group whose name begins with the team, so a signature with a team in development as well.

## On Android

None of it. An app that has extensions or Swift builds and runs without them: [Vein on Android](android.md) says what its calls answer.
