// What an app's own Swift says to Vein. bin/vein builds it into one module with the files in apps/APP/swift, and only for
// an app that has some. host/shared/native/use/swift.blood does the rest. docs/extensions.md shows how to use it.
import SwiftUI

/// The app's Swift fills it in a function it has to have, `@MainActor func veinParts()`. Vein calls that once, before it
/// first needs a view or an answer.
@MainActor enum Vein {
    /// The view behind `native.swift(mut v, key, name, text, …)`. It is made with the text Blood gives it, and again with each
    /// new one, while its `@State` stays. `say` sends a text back to that place in Blood.
    static func view<V: View>(_ name: String, @ViewBuilder _ make: @escaping (_ text: String, _ say: @escaping (String) -> Void) -> V) {
        views[name] = { AnyView(make($0, $1)) }
    }
    /// What answers `system.ask_swift(mut c, name, text, …)`. What it throws arrives as `.Failed`.
    static func answer(_ name: String, _ work: @escaping @MainActor (_ text: String) async throws -> String) { answers[name] = work }
    /// Says something to the app at any time, which hears it with `system.on_host`.
    nonisolated static func tell(_ name: String, _ text: String) { DispatchQueue.main.async { VeinTell(name, text) } }

    fileprivate static var views: [String: (String, @escaping (String) -> Void) -> AnyView] = [:]
    fileprivate static var answers: [String: @MainActor (String) async throws -> String] = [:]
    fileprivate static let filled: Void = veinParts()
}

private final class Said: ObservableObject {
    @Published var text = ""
    @Published var turned = false
    var name = ""
    var say: (String) -> Void = { _ in }
}
private struct Shown: View {
    @ObservedObject var said: Said
    var body: some View {
        if let make = Vein.views[said.name] { make(said.text, said.say).environment(\.layoutDirection, said.turned ? .rightToLeft : .leftToRight) }
    }
}

#if os(macOS)
private typealias Plain = NSView
private typealias Hosting = NSHostingController<Shown>
#else
private typealias Plain = UIView
private typealias Hosting = UIHostingController<Shown>
#endif

@objc(VeinSwiftView) private final class VeinSwiftView: Plain {
    private let said = Said()
    private var hosting: Hosting?
    private static var rulers: [String: (said: Said, hosting: Hosting)] = [:]

    private static func hosting(_ said: Said) -> Hosting {
        let c = Hosting(rootView: Shown(said: said))
        c.safeAreaRegions = [] // Vein says where it stands
        #if os(macOS)
        c.sizingOptions = []
        #else
        c.view.backgroundColor = .clear
        #endif
        return c
    }

    @objc(swiftShow:text:) func show(_ name: String, text: String) {
        _ = Vein.filled
        if said.text != text { said.text = text }
        if said.name == name { return }
        if Vein.views[name] == nil { NSLog("vein: veinParts() has no view named %@", name) }
        gone()
        said.name = name
        said.say = { [weak self] t in VeinEmitText(self, 4203, 0, t) } // ON_TEXT of native/native.blood
        let c = Self.hosting(said)
        hosting = c
        c.view.frame = bounds
        #if os(macOS)
        c.view.autoresizingMask = [.width, .height]
        #else
        c.view.autoresizingMask = [.flexibleWidth, .flexibleHeight]
        #endif
        addSubview(c.view)
        belong()
    }
    @objc(veinDirection:) func direction(_ dir: UInt32) { if said.turned != (dir == 2) { said.turned = dir == 2 } }
    @objc(veinGone) func gone() {
        leave()
        hosting?.view.removeFromSuperview()
        hosting = nil
        said.name = ""
    }
    /// How large it is when its style leaves that open, at most `width` wide. One that takes any height gets 300.
    @objc(swiftFit:text:width:) static func fit(_ name: String, text: String, width: Double) -> CGSize {
        _ = Vein.filled
        let ruler = rulers[name] ?? { let s = Said(); s.name = name; return (s, hosting(s)) }()
        rulers[name] = ruler
        if ruler.said.text != text { ruler.said.text = text }
        let s = ruler.hosting.sizeThatFits(in: CGSize(width: width, height: .greatestFiniteMagnitude))
        return CGSize(width: min(s.width, width), height: s.height < 100_000 ? s.height : 300)
    }
    /// `done` gets the answer and nil, or what went wrong.
    @objc(swiftAsk:text:done:) static func ask(_ name: String, text: String, done: @escaping (String?, String?) -> Void) {
        _ = Vein.filled
        guard let work = Vein.answers[name] else { return done(nil, "veinParts() has no answer named \(name)") }
        Task { @MainActor in do { done(try await work(text), nil) } catch { done(nil, error.localizedDescription) } }
    }

    // Sheets, focus and the traits of SwiftUI need its controller to be a child of the one around it.
    #if os(macOS)
    private func belong() {}
    private func leave() {}
    #else
    override func didMoveToWindow() { super.didMoveToWindow(); belong() }
    private func belong() {
        guard let hosting else { return }
        var up: UIResponder? = window == nil ? nil : next
        while let r = up, !(r is UIViewController) { up = r.next }
        let around = up as? UIViewController
        if hosting.parent === around { return }
        leave()
        around?.addChild(hosting)
        if around != nil { hosting.didMove(toParent: around) }
    }
    private func leave() {
        if hosting?.parent == nil { return }
        hosting?.willMove(toParent: nil)
        hosting?.removeFromParent()
    }
    #endif
}
