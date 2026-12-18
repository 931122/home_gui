#include "platform_mac.h"
#include "widgetbridge.h"

#import <Cocoa/Cocoa.h>
#import <AVFoundation/AVFoundation.h>
#import <dlfcn.h>
#include <QElapsedTimer>
#include <QEvent>
#include <QGuiApplication>
#include <QPointer>
#include <QQuickWindow>
#include <QTimer>
#include <QUrl>
#include <QDebug>

namespace {

static bool s_allowQuit = false;

class MacCloseToTrayFilter : public QObject
{
public:
    explicit MacCloseToTrayFilter(QQuickWindow *targetWindow, QObject *parent = nullptr)
        : QObject(parent), m_targetWindow(targetWindow) {}
protected:
    bool eventFilter(QObject *obj, QEvent *event) override
    {
        if (obj == qApp && event->type() == QEvent::Quit) {
            s_allowQuit = true;
            return false;
        }
        // Only intercept close events for the main QQuickWindow, never for transient splash/helper windows
        if (obj == m_targetWindow && event->type() == QEvent::Close && !s_allowQuit) {
            event->ignore();
            PlatformMac::hideMainWindow();
            return true;
        }
        return QObject::eventFilter(obj, event);
    }

private:
    QPointer<QQuickWindow> m_targetWindow;
};

} // namespace

namespace PlatformMac {
static bool isMainWindowVisible();
}

@interface HomeGuiMacBridge : NSObject <NSMenuDelegate>
@property (nonatomic, strong) NSStatusItem *statusItem;
@property (nonatomic, strong) NSMenuItem *toggleWindowItem;
@property (nonatomic, weak) NSWindow *mainWindow;
- (void)handleGetURLEvent:(NSAppleEventDescriptor *)event withReplyEvent:(NSAppleEventDescriptor *)replyEvent;
@end

static HomeGuiMacBridge *s_bridgeInstance = nil;

@implementation HomeGuiMacBridge

- (instancetype)initWithWindow:(NSWindow *)window {
    self = [super init];
    if (self) {
        self.mainWindow = window;
        [self setupStatusItem];

        // 注册 URL Scheme (homegui://) Apple Event 处理器
        [[NSAppleEventManager sharedAppleEventManager] setEventHandler:self
                                                           andSelector:@selector(handleGetURLEvent:withReplyEvent:)
                                                         forEventClass:kInternetEventClass
                                                            andEventID:kAEGetURL];
    }
    return self;
}

- (void)handleGetURLEvent:(NSAppleEventDescriptor *)event withReplyEvent:(NSAppleEventDescriptor *)replyEvent {
    NSString *urlString = [[event paramDescriptorForKeyword:keyDirectObject] stringValue];
    if (!urlString) {
        return;
    }
    PlatformMac::handleUrl(QString::fromNSString(urlString));
}

- (void)setupStatusItem {
    self.statusItem = [[NSStatusBar systemStatusBar] statusItemWithLength:NSSquareStatusItemLength];
    NSStatusBarButton *button = self.statusItem.button;
    if (button) {
        if (@available(macOS 11.0, *)) {
            NSImage *sym = [NSImage imageWithSystemSymbolName:@"house.fill" accessibilityDescription:@"HomeGui"];
            if (sym) {
                [sym setTemplate:YES];
                button.image = sym;
            } else {
                button.title = @"⌂";
            }
        } else {
            button.title = @"⌂";
        }
    }

    NSMenu *menu = [[NSMenu alloc] initWithTitle:@"HomeGui"];
    menu.delegate = self;

    self.toggleWindowItem = [[NSMenuItem alloc] initWithTitle:@"隐藏到后台" action:@selector(onToggleMainWindow:) keyEquivalent:@"h"];
    [self.toggleWindowItem setTarget:self];
    [menu addItem:self.toggleWindowItem];

    [menu addItem:[NSMenuItem separatorItem]];

    NSMenuItem *quitItem = [[NSMenuItem alloc] initWithTitle:@"退出 HomeGui" action:@selector(onQuitApp:) keyEquivalent:@"q"];
    [quitItem setTarget:self];
    [menu addItem:quitItem];

    self.statusItem.menu = menu;
}

- (void)menuNeedsUpdate:(NSMenu *)menu {
    Q_UNUSED(menu);
    if (!self.toggleWindowItem) {
        return;
    }
    if (PlatformMac::isMainWindowVisible()) {
        self.toggleWindowItem.title = @"隐藏到后台";
        self.toggleWindowItem.keyEquivalent = @"h";
    } else {
        self.toggleWindowItem.title = @"显示主界面";
        self.toggleWindowItem.keyEquivalent = @"s";
    }
}

- (void)onToggleMainWindow:(id)sender {
    Q_UNUSED(sender);
    if (PlatformMac::isMainWindowVisible()) {
        PlatformMac::hideMainWindow();
    } else {
        PlatformMac::showMainWindow();
    }
}

- (void)onQuitApp:(id)sender {
    Q_UNUSED(sender);
    s_allowQuit = true;
    if (self.statusItem) {
        [[NSStatusBar systemStatusBar] removeStatusItem:self.statusItem];
        self.statusItem = nil;
    }
    if (qApp) {
        qApp->quit();
    } else {
        [NSApp terminate:nil];
    }
}

@end

namespace PlatformMac {

static QPointer<QQuickWindow> s_quickWindow;

void setupTrayAndWindowBehavior(QObject *rootWindow)
{
    s_quickWindow = qobject_cast<QQuickWindow *>(rootWindow);

    if (s_quickWindow) {
        // 使用 Qt QEvent::Close 过滤器拦截关闭动作隐藏至托盘，避免覆盖 Qt 内部的 QNSWindowDelegate；
        // 同时监听 qApp 的 QEvent::Quit，确保 Cmd+Q / Dock 退出 / 状态栏退出时正常放行关闭。
        static MacCloseToTrayFilter *s_closeFilter = nullptr;
        if (!s_closeFilter) {
            s_closeFilter = new MacCloseToTrayFilter(s_quickWindow.data(),
                                                     qApp ? static_cast<QObject *>(qApp) : static_cast<QObject *>(s_quickWindow));
            s_quickWindow->installEventFilter(s_closeFilter);
            if (qApp) {
                qApp->installEventFilter(s_closeFilter);
            }
        }
    }

    if (!s_bridgeInstance) {
        s_bridgeInstance = [[HomeGuiMacBridge alloc] initWithWindow:nil];
    }

    // 延迟一小段时间记录原生 NSWindow 引用（不替换 Qt delegate）
    if (s_quickWindow) {
        QTimer::singleShot(200, s_quickWindow, []() {
            NSWindow *nsWindow = nil;
            if (s_quickWindow) {
                NSView *view = (__bridge NSView *)(void *)s_quickWindow->winId();
                if (view) {
                    nsWindow = [view window];
                }
            }
            if (nsWindow && s_bridgeInstance) {
                s_bridgeInstance.mainWindow = nsWindow;
                qInfo() << "[PlatformMac] Installed native macOS menu bar status item & close-to-tray filter.";
            }
        });
    }

    // 用户点击 Dock 图标时重新激活主界面
    if (qApp && s_quickWindow) {
        QObject::connect(qApp, &QGuiApplication::applicationStateChanged, s_quickWindow, [](Qt::ApplicationState state) {
            if (state == Qt::ApplicationActive) {
                if (s_quickWindow && !s_quickWindow->isVisible()) {
                    showMainWindow();
                }
            }
        });
    }
}

void requestMediaPermissions()
{
    if (@available(macOS 10.14, *)) {
        // 麦克风录音权限
        AVAuthorizationStatus audioStatus = [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio];
        if (audioStatus == AVAuthorizationStatusNotDetermined) {
            [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio completionHandler:^(BOOL granted) {
                qInfo() << "[PlatformMac] Microphone permission response:" << (granted ? "GRANTED" : "DENIED");
            }];
        } else {
            qInfo() << "[PlatformMac] Microphone permission status:" << (int)audioStatus;
        }

        // 摄像头权限
        AVAuthorizationStatus videoStatus = [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeVideo];
        if (videoStatus == AVAuthorizationStatusNotDetermined) {
            [AVCaptureDevice requestAccessForMediaType:AVMediaTypeVideo completionHandler:^(BOOL granted) {
                qInfo() << "[PlatformMac] Camera permission response:" << (granted ? "GRANTED" : "DENIED");
            }];
        } else {
            qInfo() << "[PlatformMac] Camera permission status:" << (int)videoStatus;
        }
    }
}

static bool isMainWindowVisible()
{
    if (s_quickWindow) {
        const bool minimized = (s_quickWindow->windowStates() & Qt::WindowMinimized)
                               || s_quickWindow->visibility() == QWindow::Minimized;
        return s_quickWindow->isVisible() && !minimized;
    }
    if (s_bridgeInstance && s_bridgeInstance.mainWindow) {
        return s_bridgeInstance.mainWindow.isVisible && !s_bridgeInstance.mainWindow.isMiniaturized;
    }
    return false;
}

void showMainWindow()
{
    if (s_quickWindow) {
        if (s_quickWindow->windowStates() & Qt::WindowMinimized) {
            s_quickWindow->showNormal();
        } else {
            s_quickWindow->show();
        }
        s_quickWindow->raise();
        s_quickWindow->requestActivate();
    }
    if (s_bridgeInstance && s_bridgeInstance.mainWindow) {
        if (s_bridgeInstance.mainWindow.isMiniaturized) {
            [s_bridgeInstance.mainWindow deminiaturize:nil];
        }
        [s_bridgeInstance.mainWindow makeKeyAndOrderFront:nil];
    }
    [NSApp activateIgnoringOtherApps:YES];
}

void hideMainWindow()
{
    if (s_quickWindow) {
        s_quickWindow->hide();
    }
    if (s_bridgeInstance && s_bridgeInstance.mainWindow) {
        [s_bridgeInstance.mainWindow orderOut:nil];
    }
}

void handleUrl(const QString &urlString)
{
    // 防止 kAEGetURL 与 Qt QEvent::FileOpen 对同一 URL 重复触发
    static QString s_lastUrl;
    static QElapsedTimer s_lastUrlTimer;
    if (s_lastUrlTimer.isValid() && s_lastUrl == urlString && s_lastUrlTimer.elapsed() < 300) {
        return;
    }
    s_lastUrl = urlString;
    s_lastUrlTimer.restart();

    qInfo() << "[PlatformMac] Handling URL event:" << urlString;
    const QUrl url(urlString);
    if (!url.isValid() || url.scheme() != QStringLiteral("homegui")) {
        return;
    }

    const QString host = url.host();
    QString path = url.path();
    while (path.startsWith(QLatin1Char('/'))) {
        path.remove(0, 1);
    }

    if (host == QStringLiteral("open")) {
        showMainWindow();
        return;
    }

    QString entityId;
    if (host == QStringLiteral("switch") || host == QStringLiteral("toggle") || host == QStringLiteral("action")) {
        entityId = path;
    } else if (!host.isEmpty()) {
        entityId = host;
    }

    if (!entityId.isEmpty()) {
        WidgetBridge::instance()->executeToggle(entityId);
    } else {
        qWarning() << "[PlatformMac] Unrecognized URL format:" << urlString;
    }
}

void reloadWidgets()
{
    typedef void (*ReloadFn)(void);
    static ReloadFn s_reloadFn = nullptr;
    static bool s_loaded = false;

    if (!s_loaded) {
        s_loaded = true;
        // 仅从当前 Bundle 的私有 Frameworks 目录加载 libwidget_reloader.dylib，杜绝相对路径劫持
        NSString *bundlePath = [[NSBundle mainBundle] privateFrameworksPath];
        if (bundlePath && [bundlePath length] > 0) {
            NSString *dylibPath = [bundlePath stringByAppendingPathComponent:@"libwidget_reloader.dylib"];
            void *handle = dlopen([dylibPath UTF8String], RTLD_NOW | RTLD_LOCAL);
            if (handle) {
                s_reloadFn = (ReloadFn)dlsym(handle, "homegui_reload_widgets");
                if (s_reloadFn) {
                    qInfo() << "[PlatformMac] Successfully resolved homegui_reload_widgets()";
                } else {
                    qWarning() << "[PlatformMac] Loaded libwidget_reloader.dylib but symbol homegui_reload_widgets not found";
                }
            } else {
                qWarning() << "[PlatformMac] Could not load libwidget_reloader.dylib from bundle:" << dlerror();
            }
        }
    }

    if (s_reloadFn) {
        s_reloadFn();
    }
}

} // namespace PlatformMac
