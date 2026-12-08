import SwiftUI
import WidgetKit

struct SimpleEntry: TimelineEntry {
    let date: Date
    let payload: WidgetPayload
}

struct Provider: TimelineProvider {
    typealias Entry = SimpleEntry

    func placeholder(in context: Context) -> SimpleEntry {
        SimpleEntry(date: Date(), payload: WidgetPayload.fallback)
    }

    func getSnapshot(in context: Context, completion: @escaping (SimpleEntry) -> Void) {
        let payload = HomeGuiWidgetData.loadPayload()
        let entry = SimpleEntry(date: Date(), payload: payload)
        completion(entry)
    }

    func getTimeline(in context: Context, completion: @escaping (Timeline<SimpleEntry>) -> Void) {
        let payload = HomeGuiWidgetData.loadPayload()
        let entry = SimpleEntry(date: Date(), payload: payload)
        // 定期刷新（10分钟）或由 AppIntent / Qt 进程触发重载
        let nextUpdate = Calendar.current.date(byAdding: .minute, value: 10, to: Date()) ?? Date().addingTimeInterval(600)
        let timeline = Timeline(entries: [entry], policy: .after(nextUpdate))
        completion(timeline)
    }
}

struct HomeGuiSwitchWidgetEntryView: View {
    @Environment(\.widgetFamily) var family
    var entry: Provider.Entry

    var body: some View {
        Group {
            switch family {
            case .systemSmall:
                SmallWidgetView(payload: entry.payload)
            default:
                MediumWidgetView(payload: entry.payload)
            }
        }
        .containerBackground(for: .widget) {
            Color(red: 0.08, green: 0.10, blue: 0.14)
        }
    }
}

struct HomeGuiSwitchWidget: Widget {
    let kind: String = "HomeGuiSwitchWidget"

    var body: some WidgetConfiguration {
        StaticConfiguration(kind: kind, provider: Provider()) { entry in
            HomeGuiSwitchWidgetEntryView(entry: entry)
        }
        .configurationDisplayName("智能中控")
        .description("在 macOS 桌面与通知中心快速查看 Home Assistant 开关设备状态")
        .supportedFamilies([.systemSmall, .systemMedium])
    }
}

@main
struct HomeGuiWidgetBundle: WidgetBundle {
    var body: some Widget {
        HomeGuiSwitchWidget()
    }
}
