// One of the host's two files that are not Blood. AlarmKit is offered to Swift alone: no Objective-C class, no C function.
// bin/vein builds and links it only for an app that names `alarms` in USES. host/shared/system/use/alarms.blood finds
// the class by its name and does all the rest; without it, or before iOS 26, alarms are notifications.
import ActivityKit
import AlarmKit
import Foundation
import SwiftUI

@available(iOS 26.0, *)
struct VeinAlarmData: AlarmMetadata {}

@objc(VeinAlarmKit) final class VeinAlarmKit: NSObject {
    /// 0 not asked, 1 denied, 2 allowed.
    @objc(alarmAllowed) static func allowed() -> Int {
        guard #available(iOS 26.0, *) else { return 1 }
        return code(AlarmManager.shared.authorizationState)
    }

    @objc(alarmAsk:) static func ask(_ done: @escaping @Sendable (Int) -> Void) {
        guard #available(iOS 26.0, *) else { return done(1) }
        Task { @MainActor in done(code((try? await AlarmManager.shared.requestAuthorization()) ?? .denied)) }
    }

    /// `words`: title, stop, snooze ("": none), sound ("": the system's). A timer for `seconds` > 0, else at `at`
    /// (seconds since 1970) > 0, else at `clock` minutes into the day on `days` (bit 0 Sunday to 6 Saturday; 0 once).
    /// `done` gets the error's words, or nil.
    @objc(alarmSchedule:words:clock:days:snooze:at:seconds:done:)
    static func schedule(_ id: String, words: [String], clock: Int, days: Int, snooze: Double, at: Double, seconds: Double, done: @escaping @Sendable (String?) -> Void) {
        guard #available(iOS 26.0, *), let uuid = UUID(uuidString: id), words.count == 4 else { return done("AlarmKit is not available") }
        let stop = AlarmButton(text: "\(words[1])", textColor: .white, systemImageName: "stop.fill")
        let again = snooze > 0 ? AlarmButton(text: "\(words[2])", textColor: .white, systemImageName: "repeat") : nil
        let alert = AlarmPresentation.Alert(title: "\(words[0])", stopButton: stop, secondaryButton: again, secondaryButtonBehavior: again == nil ? nil : .countdown)
        let attributes = AlarmAttributes<VeinAlarmData>(presentation: AlarmPresentation(alert: alert), tintColor: .accentColor)
        let weekdays: [Locale.Weekday] = [.sunday, .monday, .tuesday, .wednesday, .thursday, .friday, .saturday]
        let on = weekdays.indices.filter { days & (1 << $0) != 0 }.map { weekdays[$0] }
        let when: Alarm.Schedule? = seconds > 0 ? nil : at > 0 ? .fixed(Date(timeIntervalSince1970: at))
            : .relative(.init(time: .init(hour: clock / 60, minute: clock % 60), repeats: on.isEmpty ? .never : .weekly(on)))
        let counts = seconds > 0 || snooze > 0 ? Alarm.CountdownDuration(preAlert: seconds > 0 ? seconds : nil, postAlert: snooze > 0 ? snooze : nil) : nil
        let configuration = AlarmManager.AlarmConfiguration(countdownDuration: counts, schedule: when, attributes: attributes, sound: words[3].isEmpty ? .default : .named(words[3]))
        Task { @MainActor in
            try? AlarmManager.shared.cancel(id: uuid) // one of the same name, also while it rings
            do { _ = try await AlarmManager.shared.schedule(id: uuid, configuration: configuration); done(nil) } catch { done("\(error)") }
        }
    }

    /// 0 cancel, 1 stop, 2 pause, 3 resume. The error's words, or nil.
    @objc(alarmAct:what:) static func act(_ id: String, what: Int) -> String? {
        guard #available(iOS 26.0, *), let uuid = UUID(uuidString: id) else { return "AlarmKit is not available" }
        let m = AlarmManager.shared
        do {
            switch what { case 0: try m.cancel(id: uuid); case 1: try m.stop(id: uuid); case 2: try m.pause(id: uuid); default: try m.resume(id: uuid) }
            return nil
        } catch { return "\(error)" }
    }

    /// Each alarm's id and state: 0 waits, 1 counts down, 2 paused, 3 rings.
    @objc(alarmAll) static func all() -> [String: Int] {
        guard #available(iOS 26.0, *) else { return [:] }
        return states((try? AlarmManager.shared.alarms) ?? [])
    }

    /// `changed` gets what `all` answers each time it changes, on the main thread.
    @objc(alarmWatch:) static func watch(_ changed: @escaping @Sendable ([String: Int]) -> Void) {
        guard #available(iOS 26.0, *) else { return }
        Task { @MainActor in for await list in AlarmManager.shared.alarmUpdates { changed(states(list)) } }
    }

    @available(iOS 26.0, *)
    private static func code(_ s: AlarmManager.AuthorizationState) -> Int {
        switch s { case .notDetermined: 0; case .denied: 1; default: 2 }
    }

    @available(iOS 26.0, *)
    private static func states(_ list: [Alarm]) -> [String: Int] {
        Dictionary(list.map { a in (a.id.uuidString, { switch a.state { case .scheduled: 0; case .countdown: 1; case .paused: 2; default: 3 } }()) }, uniquingKeysWith: { a, _ in a })
    }
}
