import Foundation
import AppIntents
import WidgetKit

@available(macOS 14.0, *)
public struct ToggleSwitchIntent: AppIntent {
    public static var title: LocalizedStringResource = "切换开关状态"
    public static var isDiscoverable: Bool = false

    @Parameter(title: "实体ID")
    public var entityId: String

    @Parameter(title: "动作名称")
    public var actionName: String

    public init() {
        self.entityId = ""
        self.actionName = ""
    }

    public init(entityId: String, actionName: String) {
        self.entityId = entityId
        self.actionName = actionName
    }

    public func perform() async throws -> some IntentResult {
        await HomeGuiWidgetData.toggleSwitch(entityId: entityId, actionName: actionName)
        WidgetCenter.shared.reloadAllTimelines()
        return .result()
    }
}
