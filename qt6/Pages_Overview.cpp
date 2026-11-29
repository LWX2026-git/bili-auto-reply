#include "Pages.h"
#include "Bridge.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QTextEdit>
#include <QLineEdit>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QComboBox>
#include <QCheckBox>
#include <QTableWidget>
#include <QHeaderView>
#include <QDateTime>
#include <QScrollArea>
#include <QJsonDocument>
#include <QMessageBox>
#include <QGroupBox>
#include <QFormLayout>
#include <QStyle>
#include <QTimer>

// ---------------------------------------------------------------- 公共构件

QWidget* makeCard(const QString& title, const QString& hint, QVBoxLayout** bodyOut) {
    auto* card = new QWidget;
    card->setObjectName("Card");
    auto* lay = new QVBoxLayout(card);
    lay->setContentsMargins(18, 16, 18, 16);
    lay->setSpacing(10);

    if (!title.isEmpty()) {
        auto* t = new QLabel(title, card);
        t->setObjectName("CardTitle");
        lay->addWidget(t);
    }
    if (!hint.isEmpty()) {
        auto* h = new QLabel(hint, card);
        h->setObjectName("CardHint");
        h->setWordWrap(true);
        lay->addWidget(h);
    }
    if (bodyOut) *bodyOut = lay;
    return card;
}

// 一行「标签 + 控件」
QWidget* makeRow(const QString& label, QWidget* w, const QString& hint) {
    auto* box = new QWidget;
    auto* lay = new QHBoxLayout(box);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(12);

    auto* l = new QLabel(label, box);
    l->setMinimumWidth(132);
    l->setMaximumWidth(132);
    lay->addWidget(l);
    lay->addWidget(w, 1);
    if (!hint.isEmpty()) {
        auto* h = new QLabel(hint, box);
        h->setObjectName("CardHint");
        lay->addWidget(h);
    }
    return box;
}

// ---------------------------------------------------------------- 概览页

OverviewPage::OverviewPage(QWidget* parent) : BasePage(parent) {
    buildUi();
    // 每秒刷新倒计时
    auto* t = new QTimer(this);
    t->setInterval(1000);
    connect(t, &QTimer::timeout, this, &OverviewPage::tickCountdown);
    t->start();

    // 每 3 秒拉一次引擎状态。
    // 原来只有一个 1 秒的定时器、只连了 tickCountdown，从不主动 refresh()，
    // 于是按钮可用性、状态灯、统计数字全都停在页面初始化那一刻的值 ——
    // 引擎其实在跑，界面却像死的，点「开始」也没有任何视觉反馈。
    auto* rt = new QTimer(this);
    rt->setInterval(3000);
    connect(rt, &QTimer::timeout, this, [this]() { refresh(); });
    rt->start();

    // 首帧也拉一次，别等 3 秒
    QTimer::singleShot(0, this, [this]() { refresh(); });
}

void OverviewPage::buildUi() {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(22, 20, 22, 20);
    root->setSpacing(16);

    // 顶部：状态 + 倒计时
    auto* top = new QHBoxLayout;
    top->setSpacing(16);

    // 左：倒计时大卡
    QVBoxLayout* cdBody = nullptr;
    auto* cdCard = makeCard(QString(), QString(), &cdBody);
    cdCard->setMinimumWidth(250);
    cdCard->setMaximumWidth(280);

    m_statusDot = new QLabel(cdCard);
    m_statusDot->setObjectName("StatusDot");
    m_statusDot->setProperty("state", "stopped");

    m_statusText = new QLabel(QStringLiteral("已停止"), cdCard);
    auto* statusRow = new QHBoxLayout;
    statusRow->setSpacing(8);
    statusRow->addWidget(m_statusDot);
    statusRow->addWidget(m_statusText);
    statusRow->addStretch();
    cdBody->addLayout(statusRow);

    m_countdown = new QLabel(QStringLiteral("--"), cdCard);
    m_countdown->setObjectName("CountdownValue");
    m_countdown->setAlignment(Qt::AlignCenter);
    cdBody->addWidget(m_countdown);

    m_countdownHint = new QLabel(QStringLiteral("距离下一轮检查"), cdCard);
    m_countdownHint->setObjectName("CountdownLabel");
    m_countdownHint->setAlignment(Qt::AlignCenter);
    cdBody->addWidget(m_countdownHint);

    m_replyProgress = new QLabel(cdCard);
    m_replyProgress->setObjectName("CountdownHint");
    m_replyProgress->setAlignment(Qt::AlignCenter);
    m_replyProgress->setWordWrap(true);
    cdBody->addWidget(m_replyProgress);
    cdBody->addStretch();

    top->addWidget(cdCard);

    // 右：统计格子
    auto* grid = new QGridLayout;
    grid->setSpacing(12);

    auto mkStat = [&](const QString& label, QLabel** valOut, int col, int r) {
        auto* c = new QWidget;
        c->setObjectName("StatCard");
        auto* v = new QVBoxLayout(c);
        v->setContentsMargins(16, 14, 16, 14);
        v->setSpacing(4);
        auto* val = new QLabel(QStringLiteral("0"), c);
        val->setObjectName("StatValue");
        auto* lb = new QLabel(label, c);
        lb->setObjectName("StatLabel");
        v->addWidget(val);
        v->addWidget(lb);
        grid->addWidget(c, r, col);
        *valOut = val;
    };

    mkStat(QStringLiteral("累计回复"), &m_statReplied, 0, 0);
    mkStat(QStringLiteral("今日回复"), &m_statToday, 1, 0);
    mkStat(QStringLiteral("待处理队列"), &m_statQueue, 2, 0);
    mkStat(QStringLiteral("累计失败"), &m_statFailed, 0, 1);
    mkStat(QStringLiteral("记忆人数"), &m_statMemory, 1, 1);

    top->addLayout(grid, 1);
    root->addLayout(top);

    // 操作按钮
    auto* btns = new QHBoxLayout;
    btns->setSpacing(10);
    m_btnStart = new QPushButton(QStringLiteral("启动自动回复"), this);
    m_btnStart->setObjectName("Primary");
    m_btnStop = new QPushButton(QStringLiteral("停止"), this);
    m_btnStop->setObjectName("Danger");
    m_btnOnce = new QPushButton(QStringLiteral("立即跑一轮"), this);

    btns->addWidget(m_btnStart);
    btns->addWidget(m_btnStop);
    btns->addWidget(m_btnOnce);
    btns->addStretch();
    root->addLayout(btns);

    // 最近回复列表
    QVBoxLayout* recentBody = nullptr;
    auto* recentCard = makeCard(QStringLiteral("最近处理"),
                                QStringLiteral("最新的在上面，最多 40 条"), &recentBody);
    auto* recentTable = new QTableWidget(0, 4, recentCard);
    recentTable->setObjectName("RecentTable");
    recentTable->setHorizontalHeaderLabels(
        {QStringLiteral("对象"), QStringLiteral("类型"), QStringLiteral("状态"), QStringLiteral("内容")});
    recentTable->horizontalHeader()->setStretchLastSection(true);
    recentTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    recentTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    recentTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    recentTable->verticalHeader()->setVisible(false);
    recentTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    recentTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    recentTable->setShowGrid(false);
    recentBody->addWidget(recentTable, 1);
    root->addWidget(recentCard, 1);

    // 信号
    connect(m_btnStart, &QPushButton::clicked, this, [this]() {
        QJsonObject r = Bridge::instance().engineStart();
        if (r.contains("error")) {
            emit toast(r.value("error").toString(), true);
        } else {
            emit toast(QStringLiteral("引擎已启动"), false);
        }
        refresh();
    });
    connect(m_btnStop, &QPushButton::clicked, this, [this]() {
        Bridge::instance().engineStop();
        emit toast(QStringLiteral("引擎已停止"), false);
        refresh();
    });
    connect(m_btnOnce, &QPushButton::clicked, this, [this]() {
        m_btnOnce->setEnabled(false);
        m_btnOnce->setText(QStringLiteral("正在跑…"));
        QJsonObject r = Bridge::instance().engineTickOnce();
        m_btnOnce->setEnabled(true);
        m_btnOnce->setText(QStringLiteral("立即跑一轮"));
        if (r.contains("error")) emit toast(r.value("error").toString(), true);
        else emit toast(QStringLiteral("本轮完成"), false);
        refresh();
    });
}

void OverviewPage::refresh() {
    auto& B = Bridge::instance();

    QJsonObject st = B.stats();
    m_statReplied->setText(QString::number(st.value("replied").toInt()));
    m_statToday->setText(QString::number(st.value("sentToday").toInt()));
    m_statFailed->setText(QString::number(st.value("failed").toInt()));

    QJsonObject es = B.engineStatus();
    m_engineState = es.value("state").toString("stopped");
    m_nextTickAt = es.value("nextTickAt").toVariant().toLongLong();
    m_lastTickAt = es.value("lastTickAt").toVariant().toLongLong();
    m_curIdx = es.value("curIdx").toInt();
    m_curTotal = es.value("curTotal").toInt();
    m_curWho = es.value("curWho").toString();

    m_statQueue->setText(QString::number(es.value("queue").toInt()));

    int memCount = B.memoryList().size();
    m_statMemory->setText(QString::number(memCount));

    // 状态点
    // 引擎有四个「活着」的阶段：running（线程起来了）、polling（正在拉消息）、
    // idle（等下一轮）、working（正在逐条回复）。只认 running/working 会让
    // 轮询间隙显示「已停止」、开始按钮重新亮起 —— 看上去像点了没反应。
    QString dotState = "stopped";
    QString stText = QStringLiteral("已停止");
    if (m_engineState == "running")      { dotState = "running"; stText = QStringLiteral("运行中"); }
    else if (m_engineState == "polling") { dotState = "running"; stText = QStringLiteral("检查消息中"); }
    else if (m_engineState == "idle")    { dotState = "running"; stText = QStringLiteral("等待下一轮"); }
    else if (m_engineState == "working") { dotState = "running"; stText = QStringLiteral("正在回复"); }
    else if (m_engineState == "error")   { dotState = "error";   stText = QStringLiteral("出错"); }
    m_statusDot->setProperty("state", dotState);
    m_statusDot->style()->unpolish(m_statusDot);
    m_statusDot->style()->polish(m_statusDot);
    m_statusText->setText(stText);

    const bool alive = (m_engineState == "running" || m_engineState == "polling" ||
                        m_engineState == "idle"    || m_engineState == "working");
    m_btnStart->setEnabled(!alive);
    m_btnStop->setEnabled(alive);

    // 最近列表
    auto* table = findChild<QTableWidget*>("RecentTable");
    if (table) {
        QJsonArray recent = es.value("recent").toArray();
        table->setRowCount(recent.size());
        for (int i = 0; i < recent.size(); ++i) {
            QJsonObject o = recent.at(i).toObject();
            table->setItem(i, 0, new QTableWidgetItem(o.value("name").toString()));
            QString kind = o.value("kind").toString();
            if (kind == "dm") kind = QStringLiteral("私信");
            else if (kind == "comment") kind = QStringLiteral("评论");
            else if (kind == "mention") kind = QStringLiteral("@");
            table->setItem(i, 1, new QTableWidgetItem(kind));
            table->setItem(i, 2, new QTableWidgetItem(o.value("status").toString()));
            table->setItem(i, 3, new QTableWidgetItem(o.value("text").toString()));
        }
    }
    tickCountdown();
}

void OverviewPage::applyState(const QJsonObject& state) {
    m_engineState = state.value("state").toString(m_engineState);
    m_nextTickAt = state.value("nextTickAt").toVariant().toLongLong();
    m_lastTickAt = state.value("lastTickAt").toVariant().toLongLong();
    m_curIdx = state.value("curIdx").toInt();
    m_curTotal = state.value("curTotal").toInt();
    m_curWho = state.value("curWho").toString();

    if (state.contains("repliedAll")) m_statReplied->setText(QString::number(state.value("repliedAll").toInt()));
    if (state.contains("sentToday")) m_statToday->setText(QString::number(state.value("sentToday").toInt()));
    if (state.contains("failedAll")) m_statFailed->setText(QString::number(state.value("failedAll").toInt()));
    if (state.contains("queue")) m_statQueue->setText(QString::number(state.value("queue").toInt()));

    QString dotState = "stopped", stText = QStringLiteral("已停止");
    if (m_engineState == "running")      { dotState = "running"; stText = QStringLiteral("运行中"); }
    else if (m_engineState == "polling") { dotState = "running"; stText = QStringLiteral("检查消息中"); }
    else if (m_engineState == "idle")    { dotState = "running"; stText = QStringLiteral("等待下一轮"); }
    else if (m_engineState == "working") { dotState = "running"; stText = QStringLiteral("正在回复"); }
    else if (m_engineState == "error")   { dotState = "error";   stText = QStringLiteral("出错"); }
    m_statusDot->setProperty("state", dotState);
    m_statusDot->style()->unpolish(m_statusDot);
    m_statusDot->style()->polish(m_statusDot);
    m_statusText->setText(stText);

    // 引擎在跑（无论处于哪个阶段）时，「停止」要能点，「开始」要禁用。
    // 原来只认 running/working，导致 polling 和 idle 期间两个按钮都是灰的 ——
    // 这就是「点开始没反应」的直接原因。
    const bool alive = (m_engineState == "running" || m_engineState == "polling" ||
                        m_engineState == "idle"    || m_engineState == "working");
    m_btnStart->setEnabled(!alive);
    m_btnStop->setEnabled(alive);

    if (state.contains("recent")) {
        auto* table = findChild<QTableWidget*>("RecentTable");
        QJsonArray recent = state.value("recent").toArray();
        if (table) {
            table->setRowCount(recent.size());
            for (int i = 0; i < recent.size(); ++i) {
                QJsonObject o = recent.at(i).toObject();
                table->setItem(i, 0, new QTableWidgetItem(o.value("name").toString()));
                QString kind = o.value("kind").toString();
                if (kind == "dm") kind = QStringLiteral("私信");
                else if (kind == "comment") kind = QStringLiteral("评论");
                else if (kind == "mention") kind = QStringLiteral("@");
                table->setItem(i, 1, new QTableWidgetItem(kind));
                table->setItem(i, 2, new QTableWidgetItem(o.value("status").toString()));
                table->setItem(i, 3, new QTableWidgetItem(o.value("text").toString()));
            }
        }
    }
    tickCountdown();
}

void OverviewPage::tickCountdown() {
    qint64 now = QDateTime::currentSecsSinceEpoch();

    // 只要引擎活着（running/polling/idle/working 都算），就继续走倒计时。
    // 原来只认 running 和 working，于是 polling/idle 期间倒计时变 "--"，
    // 看起来像没在跑，其实线程一直在转。
    const bool alive = (m_engineState == "running" || m_engineState == "polling" ||
                        m_engineState == "idle"    || m_engineState == "working");
    if (!alive) {
        m_countdown->setText("--");
        m_countdownHint->setText(QStringLiteral("引擎未运行"));
        m_replyProgress->clear();
        return;
    }

    if (m_curTotal > 0) {
        m_replyProgress->setText(
            QStringLiteral("正在回复 %1/%2  %3").arg(m_curIdx).arg(m_curTotal).arg(m_curWho));
    } else {
        m_replyProgress->clear();
    }

    if (m_nextTickAt <= 0) {
        m_countdown->setText("--");
        m_countdownHint->setText(QStringLiteral("等待下一轮"));
        return;
    }

    qint64 left = m_nextTickAt - now;
    if (left < 0) left = 0;
    int mm = int(left / 60);
    int ss = int(left % 60);
    m_countdown->setText(QStringLiteral("%1:%2")
                             .arg(mm, 2, 10, QLatin1Char('0'))
                             .arg(ss, 2, 10, QLatin1Char('0')));
    m_countdownHint->setText(QStringLiteral("距离下一轮检查"));
}
