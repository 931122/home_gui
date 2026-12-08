#include "widgetbridge.h"
#include "globalstate.h"
#include "modulemanager.h"
#include "configmanager.h"
#if defined(Q_OS_MACOS)
#include "platform_mac.h"
#endif

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QDebug>

WidgetBridge *WidgetBridge::instance()
{
    static WidgetBridge s_instance;
    return &s_instance;
}

WidgetBridge::WidgetBridge(QObject *parent)
    : QObject(parent)
{
    m_commandPollTimer = new QTimer(this);
    m_commandPollTimer->setInterval(1000); // 1秒轮询一次指令队列，确保灵敏响应
    connect(m_commandPollTimer, &QTimer::timeout, this, &WidgetBridge::checkWidgetCommands);

    m_exportThrottleTimer = new QTimer(this);
    m_exportThrottleTimer->setSingleShot(true);
    m_exportThrottleTimer->setInterval(300); // 节流 300ms 批量写入
    connect(m_exportThrottleTimer, &QTimer::timeout, this, &WidgetBridge::exportStateToWidget);
}

void WidgetBridge::initialize(GlobalState *globalState, ModuleManager *moduleManager, ConfigManager *configManager)
{
    m_globalState = globalState;
    m_moduleManager = moduleManager;
    m_configManager = configManager;

    if (m_globalState) {
        connect(m_globalState, &GlobalState::haActionStatesChanged, this, &WidgetBridge::onHaStateChanged);
        connect(m_globalState, &GlobalState::haStatusChanged, this, &WidgetBridge::onHaStateChanged);
    }

    // 确保存储目录存在（应用自身目录、小组件沙盒容器目录及 Group Container 目录）
    QDir().mkpath(storageDirectory());
    QDir().mkpath(containerStorageDirectory());
    QDir().mkpath(groupStorageDirectory());

    // 启动指令轮询与初始状态导出
    m_commandPollTimer->start();
    exportStateToWidget();

    qInfo() << "[WidgetBridge] Initialized for macOS WidgetKit at:" << storageDirectory()
            << "and container:" << containerStorageDirectory();
}

QString WidgetBridge::storageDirectory() const
{
    QString base = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    if (base.isEmpty()) {
        base = QDir::homePath() + QStringLiteral("/Library/Application Support");
    }
    return base + QStringLiteral("/HomeGui");
}

QString WidgetBridge::containerStorageDirectory() const
{
    return QDir::homePath() + QStringLiteral("/Library/Containers/com.homegui.desktop.widget/Data/Library/Application Support/HomeGui");
}

QString WidgetBridge::groupStorageDirectory() const
{
    return QDir::homePath() + QStringLiteral("/Library/Group Containers/group.com.homegui.desktop/Library/Application Support/HomeGui");
}

QString WidgetBridge::dataFilePath() const
{
    return storageDirectory() + QStringLiteral("/widget_data.json");
}

QString WidgetBridge::commandFilePath() const
{
    return storageDirectory() + QStringLiteral("/widget_cmd.json");
}

void WidgetBridge::onHaStateChanged()
{
    if (!m_exportThrottleTimer->isActive()) {
        m_exportThrottleTimer->start();
    }
}

void WidgetBridge::exportStateToWidget()
{
    if (!m_globalState) {
        return;
    }

    QJsonObject stateBody;
    const QString haStatus = m_globalState->haStatus();
    stateBody.insert(QStringLiteral("haStatus"), haStatus);
    const bool isConnected = !haStatus.isEmpty()
                          && (haStatus.contains(QStringLiteral("已连接"))
                              || haStatus.contains(QStringLiteral("connected"), Qt::CaseInsensitive));
    stateBody.insert(QStringLiteral("haAvailable"), isConnected);

    if (m_configManager) {
        const AppConfig &config = m_configManager->config();
        stateBody.insert(QStringLiteral("haUrl"), config.homeAssistant.baseUrl);
        stateBody.insert(QStringLiteral("haToken"), config.homeAssistant.token);
    }

    QJsonArray switchesArray;
    const QVariantList actions = m_globalState->haActionStates();
    for (const QVariant &itemVar : actions) {
        const QVariantMap item = itemVar.toMap();
        const QString name = item.value(QStringLiteral("name")).toString();
        const QString entityId = item.value(QStringLiteral("entityId")).toString();
        const QString domain = item.value(QStringLiteral("domain")).toString();
        const QString state = item.value(QStringLiteral("state")).toString();
        const bool available = item.value(QStringLiteral("available")).toBool();

        if (name.isEmpty() && entityId.isEmpty()) {
            continue;
        }

        QJsonObject switchObj;
        switchObj.insert(QStringLiteral("id"), entityId);
        switchObj.insert(QStringLiteral("name"), name.isEmpty() ? entityId : name);
        switchObj.insert(QStringLiteral("domain"), domain.isEmpty() ? QStringLiteral("switch") : domain);
        switchObj.insert(QStringLiteral("state"), state.isEmpty() ? QStringLiteral("off") : state);
        switchObj.insert(QStringLiteral("available"), available);
        switchesArray.append(switchObj);
    }
    stateBody.insert(QStringLiteral("switches"), switchesArray);

    const QByteArray signature = QJsonDocument(stateBody).toJson(QJsonDocument::Compact);
    if (signature == m_lastExportSignature) {
        return;
    }
    m_lastExportSignature = signature;

    QJsonObject root = stateBody;
    root.insert(QStringLiteral("updatedAt"), QDateTime::currentDateTime().toString(QStringLiteral("HH:mm")));
    const QByteArray jsonBytes = QJsonDocument(root).toJson(QJsonDocument::Indented);

    const auto writeRestricted = [&jsonBytes](const QString &path) {
        QSaveFile saveFile(path);
        if (saveFile.open(QIODevice::WriteOnly)) {
            if (saveFile.write(jsonBytes) == jsonBytes.size() && saveFile.commit()) {
                QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
            }
        }
    };

    writeRestricted(dataFilePath());
    writeRestricted(containerStorageDirectory() + QStringLiteral("/widget_data.json"));
    writeRestricted(groupStorageDirectory() + QStringLiteral("/widget_data.json"));

#if defined(Q_OS_MACOS)
    PlatformMac::reloadWidgets();
#endif
}

void WidgetBridge::checkWidgetCommands()
{
    const QStringList candidates = {
        commandFilePath(),
        containerStorageDirectory() + QStringLiteral("/widget_cmd.json"),
        groupStorageDirectory() + QStringLiteral("/widget_cmd.json")
    };

    for (const QString &cmdPath : candidates) {
        if (!QFile::exists(cmdPath)) {
            continue;
        }

        QFile file(cmdPath);
        if (!file.open(QIODevice::ReadOnly)) {
            continue;
        }

        const QByteArray data = file.readAll();
        file.close();

        QJsonParseError err;
        const QJsonDocument doc = QJsonDocument::fromJson(data, &err);
        if (err.error != QJsonParseError::NoError || !doc.isObject()) {
            // 若文件刚刚创建可能正在写入，超过 2 秒仍损坏则清理
            const QFileInfo fi(cmdPath);
            if (fi.lastModified().msecsTo(QDateTime::currentDateTime()) > 2000) {
                QFile::remove(cmdPath);
            }
            continue;
        }
        QFile::remove(cmdPath);

        const QJsonObject obj = doc.object();
        const QString command = obj.value(QStringLiteral("command")).toString();
        const QString entityId = obj.value(QStringLiteral("entityId")).toString();
        const QString actionName = obj.value(QStringLiteral("actionName")).toString();

        qInfo() << "[WidgetBridge] Received widget command:" << command << "entityId:" << entityId << "actionName:" << actionName;

        if (command == QStringLiteral("toggle") && m_moduleManager) {
            if (!actionName.isEmpty()) {
                executeToggle(actionName);
            } else if (!entityId.isEmpty()) {
                executeToggle(entityId);
            }
        }
    }
}

void WidgetBridge::executeToggle(const QString &entityId)
{
    qInfo() << "[WidgetBridge] Executing toggle from URL / click for:" << entityId;
    if (entityId.isEmpty() || !m_moduleManager || !m_configManager) {
        return;
    }

    const auto &actions = m_configManager->config().homeAssistant.actions;
    for (const auto &act : actions) {
        if (act.entityId == entityId || act.name == entityId) {
            m_moduleManager->triggerHomeAssistantAction(act.name);
            QTimer::singleShot(600, this, &WidgetBridge::exportStateToWidget);
            return;
        }
    }

    qWarning() << "[WidgetBridge] Rejected toggle for unconfigured entity/action:" << entityId;
}
