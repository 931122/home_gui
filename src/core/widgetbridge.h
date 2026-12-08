#ifndef WIDGETBRIDGE_H
#define WIDGETBRIDGE_H

#include <QObject>
#include <QTimer>
#include <QString>

class GlobalState;
class ModuleManager;
class ConfigManager;

class WidgetBridge : public QObject
{
    Q_OBJECT
public:
    static WidgetBridge *instance();

    void initialize(GlobalState *globalState, ModuleManager *moduleManager, ConfigManager *configManager);

    // 导出当前开关状态到小组件共享存储目录
    void exportStateToWidget();

    // 根据实体 ID 执行开关切换并触发小组件刷新
    void executeToggle(const QString &entityId);

public slots:
    void onHaStateChanged();
    void checkWidgetCommands();

private:
    explicit WidgetBridge(QObject *parent = nullptr);
    ~WidgetBridge() override = default;

    QString storageDirectory() const;
    QString containerStorageDirectory() const;
    QString groupStorageDirectory() const;
    QString dataFilePath() const;
    QString commandFilePath() const;

    GlobalState *m_globalState = nullptr;
    ModuleManager *m_moduleManager = nullptr;
    ConfigManager *m_configManager = nullptr;
    QTimer *m_commandPollTimer = nullptr;
    QTimer *m_exportThrottleTimer = nullptr;
    QByteArray m_lastExportSignature;
};

#endif // WIDGETBRIDGE_H
