#pragma once
// Pages —— 六个功能页，各自独立，主窗口只负责切换。

#include <QWidget>
#include <QJsonObject>
#include <QJsonArray>

class QLabel;
class QTextEdit;
class QLineEdit;
class QSpinBox;
class QDoubleSpinBox;
class QComboBox;
class QCheckBox;
class QPushButton;
class QTableWidget;
class QVBoxLayout;

// ---------------------------------------------------------------- 基类
class BasePage : public QWidget {
    Q_OBJECT
public:
    explicit BasePage(QWidget* parent = nullptr) : QWidget(parent) {}
    virtual void refresh() {}
signals:
    void toast(const QString& msg, bool error);
};

// 创建一张卡片（带标题与可选说明）
QWidget* makeCard(const QString& title, const QString& hint, QVBoxLayout** bodyOut);

// 一行「标签 + 控件 + 可选提示」，设置页大量复用
QWidget* makeRow(const QString& label, QWidget* w, const QString& hint = QString());

// ---------------------------------------------------------------- 概览
class OverviewPage : public BasePage {
    Q_OBJECT
public:
    explicit OverviewPage(QWidget* parent = nullptr);
    void refresh() override;
    void applyState(const QJsonObject& state);

private:
    void buildUi();
    void tickCountdown();

    QLabel* m_countdown = nullptr;
    QLabel* m_countdownHint = nullptr;
    QLabel* m_statusText = nullptr;
    QLabel* m_statusDot = nullptr;
    QLabel* m_statReplied = nullptr;
    QLabel* m_statToday = nullptr;
    QLabel* m_statQueue = nullptr;
    QLabel* m_statFailed = nullptr;
    QLabel* m_statMemory = nullptr;
    QLabel* m_replyProgress = nullptr;
    QPushButton* m_btnStart = nullptr;
    QPushButton* m_btnStop = nullptr;
    QPushButton* m_btnOnce = nullptr;

    qint64 m_nextTickAt = 0;
    qint64 m_lastTickAt = 0;
    QString m_engineState = "stopped";
    int m_curIdx = 0;
    int m_curTotal = 0;
    QString m_curWho;
};

// ---------------------------------------------------------------- 设置
class SettingsPage : public BasePage {
    Q_OBJECT
public:
    explicit SettingsPage(QWidget* parent = nullptr);
    void refresh() override;

private:
    void buildUi();
    void loadFrom(const QJsonObject& cfg);
    void save();
    QJsonObject collect() const;

    QSpinBox* m_pollInterval = nullptr;
    QSpinBox* m_replyGap = nullptr;
    QSpinBox* m_maxRetry = nullptr;
    QSpinBox* m_retryDelay = nullptr;
    QSpinBox* m_maxPerHour = nullptr;
    QSpinBox* m_dmMaxLen = nullptr;
    QSpinBox* m_commentMaxLen = nullptr;
    QSpinBox* m_minReplyLen = nullptr;
    QSpinBox* m_minInputLen = nullptr;
    QSpinBox* m_memoryTurns = nullptr;
    QSpinBox* m_aiMaxTokens = nullptr;
    QDoubleSpinBox* m_temperature = nullptr;
    QComboBox* m_aiPreset = nullptr;
    QComboBox* m_aiModel = nullptr;
    QLineEdit* m_apiKey = nullptr;
    QLineEdit* m_baseUrl = nullptr;
    QTextEdit* m_systemPrompt = nullptr;
    QCheckBox* m_memoryEnabled = nullptr;
    QCheckBox* m_dryRun = nullptr;
    QCheckBox* m_autoStartRun = nullptr;
    QCheckBox* m_dailyReport = nullptr;
    QCheckBox* m_autoMaintenance = nullptr;
    QCheckBox* m_launchAtBoot = nullptr;
};

// ---------------------------------------------------------------- 记忆
class MemoryPage : public BasePage {
    Q_OBJECT
public:
    explicit MemoryPage(QWidget* parent = nullptr);
    void refresh() override;

private:
    void buildUi();
    void onSelect(const QString& key);

    QTableWidget* m_table = nullptr;
    QTextEdit* m_view = nullptr;
    QLineEdit* m_search = nullptr;
    QJsonArray m_items;
};

// ---------------------------------------------------------------- 敏感词
class SensitivePage : public BasePage {
    Q_OBJECT
public:
    explicit SensitivePage(QWidget* parent = nullptr);
    void refresh() override;

private:
    void buildUi();
    void reload();

    QTableWidget* m_table = nullptr;
    QLineEdit* m_input = nullptr;
};

// ---------------------------------------------------------------- 日志
class LogPage : public BasePage {
    Q_OBJECT
public:
    explicit LogPage(QWidget* parent = nullptr);
    void refresh() override;

private:
    void buildUi();

    QTextEdit* m_view = nullptr;
    QComboBox* m_files = nullptr;
};

// ---------------------------------------------------------------- 动态发布
class PostPage : public BasePage {
    Q_OBJECT
public:
    explicit PostPage(QWidget* parent = nullptr);
    void refresh() override;

private:
    void buildUi();
    void doBuildDaily();
    void doPublishDaily();
    void doBuildChangelog();
    void doPublishText();
    void doPublishMaintenance();

    QTextEdit* m_dailyText = nullptr;
    QTextEdit* m_changelogInput = nullptr;
    QTextEdit* m_changelogOut = nullptr;
    QTextEdit* m_freeText = nullptr;
    QLabel* m_postStatus = nullptr;
};
