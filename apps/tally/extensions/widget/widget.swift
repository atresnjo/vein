import SwiftUI
import WidgetKit

struct Entry: TimelineEntry { let date: Date; let count: UInt64 }

struct Source: TimelineProvider {
    func placeholder(in context: Context) -> Entry { Entry(date: .now, count: 3) }
    func getSnapshot(in context: Context, completion: @escaping (Entry) -> Void) { completion(Entry(date: .now, count: tally_count())) }
    func getTimeline(in context: Context, completion: @escaping (Timeline<Entry>) -> Void) {
        completion(Timeline(entries: [Entry(date: .now, count: tally_count())], policy: .never)) // the app says when there is something new
    }
}

@main struct TallyWidget: Widget {
    var body: some WidgetConfiguration {
        StaticConfiguration(kind: "tally", provider: Source()) { e in
            VStack(alignment: .leading, spacing: 4) {
                Label("Cups", systemImage: "cup.and.saucer.fill").font(.caption).foregroundStyle(.orange)
                Text("\(e.count)").font(.system(size: 48, weight: .bold, design: .rounded))
                Text(textOfBlood { tally_line(e.count, $0, $1) }).font(.caption).foregroundStyle(.secondary)
            }
            .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .leading)
            .containerBackground(.background, for: .widget)
        }
        .configurationDisplayName("Cups").description("How many cups today.").supportedFamilies([.systemSmall])
    }
}
