# Alarms and timers

An app sets alarms and timers that ring at their time even when the app is closed. Name `alarms` in `USES` in
`vein.conf`. The functions are in `system/alarms.blood`, and the Gallery's page "alarms" uses them all.

```blood
// vein.conf: USES="alarms"
system.on_alarm(mut v) { e, id => .Alarm(e, std.text.from_utf8_lossy(id)) }

system.ask_alarms(mut c, .Asked)              // then system.permission(c.reply), system.alarm_way(c.reply)
system.set_alarm(mut c, system.Alarm { id: "wake", title: "Wake up", hour: 6, minute: 45, days: system.WEEKDAYS, snooze: 9 }, .Set)
system.set_alarm(mut c, system.Alarm { id: "train", title: "Train", at_ms: c.env.now_ms + 3600000, snooze: 0 }, .Set)
system.start_timer(mut c, system.Timer { id: "tea", title: "Tea", seconds: 240 }, .Set)
system.get_alarms(mut c, .Listed)              // then system.alarms(c.reply)
system.pause_alarm(mut c, "tea", .Done)        // resume_alarm, stop_alarm, cancel_alarm
```

An id names one alarm: a new one with the same id takes its place. `days` repeats it on those weekdays, at `hour:minute`
on the device's clock; 0 rings once. `snooze` is the length of a snooze in minutes, 0 has no snooze button. The words of
both buttons and a sound file the app ships can be given.

## Two ways to ring

`system.alarm_way(c.reply)`, from the answer of `get_alarm_permission` or `ask_alarms`, tells which one the app gets.

| | `.Alarms`: iOS 26 and newer | `.Notices`: iOS 17.4 to 25, macOS |
|---|---|---|
| What it is | AlarmKit, the system's alarms | scheduled notifications |
| Silent switch, Focus | rings through both | silent with the switch; a Focus holds it back unless the app names `time-sensitive` in `USES` |
| How long | until the user stops or snoozes it | one sound of at most 30 seconds, then a notification in the list |
| Where | full screen on the Lock Screen, in the Dynamic Island, on the Home Screen | a banner |
| Stop and snooze | buttons of the alert | actions of the notification: they show when the user holds it |
| Pause a timer | yes | yes, the app takes the notification back and sets it again |
| Pause a snoozed alarm | yes | no |
| `on_alarm` | `.Rang`, `.Stopped` and `.Snoozed` whenever the app runs, also for taps on the Lock Screen; one that rings when the app starts is told as `.Rang` | `.Rang` only while the app is in front; `.Stopped` and `.Snoozed` when the user answers the notification, also when that starts the app |
| State in `alarms` | waits, counts down, paused, rings | waits, counts down (a timer), paused; never rings |
| Permission | its own, "schedule alarms and timers" | that of notifications |

What only AlarmKit can do cannot be had otherwise from a store app: critical alerts, which also ring through the switch,
need an entitlement Apple grants to medical, health and public safety apps only.

## On the iPhone

AlarmKit is offered to Swift alone. So `host/ios/system/use/alarms.swift`, 77 lines, is one of the two files of the
host that are not Blood: a class `VeinAlarmKit` with a few `@objc` methods that `host/shared/system/use/alarms.blood` finds by its
name. `bin/vein` compiles and links it only for an app that names `alarms` in `USES`. It adds about 70 KB to the app, and
the Blood of the part about 50 KB, and it links Swift's libraries of the system, which every iPhone has. An app without
`alarms` has neither.

The build writes `NSAlarmKitUsageDescription` into `Info.plist`, which AlarmKit needs; `PLIST` can say it in the app's own
words.

The alert of an alarm or a timer is the system's own. A timer's countdown on the Lock Screen and in the Dynamic Island
would need a widget extension with a Live Activity of the same `AlarmAttributes`. Vein has none, so a timer shows nothing
while it runs and the system's alert when it rings. An extension would be a second bundle in `PlugIns/` with its own
`Info.plist`, Swift and SwiftUI of about 60 lines, the same metadata type as the app's Swift file, and signing with the
same team: some hundred KB and a longer build. The buttons of an alert do what AlarmKit does by itself; App Intents of
the app's own, which AlarmKit can run on a tap, are not used.

`VEIN_ALARMS=notices` in the environment makes alarms notifications on iOS 26 too, to try that way in the simulator.
Alarms set before an update to iOS 26 stay notifications and are not listed: set them again.

## On the Mac

The same notifications as before iOS 26, with the same limits. A Mac rings no alarm while it sleeps.

## Android

The functions fit `AlarmManager.setAlarmClock`: one alarm by id, an exact time, repeats and snoozes that the app sets
again itself. Nothing of it is built yet: every call answers `.Unsupported`, and `alarm_way` says `.Unavailable`.

## Tried

In the simulator of iOS 26.5, with the Gallery: the permission, an alarm once, on a weekday and at a time, a timer, with
the app in front, in the background and closed; snooze, stop, pause, resume, cancel and the list; both ways. What a
simulator cannot show: the sound through the silent switch and a Focus, the full screen alert on a locked phone,
StandBy, and an alarm after the phone restarts. These need a real iPhone.
