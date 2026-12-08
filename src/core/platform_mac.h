#ifndef PLATFORM_MAC_H
#define PLATFORM_MAC_H

#include <QObject>

namespace PlatformMac {

// 初始化 macOS 系统托盘图标（NSStatusItem）和主窗口关闭拦截（关闭时隐藏而不是退出）
void setupTrayAndWindowBehavior(QObject *rootWindow);

// 请求系统多媒体权限（麦克风、摄像头录制等）
void requestMediaPermissions();

// 重新激活并显示主窗口
void showMainWindow();

// 隐藏主窗口到后台
void hideMainWindow();

// 处理来自 macOS 系统或小组件（Link / URL Scheme）的跳转指令
void handleUrl(const QString &urlString);

// 触发 macOS WidgetKit 刷新桌面小组件
void reloadWidgets();

} // namespace PlatformMac

#endif // PLATFORM_MAC_H
