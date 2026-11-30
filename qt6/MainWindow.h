#pragma once
// MainWindow —— 侧边导航 + 页面堆栈 + 底部实时日志

#include <QMainWindow>
#include <QJsonObject>
#include <QList>

class QStackedWidget;
class QPushButton;
class QLabel;
class QTextEdit;
class QSystemTrayIcon;
class QMenu;
class BasePage;
class OverviewPage;
class ServerPage;
class SettingsPage;
class MemoryPage;
class SensitivePage;
class LogPage;
class PostPage;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

    void setUserInfo(const QJsonObject& info);

protected:
    // 无边框窗口要自己处理拖动
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    // 点关闭按钮时收进托盘，而不是直接退出
    void closeEvent(QCloseEvent* e) override;

private slots:
    void onNavClicked(int idx);
    void onEngineLog(const QString& level, const QString& msg);
    void onEngineState(const QJsonObject& state);
    void onTrayActivated(int reason);

private:
    void buildUi();
    void buildTitleBar(QWidget* titleBar);
    void buildSideBar(QWidget* sideBar);
    void buildLogPanel(QWidget* panel);
    void buildTray();
    void appendLog(const QString& level, const QString& msg);
    void showToast(const QString& msg, bool error);
    // 系统通知：出错、回复失败、登录失效都走这里
    void notify(const QString& title, const QString& body, bool warn);

    QStackedWidget* m_stack = nullptr;
    QList<QPushButton*> m_navBtns;
    QList<BasePage*> m_pages;

    OverviewPage* m_overview = nullptr;
    ServerPage*   m_server = nullptr;
    SettingsPage* m_settings = nullptr;
    MemoryPage*   m_memory = nullptr;
    SensitivePage* m_sensitive = nullptr;
    LogPage*      m_log = nullptr;
    PostPage*     m_post = nullptr;

    QTextEdit* m_logView = nullptr;
    QLabel*    m_logCount = nullptr;
    QLabel*    m_userLabel = nullptr;
    QLabel*    m_toast = nullptr;
    int        m_logLines = 0;

    QSystemTrayIcon* m_tray = nullptr;
    QMenu*           m_trayMenu = nullptr;
    bool m_forceQuit = false;
    bool m_trayHintShown = false;
    // 同一条错误别反复弹通知，记下上次弹过的内容
    QString m_lastNotified;

    bool   m_dragging = false;
    // 拖动基准：按下瞬间的窗口位置与鼠标全局坐标。
    // 用「基准 + 位移」算新位置，避免每帧重算偏移导致的累积抖动。
    QPoint m_dragWinPos;
    QPoint m_dragMousePos;
};
