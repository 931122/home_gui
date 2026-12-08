import Foundation

public struct SwitchItem: Codable, Identifiable {
    public var id: String
    public var name: String
    public var domain: String
    public var state: String // "on", "off", "unavailable"
    public var available: Bool
    public var brightness: Double?
    public var icon: String?

    public var isOn: Bool {
        return state.lowercased() == "on"
    }

    public var displayIcon: String {
        if let icon = icon, !icon.isEmpty {
            return icon
        }
        let lowerDomain = domain.lowercased()
        let lowerId = id.lowercased()
        let lowerName = name.lowercased()
        if lowerDomain == "light" || lowerId.contains("light") || lowerName.contains("灯") {
            return "lightbulb.fill"
        } else if lowerDomain == "fan" || lowerId.contains("fan") || lowerName.contains("风扇") {
            return "fan.fill"
        } else if lowerDomain == "switch" && (lowerId.contains("socket") || lowerName.contains("插座") || lowerName.contains("开关")) {
            return "power"
        } else if lowerName.contains("电视") || lowerId.contains("tv") {
            return "tv.fill"
        } else if lowerName.contains("空调") || lowerId.contains("climate") {
            return "snowflake"
        }
        return "power"
    }

    public init(id: String, name: String, domain: String = "switch", state: String = "off", available: Bool = true, brightness: Double? = nil, icon: String? = nil) {
        self.id = id
        self.name = name
        self.domain = domain
        self.state = state
        self.available = available
        self.brightness = brightness
        self.icon = icon
    }
}

public struct WidgetPayload: Codable {
    public var updatedAt: String
    public var haStatus: String
    public var haAvailable: Bool
    public var haUrl: String?
    public var haToken: String?
    public var switches: [SwitchItem]

    public init(updatedAt: String = "", haStatus: String = "未连接", haAvailable: Bool = false, haUrl: String? = nil, haToken: String? = nil, switches: [SwitchItem] = []) {
        self.updatedAt = updatedAt
        self.haStatus = haStatus
        self.haAvailable = haAvailable
        self.haUrl = haUrl
        self.haToken = haToken
        self.switches = switches
    }

    public static var fallback: WidgetPayload {
        let items = [
            SwitchItem(id: "switch.living_room_light", name: "客厅主灯", domain: "light", state: "on"),
            SwitchItem(id: "switch.bedroom_light", name: "卧室吸顶灯", domain: "light", state: "off"),
            SwitchItem(id: "switch.socket_tv", name: "电视电源", domain: "switch", state: "on"),
            SwitchItem(id: "switch.fan", name: "新风净化", domain: "fan", state: "off")
        ]
        return WidgetPayload(updatedAt: "刚刚", haStatus: "已连接", haAvailable: true, switches: items)
    }
}

public class HomeGuiWidgetData {
    public static var storageDirectory: URL {
        if let groupUrl = FileManager.default.containerURL(forSecurityApplicationGroupIdentifier: "group.com.homegui.desktop") {
            let dir = groupUrl.appendingPathComponent("Library/Application Support/HomeGui")
            try? FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true, attributes: nil)
            return dir
        }
        if let appSupport = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask).first {
            let dir = appSupport.appendingPathComponent("HomeGui")
            try? FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true, attributes: nil)
            return dir
        }
        let homeDir = URL(fileURLWithPath: NSHomeDirectory())
        let fallback = homeDir.appendingPathComponent("Library/Application Support/HomeGui")
        try? FileManager.default.createDirectory(at: fallback, withIntermediateDirectories: true, attributes: nil)
        return fallback
    }

    public static var dataFileURL: URL {
        return storageDirectory.appendingPathComponent("widget_data.json")
    }

    public static var commandFileURL: URL {
        return storageDirectory.appendingPathComponent("widget_cmd.json")
    }

    public static func loadPayload() -> WidgetPayload {
        let url = dataFileURL
        guard FileManager.default.fileExists(atPath: url.path),
              let data = try? Data(contentsOf: url),
              let payload = try? JSONDecoder().decode(WidgetPayload.self, from: data) else {
            return WidgetPayload.fallback
        }
        return payload
    }

    public static func toggleSwitch(entityId: String, actionName: String) async {
        var payload = loadPayload()
        var toggledState = "on"
        if let idx = payload.switches.firstIndex(where: { $0.id == entityId || $0.name == actionName }) {
            let current = payload.switches[idx].isOn
            toggledState = current ? "off" : "on"
            payload.switches[idx].state = toggledState
            if let enc = try? JSONEncoder().encode(payload) {
                try? enc.write(to: dataFileURL)
            }
        }

        // 1. 写入本地指令队列文件，供常驻后台的 Qt 主进程处理
        let cmdDict: [String: Any] = [
            "command": "toggle",
            "entityId": entityId,
            "actionName": actionName,
            "desiredState": toggledState,
            "timestamp": Date().timeIntervalSince1970
        ]
        if let cmdData = try? JSONSerialization.data(withJSONObject: cmdDict, options: .prettyPrinted) {
            try? cmdData.write(to: commandFileURL)
        }

        // 2. 如果存在直连凭据，同时通过 REST API 直接发送请求
        if let baseUrl = payload.haUrl, let token = payload.haToken,
           !baseUrl.isEmpty, !token.isEmpty,
           let url = URL(string: baseUrl.hasSuffix("/") ? "\(baseUrl)api/services/homeassistant/toggle" : "\(baseUrl)/api/services/homeassistant/toggle") {
            var req = URLRequest(url: url)
            req.httpMethod = "POST"
            req.setValue("Bearer \(token)", forHTTPHeaderField: "Authorization")
            req.setValue("application/json", forHTTPHeaderField: "Content-Type")
            let body: [String: Any] = ["entity_id": entityId]
            req.httpBody = try? JSONSerialization.data(withJSONObject: body)
            let _ = try? await URLSession.shared.data(for: req)
        }
    }
}
