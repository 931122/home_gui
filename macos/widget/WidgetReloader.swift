import Foundation
import WidgetKit

@_cdecl("homegui_reload_widgets")
public func homegui_reload_widgets() {
    WidgetCenter.shared.reloadAllTimelines()
}
