# Notifications

`system` shows the app's own notifications, now or later, on the iPhone, the Mac and Windows, and on Android, where
[some of it is missing](android.md#parts-of-vein-that-are-not-on-android-yet), and on Linux, where those for later
[need the app to run](linux.md#the-desktop-and-its-services). `mobile` receives pushes from outside, on
the iPhone. The Gallery's page "notifications" has a button for each kind.

## Asking

```blood
system.ask_notices(mut c, .May)              // asks the first time, and answers what they chose from then on
system.get_notice_permission(mut c, .May)    // only looks
.May => match system.permission(c.reply) { .Granted => .., .Denied => .., .NotAsked => .., .Unavailable => .. }
mobile.open_notice_settings(mut c)           // where one who refused allows them after all
```

Ask when the user turns on what needs it. iOS shows its question once; after that only the settings change the answer, so
look again when the app comes back to the front.

## Showing one

```blood
system.notify(mut c, system.Notice { id: "tea", title: "Tea is ready", subtitle: "Green", body: "Three minutes are over" }, [], .Shown)
.Shown => if !system.done(c.reply) { .. }    // refused, or the picture is missing: c.reply.text() says why
```

The rest are fields of `Notice`, and mix as you like:

| Kind | Field |
|---|---|
| After a delay | `at_ms: c.env.now_ms + 180000` |
| At a set time | `at_ms`, in milliseconds since 1970; it comes with the app closed too |
| Again and again | `repeat: .Hourly`, `.Daily`, `.Weekly`, `.Monthly` or `.Yearly`, with the time of day and the weekday of `at_ms` |
| Without a sound | `silent: true` |
| With a sound of the app | `sound: "chime.wav"`, a file in the app's `resources`: wav, aiff or caf, 30 seconds at most |
| With a picture | `picture: "app:tea.png"`, or a path as in `files.blood`; a sound or a video works too |
| With a number on the icon | `badge: .Some(3)`; `.Some(0)` takes it away, as `mobile.badge(mut c, 0)` does without a notification |
| Together with others | `group: "kitchen"` |
| Quietly | `importance: .Passive`: only in the list, no banner and no sound |
| Through a Focus | `importance: .TimeSensitive`, with `time-sensitive` in `USES` |
| In place of another | the same `id` |

## Buttons and answers

```blood
let buttons = [system.Action { id: "open", title: "Open", opens: true }, system.Action { id: "answer", title: "Answer", reply: "A few words" }, system.Action { id: "drop", title: "Drop", danger: true }]
system.notify(mut c, system.Notice { id: "mail.7", title: "Are you there?" }, buttons, .Shown)
```

`reply` asks for text. Listen at the root of the view, so that it is heard whichever page shows:

```blood
system.on_notice(mut v) { t => .Tapped(std.text.from_utf8_lossy(t.id), std.text.from_utf8_lossy(t.action), std.text.from_utf8_lossy(t.reply)) }
```

`action` is empty when they tapped the notification itself. It comes the same way with the app in front, in the background
and closed: a tap opens the app, and the message waits until a view listens. A button without `opens` wakes the app without
showing it. What `on` starts then, such as a request, has about 25 seconds to end.

## Listing and taking back

```blood
system.get_notices(mut c, .Listed)
.Listed => for n in system.notices(c.reply) { .. }   // n.shown: it lies in the list; else it waits until n.at_ms
system.unnotify(mut c, "tea")                        // whether it waits or shows
system.unnotify_all(mut c)
```

## Pushes

`USES="push"` in `vein.conf` is all an app needs: the build then writes `aps-environment` into its entitlements and
`remote-notification` into `UIBackgroundModes`. Apps without it get neither.

```blood
mobile.register_push(mut c, .Registered)             // the token for your server, in hex, comes to on_push
mobile.on_push(mut v, { p => .Push(move p) })        // at the root of the view

.Push(p) => match move p {
    .Token(t) => ..                                  // send it to your server, each time it comes
    .Failed(why) => ..
    .Received(json, background) => ..                // it came; also one that shows nothing
    .Tapped(json, action) => ..                      // tapped, or one of its buttons pressed
    .Replied(json, action, text) => ..
}
```

- Showing them needs the user's permission, as above. One that only wakes the app (`"content-available": 1`) does not.
- `mobile.push_buttons(mut c, "message", buttons)` gives buttons to those with `"category": "message"`.
- `mobile.show_pushes` and `mobile.show_thread` choose how they show while the app is in front, all or those of one
  `thread-id`, such as the conversation that is open. `mobile.close_thread` takes those of one out of the list.
- `"interruption-level"` in the payload is what `importance` is above: `passive`, `active` or `time-sensitive`.
- A picture in a push needs a second program in the app, a notification service extension, which
  Vein does not have ready-made: write one as in [App extensions and Swift files](extensions.md). Nor
  does it have critical alerts, which sound on a muted phone and need a permission from Apple.

## Trying it

In the simulator, a file is a push:

```sh
echo '{"aps":{"alert":{"title":"Hello","body":"From outside"},"category":"message"}}' > push.json
xcrun simctl push booted com.example.app push.json
```

It takes the way of a real one, with buttons and a closed app. But a push that only wakes the app does not arrive: the
simulator makes a background fetch of it. Try that one on an iPhone. The simulator's Settings also open on their first page
only; the app's page is under Apps.

On an iPhone, a push needs:

- Push Notifications turned on for the app's ID at developer.apple.com, and Time Sensitive Notifications for those; then a new
  profile. The build says so when the profile it signs with lacks one, and the app goes without.
- A key for Apple's push service (APNs) on your server. An app signed for development gets its pushes from
  `api.sandbox.push.apple.com`, one from TestFlight or the App Store from `api.push.apple.com`.
- Patience with those that only wake the app: iOS decides when, and brings none to an app the user swiped away.
