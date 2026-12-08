import SwiftUI
import WidgetKit
import AppIntents

struct SwitchCardView: View {
    let item: SwitchItem

    var body: some View {
        Link(destination: URL(string: "homegui://switch/\(item.id)") ?? URL(string: "homegui://open")!) {
            cardContent
        }
        .buttonStyle(.plain)
    }

    private var cardContent: some View {
        HStack(spacing: 8) {
            ZStack {
                Circle()
                    .fill(item.isOn ? Color.orange.opacity(0.25) : Color.white.opacity(0.08))
                    .frame(width: 28, height: 28)
                Image(systemName: item.displayIcon)
                    .font(.system(size: 13, weight: .semibold))
                    .foregroundColor(item.isOn ? Color.orange : Color.gray)
            }

            VStack(alignment: .leading, spacing: 2) {
                Text(item.name)
                    .font(.system(size: 12, weight: .medium))
                    .foregroundColor(.white)
                    .lineLimit(1)
                Text(item.isOn ? "已开启" : "已关闭")
                    .font(.system(size: 10))
                    .foregroundColor(item.isOn ? Color.green.opacity(0.9) : Color.gray)
            }
            Spacer(minLength: 0)

            // 状态指示指示灯
            Capsule()
                .fill(item.isOn ? Color.green : Color.gray.opacity(0.35))
                .frame(width: 14, height: 6)
        }
        .padding(.horizontal, 8)
        .padding(.vertical, 6)
        .background(
            RoundedRectangle(cornerRadius: 10)
                .fill(item.isOn ? Color.white.opacity(0.12) : Color.black.opacity(0.25))
                .overlay(
                    RoundedRectangle(cornerRadius: 10)
                        .stroke(item.isOn ? Color.orange.opacity(0.4) : Color.white.opacity(0.08), lineWidth: 1)
                )
        )
    }
}

struct SmallWidgetView: View {
    let payload: WidgetPayload

    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            HStack {
                Circle()
                    .fill(payload.haAvailable ? Color.green : Color.orange)
                    .frame(width: 7, height: 7)
                Text("智能中控")
                    .font(.system(size: 11, weight: .bold))
                    .foregroundColor(.white.opacity(0.9))
                Spacer()
            }
            .padding(.bottom, 2)

            let displayItems = Array(payload.switches.prefix(3))
            if displayItems.isEmpty {
                VStack(spacing: 4) {
                    Spacer()
                    Image(systemName: "switch.2")
                        .font(.system(size: 20))
                        .foregroundColor(.gray)
                    Text("暂无开关设备")
                        .font(.system(size: 11))
                        .foregroundColor(.gray)
                    Spacer()
                }
            } else {
                VStack(spacing: 5) {
                    ForEach(displayItems) { item in
                        SwitchCardView(item: item)
                    }
                }
            }
        }
        .padding(12)
        .widgetURL(URL(string: "homegui://open"))
        .background(
            LinearGradient(colors: [Color(red: 0.10, green: 0.12, blue: 0.18), Color(red: 0.06, green: 0.08, blue: 0.13)],
                           startPoint: .topLeading,
                           endPoint: .bottomTrailing)
        )
    }
}

struct MediumWidgetView: View {
    let payload: WidgetPayload

    private let columns = [
        GridItem(.flexible(), spacing: 8),
        GridItem(.flexible(), spacing: 8)
    ]

    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            HStack {
                HStack(spacing: 5) {
                    Circle()
                        .fill(payload.haAvailable ? Color.green : Color.orange)
                        .frame(width: 8, height: 8)
                    Text("智能中控 · 家居开关")
                        .font(.system(size: 12, weight: .bold))
                        .foregroundColor(.white.opacity(0.95))
                }
                Spacer()
                Text(payload.updatedAt.isEmpty ? "实时同步" : payload.updatedAt)
                    .font(.system(size: 10))
                    .foregroundColor(.gray)
            }
            .padding(.bottom, 2)

            let displayItems = Array(payload.switches.prefix(6))
            if displayItems.isEmpty {
                VStack(spacing: 4) {
                    Spacer()
                    Image(systemName: "switch.2")
                        .font(.system(size: 24))
                        .foregroundColor(.gray)
                    Text("请在 HomeGui 中配置 Home Assistant 开关实体")
                        .font(.system(size: 11))
                        .foregroundColor(.gray)
                    Spacer()
                }
                .frame(maxWidth: .infinity)
            } else {
                LazyVGrid(columns: columns, spacing: 6) {
                    ForEach(displayItems) { item in
                        SwitchCardView(item: item)
                    }
                }
            }
        }
        .padding(12)
        .widgetURL(URL(string: "homegui://open"))
        .background(
            LinearGradient(colors: [Color(red: 0.09, green: 0.11, blue: 0.16), Color(red: 0.05, green: 0.07, blue: 0.11)],
                           startPoint: .topLeading,
                           endPoint: .bottomTrailing)
        )
    }
}
