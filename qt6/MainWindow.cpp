#include "MainWindow.h"
#include "Pages.h"
#include "Pages_Server.h"
#include "Bridge.h"
#include "Theme.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QStackedWidget>
#include <QPushButton>
#include <QLabel>
#include <QTextEdit>
#include <QButtonGroup>
#include <QMouseEvent>
#include <QApplication>
#include <QDateTime>
#include <QTimer>
#include <QScrollBar>
#include <QGraphicsDropShadowEffect>
#include <QSystemTrayIcon>
#include <QMenu>
#include <QAction>
#include <QCloseEvent>
#include <QIcon>

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    setWindowTitle(QStringLiteral("大肥鱼 · 消息自动回复"));
    setMinimumSize(1080, 720);
    resize(1180, 800);
    setWindowFlags(Qt::FramelessWindowHint | Qt::Window);
    setAttribute(Qt::WA_TranslucentBackground, false);

    buildUi();

    // 引擎回调 -> 界面
    connect(&Bridge::instance(), &Bridge::engineLog, this, &MainWindow::onEngineLog);
    connect(&Bridge::instance(), &Bridge::engineState, this, &MainWindow::onEngineState);

    buildTray();

    // 定时刷新（倒计时、统计）
    auto* timer = new QTimer(this);
    timer->setInterval(3000);
    connect(timer, &QTimer::timeout, this, [this]() {
        if (m_overview) m_overview->refresh();
    });
    timer->start();
}

// ---------------------------------------------------------------- 托盘与通知

void MainWindow::buildTray() {
    if (!QSystemTrayIcon::isSystemTrayAvailable()) return;

    m_trayMenu = new QMenu(this);
    QAction* actShow = m_trayMenu->addAction(QStringLiteral("显示主界面"));
    connect(actShow, &QAction::triggered, this, [this]() {
        showNormal();
        raise();
        activateWindow();
    });
    m_trayMenu->addSeparator();
    QAction* actQuit = m_trayMenu->addAction(QStringLiteral("退出程序"));
    connect(actQuit, &QAction::triggered, this, [this]() {
        m_forceQuit = true;
        close();
        qApp->quit();
    });

    m_tray = new QSystemTrayIcon(this);
    m_tray->setIcon(windowIcon().isNull() ? qApp->windowIcon() : windowIcon());
    m_tray->setToolTip(QStringLiteral("大肥鱼 · 消息自动回复"));
    m_tray->setContextMenu(m_trayMenu);
    connect(m_tray, &QSystemTrayIcon::activated, this, &MainWindow::onTrayActivated);
    m_tray->show();
}

void MainWindow::onTrayActivated(int reason) {
    if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) {
        if (isVisible() && !isMinimized()) {
            hide();
        } else {
            showNormal();
            raise();
            activateWindow();
        }
    }
}

void MainWindow::notify(const QString& title, const QString& body, bool warn) {
    // 同一条消息短时间内不重复弹，避免刷屏
    const QString key = title + "|" + body;
    if (key == m_lastNotified) return;
    m_lastNotified = key;
    QTimer::singleShot(30000, this, [this]() { m_lastNotified.clear(); });

    if (m_tray && QSystemTrayIcon::supportsMessages()) {
        m_tray->showMessage(title, body, warn ? QSystemTrayIcon::Warning
                                              : QSystemTrayIcon::Information, 6000);
    }
    // 界面上也留一份，托盘被系统关掉时也能看见
    showToast(body, warn);
}

void MainWindow::closeEvent(QCloseEvent* e) {
    // 点 X 收进托盘继续跑，真要退出走托盘菜单
    if (!m_forceQuit && m_tray && m_tray->isVisible()) {
        hide();
        e->ignore();
        if (!m_trayHintShown) {
            m_trayHintShown = true;
            m_tray->showMessage(QStringLiteral("还在后台跑"),
                                QStringLiteral("程序已缩到托盘，右键图标可以退出。"),
                                QSystemTrayIcon::Information, 4000);
        }
        return;
    }
    QMainWindow::closeEvent(e);
}

MainWindow::~MainWindow() = default;

void MainWindow::buildUi() {
    auto* central = new QWidget;
    central->setObjectName("Root");
    setCentralWidget(central);

    auto* root = new QVBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // ---- 标题栏 ----
    auto* titleBar = new QWidget;
    titleBar->setObjectName("TitleBar");
    titleBar->setFixedHeight(44);
    buildTitleBar(titleBar);
    root->addWidget(titleBar);

    // ---- 中部：侧栏 + 页面 ----
    auto* mid = new QHBoxLayout;
    mid->setContentsMargins(0, 0, 0, 0);
    mid->setSpacing(0);

    auto* sideBar = new QWidget;
    sideBar->setObjectName("SideBar");
    sideBar->setFixedWidth(168);
    buildSideBar(sideBar);
    mid->addWidget(sideBar);

    m_stack = new QStackedWidget;
    m_overview = new OverviewPage;
    m_server   = new ServerPage;
    m_settings = new SettingsPage;
    m_memory   = new MemoryPage;
    m_sensitive= new SensitivePage;
    m_log      = new LogPage;
    m_post     = new PostPage;

    m_pages = {m_overview, m_server, m_settings, m_memory, m_sensitive, m_log, m_post};
    for (auto* p : m_pages) {
        m_stack->addWidget(p);
        connect(p, &BasePage::toast, this, &MainWindow::showToast);
    }
    mid->addWidget(m_stack, 1);
    root->addLayout(mid, 1);

    // ---- 底部日志 ----
    auto* logPanel = new QWidget;
    logPanel->setObjectName("LogPanel");
    logPanel->setFixedHeight(150);
    buildLogPanel(logPanel);
    root->addWidget(logPanel);

    // ---- Toast ----
    m_toast = new QLabel(central);
    m_toast->setAlignment(Qt::AlignCenter);
    m_toast->setVisible(false);
    m_toast->setStyleSheet(
        "background:rgba(22,32,46,0.96);border:1px solid rgba(76,201,240,0.42);"
        "border-radius:10px;padding:10px 22px;color:#e8f4ff;font-size:13px;");

    // 默认停在概览页
    onNavClicked(0);
}

void MainWindow::buildTitleBar(QWidget* bar) {
    auto* lay = new QHBoxLayout(bar);
    lay->setContentsMargins(16, 0, 10, 0);
    lay->setSpacing(10);

    auto* dot = new QLabel(bar);
    dot->setObjectName("TitleDot");
    lay->addWidget(dot);

    auto* title = new QLabel(QStringLiteral("大肥鱼 · 消息自动回复"), bar);
    title->setObjectName("TitleText");
    lay->addWidget(title);
    lay->addStretch();

    m_userLabel = new QLabel(QStringLiteral("未登录"), bar);
    m_userLabel->setObjectName("CardHint");
    lay->addWidget(m_userLabel);

    auto* minBtn = new QPushButton(QStringLiteral("—"), bar);
    minBtn->setObjectName("WinBtn");
    auto* maxBtn = new QPushButton(QStringLiteral("□"), bar);
    maxBtn->setObjectName("WinBtn");
    auto* closeBtn = new QPushButton(QStringLiteral("✕"), bar);
    closeBtn->setObjectName("WinBtnClose");
    closeBtn->setProperty("class", "WinBtn");
    // QSS 里 #WinBtn 只匹配 objectName，这里给关闭键单独加样式
    closeBtn->setStyleSheet(
        "QPushButton{background:transparent;border:none;border-radius:6px;"
        "color:#93a7bd;font-size:13px;min-width:34px;max-width:34px;"
        "min-height:28px;max-height:28px;}"
        "QPushButton:hover{background:#e5484d;color:#ffffff;}");

    lay->addWidget(minBtn);
    lay->addWidget(maxBtn);
    lay->addWidget(closeBtn);

    connect(minBtn, &QPushButton::clicked, this, &QWidget::showMinimized);
    connect(maxBtn, &QPushButton::clicked, this, [this]() {
        if (isMaximized()) showNormal();
        else showMaximized();
    });
    connect(closeBtn, &QPushButton::clicked, this, &QWidget::close);
}

void MainWindow::buildSideBar(QWidget* bar) {
    auto* lay = new QVBoxLayout(bar);
    lay->setContentsMargins(0, 14, 0, 14);
    lay->setSpacing(2);

    const QStringList names = {
        QStringLiteral("概览"),
        QStringLiteral("服务器"),
        QStringLiteral("设置"),
        QStringLiteral("记忆"),
        QStringLiteral("敏感词"),
        QStringLiteral("日志"),
        QStringLiteral("动态发布"),
    };

    auto* group = new QButtonGroup(this);
    group->setExclusive(true);

    for (int i = 0; i < names.size(); ++i) {
        auto* b = new QPushButton(names[i], bar);
        b->setObjectName("NavBtn");
        b->setCheckable(true);
        b->setCursor(Qt::PointingHandCursor);
        group->addButton(b, i);
        m_navBtns.append(b);
        lay->addWidget(b);
    }
    lay->addStretch();

    connect(group, &QButtonGroup::idClicked, this, &MainWindow::onNavClicked);
    if (!m_navBtns.isEmpty()) m_navBtns[0]->setChecked(true);
}

void MainWindow::buildLogPanel(QWidget* panel) {
    auto* lay = new QVBoxLayout(panel);
    lay->setContentsMargins(12, 8, 12, 8);
    lay->setSpacing(4);

    auto* head = new QHBoxLayout;
    auto* t = new QLabel(QStringLiteral("实时日志"), panel);
    t->setObjectName("LogHeader");
    head->addWidget(t);

    m_logCount = new QLabel(QStringLiteral("0 条"), panel);
    m_logCount->setObjectName("LogHeader");
    head->addWidget(m_logCount);
    head->addStretch();

    auto* clearBtn = new QPushButton(QStringLiteral("清屏"), panel);
    clearBtn->setFixedHeight(24);
    clearBtn->setStyleSheet("QPushButton{padding:2px 12px;font-size:12px;}");
    head->addWidget(clearBtn);
    lay->addLayout(head);

    m_logView = new QTextEdit(panel);
    m_logView->setObjectName("LogView");
    m_logView->setReadOnly(true);
    m_logView->setLineWrapMode(QTextEdit::NoWrap);
    lay->addWidget(m_logView, 1);

    connect(clearBtn, &QPushButton::clicked, this, [this]() {
        m_logView->clear();
        m_logLines = 0;
        m_logCount->setText(QStringLiteral("0 条"));
    });

    // 启动时把今天的日志尾部拉进来
    QJsonArray tail = Bridge::instance().logTail(60);
    for (const auto& v : tail) {
        QString line = v.toString();
        QString level = "INFO";
        if (line.contains("[ERROR]")) level = "ERROR";
        else if (line.contains("[WARN]")) level = "WARN";
        else if (line.contains("[SEND]")) level = "SEND";
        else if (line.contains("[AI]")) level = "AI";
        appendLog(level, line);
    }
}

void MainWindow::onNavClicked(int idx) {
    if (idx < 0 || idx >= m_pages.size()) return;
    m_stack->setCurrentIndex(idx);
    if (m_navBtns.value(idx)) m_navBtns[idx]->setChecked(true);
    // 切页时刷新一次，保证看到的是最新数据
    if (m_pages[idx]) m_pages[idx]->refresh();
}

void MainWindow::onEngineLog(const QString& level, const QString& msg) {
    appendLog(level, msg);

    // 引擎把「重试超限 / 已写入 ALERT.txt」当普通日志写出来，
    // 界面上只是一行黄字，没人会盯着看。这类事必须弹到系统通知。
    if (level == "ERROR" || level == "WARN") {
        if (msg.contains(QStringLiteral("重试超限")) ||
            msg.contains(QStringLiteral("ALERT.txt")) ||
            msg.contains(QStringLiteral("登录已失效")) ||
            msg.contains(QStringLiteral("发送受阻")) ||
            msg.contains(QStringLiteral("配额"))) {
            notify(QStringLiteral("自动回复提醒"), msg, true);
        }
    }
}

void MainWindow::appendLog(const QString& level, const QString& msg) {
    if (!m_logView) return;

    QString color = "#a9bccf";
    if (level == "ERROR") color = "#ff8a8f";
    else if (level == "WARN") color = "#ffcc66";
    else if (level == "SEND") color = "#5fd39a";
    else if (level == "AI") color = "#7dd8f5";
    else if (level == "SKIP") color = "#8a9bb0";

    QString ts = QDateTime::currentDateTime().toString("HH:mm:ss");
    QString html = QStringLiteral(
        "<span style='color:#4a5c70;'>%1</span> "
        "<span style='color:%2;'>%3</span>")
        .arg(ts, color, msg.toHtmlEscaped());

    m_logView->append(html);
    ++m_logLines;
    m_logCount->setText(QStringLiteral("%1 条").arg(m_logLines));

    // 超过 2000 行就砍掉前面，避免内存无限增长
    if (m_logLines > 2000) {
        auto* doc = m_logView->document();
        QTextCursor c(doc);
        c.movePosition(QTextCursor::Start);
        c.movePosition(QTextCursor::Down, QTextCursor::KeepAnchor, 500);
        c.removeSelectedText();
        m_logLines -= 500;
    }

    auto sb = m_logView->verticalScrollBar();
    sb->setValue(sb->maximum());
}

void MainWindow::onEngineState(const QJsonObject& state) {
    if (m_overview) m_overview->applyState(state);

    // 出错时弹系统通知 —— 这就是「通知没反应」要修的地方：
    // 原来引擎推了 error 状态，界面只是把状态点变红，从不通知到系统。
    const QString st = state.value("state").toString();
    if (st == "error") {
        QString note = state.value("note").toString();
        if (note.isEmpty()) note = QStringLiteral("引擎出错，详情看日志");
        notify(QStringLiteral("自动回复出错"), note, true);
    }
}

void MainWindow::setUserInfo(const QJsonObject& info) {
    QString name = info.value("uname").toString();
    if (name.isEmpty()) name = info.value("selfName").toString();
    if (name.isEmpty()) name = QStringLiteral("未登录");
    if (m_userLabel) m_userLabel->setText(name);
}

void MainWindow::showToast(const QString& msg, bool error) {
    if (!m_toast) return;
    m_toast->setText(msg);
    m_toast->setStyleSheet(
        QStringLiteral("background:rgba(22,32,46,0.96);border:1px solid %1;"
                       "border-radius:10px;padding:10px 22px;color:%2;font-size:13px;")
            .arg(error ? "rgba(229,72,77,0.72)" : "rgba(76,201,240,0.42)",
                 error ? "#ff9a9d" : "#e8f4ff"));
    m_toast->adjustSize();
    m_toast->move((width() - m_toast->width()) / 2, height() - 200);
    m_toast->setVisible(true);
    m_toast->raise();
    QTimer::singleShot(2200, m_toast, &QLabel::hide);
}

// ---------------------------------------------------------------- 无边框拖动
//
// 拖动乱跳的三个原因，都修在这里：
//
//   1. 用 frameGeometry() 算偏移。无边框窗口上 frameGeometry() 和 geometry()
//      不一定相等（Windows 会算进不可见的调整边框），偏移量本身就算错了，
//      一按下窗口就跳一下。
//   2. 每帧都用「当前鼠标全局坐标 - 固定偏移」重算窗口位置。鼠标事件是离散
//      到达的，一旦某帧坐标有抖动（高分屏 DPI 缩放、跨屏切换），误差会累积
//      成可见的跳动。
//   3. 只判断了 y < 44 就允许拖动，没排除标题栏上的按钮。在按钮上按下拖动
//      会和按钮的点击打架。
//
// 现在改成：按下时记下「窗口左上角」和「鼠标全局坐标」这一对基准点，
// 之后每帧都用 (基准窗口位置 + 鼠标位移) 算，误差不累积；
// 同时用 childAt() 排除按钮等交互控件。

void MainWindow::mousePressEvent(QMouseEvent* e) {
    if (e->button() == Qt::LeftButton && e->pos().y() < 44) {
        // 点在按钮/输入框上就交给它自己处理，不要抢来拖窗口
        QWidget* hit = childAt(e->pos());
        if (hit && hit != this && hit->inherits("QPushButton")) {
            QMainWindow::mousePressEvent(e);
            return;
        }
        m_dragging = true;
        // 基准：窗口当前左上角 + 鼠标当前全局坐标
        m_dragWinPos = pos();
        m_dragMousePos = e->globalPosition().toPoint();
        e->accept();
        return;
    }
    QMainWindow::mousePressEvent(e);
}

void MainWindow::mouseMoveEvent(QMouseEvent* e) {
    if (m_dragging && (e->buttons() & Qt::LeftButton)) {
        // 用相对位移，不用「当前坐标 - 固定偏移」：后者会把每帧的抖动累加进去
        const QPoint delta = e->globalPosition().toPoint() - m_dragMousePos;
        move(m_dragWinPos + delta);
        e->accept();
        return;
    }
    QMainWindow::mouseMoveEvent(e);
}

void MainWindow::mouseReleaseEvent(QMouseEvent* e) {
    m_dragging = false;
    QMainWindow::mouseReleaseEvent(e);
}
