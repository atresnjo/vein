import SwiftUI
import WidgetKit

@MainActor func veinParts() {
    Vein.view("ring") { text, say in Ring(text: text) { say("tapped") } }
    Vein.view("note") { text, _ in Label(text, systemImage: "text.quote").padding(12).background(.quaternary, in: .rect(cornerRadius: 12)) }
    Vein.answer("widgets") { _ in
        WidgetCenter.shared.reloadAllTimelines()
        return "The widget is up to date"
    }
}

/// "3/8" as a ring.
struct Ring: View {
    let text: String
    let tapped: () -> Void
    var body: some View {
        let n = text.split(separator: "/").compactMap { Double($0) }
        let part = min((n.first ?? 0) / max(n.last ?? 1, 1), 1)
        ZStack {
            Circle().stroke(.orange.opacity(0.25), lineWidth: 18)
            Circle().trim(to: part).stroke(.orange, style: StrokeStyle(lineWidth: 18, lineCap: .round)).rotationEffect(.degrees(-90))
            Text(text).font(.system(size: 44, weight: .semibold, design: .rounded)).contentTransition(.numericText())
        }
        .padding(9)
        .contentShape(.circle).onTapGesture(perform: tapped)
        .accessibilityElement(children: .ignore).accessibilityLabel("Cups").accessibilityValue(text).accessibilityAddTraits(.isButton)
        .animation(.snappy, value: text)
    }
}
