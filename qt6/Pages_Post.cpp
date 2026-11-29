#include "Pages.h"
#include "Bridge.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QTextEdit>
#include <QLineEdit>
#include <QSpinBox>
#include <QScrollArea>
#include <QMessageBox>
#include <QApplication>
#include <QJsonArray>
#include <QJsonDocument>

// ---------------------------------------------------------------- 动态发布页

PostPage::PostPage(QWidget* parent) : BasePage(parent) {
    buildUi();
    refresh();
}

void PostPage::buildUi() {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    root->addWidget(scroll);

    auto* inner = new QWidget;
    auto* lay = new QVBoxLayout(inner);
    lay->setContentsMargins(22, 20, 22, 20);
    lay->setSpacing(16);
    scroll->setWidget(inner);

    auto* title = new QLabel(QStringLiteral("动态发布"), inner);
    title->setObjectName("SectionTitle");
    lay->addWidget(title);

    auto* sub = new QLabel(
        QStringLiteral("日报、维护公告、更新日志都发到 B 站动态。发布前可以先生成预览再改。"), inner);
    sub->setObjectName("CardHint");
    lay->addWidget(sub);

    // ---- 鲸鱼日报 ----
    QVBoxLayout* dailyBody = nullptr;
    auto* dailyCard = makeCard(QStringLiteral("鲸鱼日报"),
        QStringLiteral("每天 23:30 自动发一份。也可以现在手动生成。"), &dailyBody);
    m_dailyText = new QTextEdit(dailyCard);
    m_dailyText->setMinimumHeight(180);
    m_dailyText->setPlaceholderText(QStringLiteral("点「生成草稿」让 AI 写一份今天的日报"));
    dailyBody->addWidget(m_dailyText);

    auto* dailyBtns = new QHBoxLayout;
    auto* buildDailyBtn = new QPushButton(QStringLiteral("生成草稿"), dailyCard);
    auto* pubDailyBtn = new QPushButton(QStringLiteral("发布日报"), dailyCard);
    pubDailyBtn->setObjectName("Primary");
    dailyBtns->addWidget(buildDailyBtn);
    dailyBtns->addWidget(pubDailyBtn);
    dailyBtns->addStretch();
    dailyBody->addLayout(dailyBtns);
    lay->addWidget(dailyCard);

    // ---- 更新日志 ----
    QVBoxLayout* clBody = nullptr;
    auto* clCard = makeCard(QStringLiteral("更新日志"),
        QStringLiteral("左边一行一条写这次改了什么，右边生成鲸鱼娘口吻的文案"), &clBody);

    auto* clRow = new QHBoxLayout;
    m_changelogInput = new QTextEdit(clCard);
    m_changelogInput->setPlaceholderText(
        QStringLiteral("每行一条改动，例如：\n修复登录失败时只显示「未知错误」\n界面改成 Qt6 深色主题"));
    m_changelogInput->setMinimumHeight(140);

    m_changelogOut = new QTextEdit(clCard);
    m_changelogOut->setPlaceholderText(QStringLiteral("生成的更新日志会出现在这里"));
    m_changelogOut->setMinimumHeight(140);

    clRow->addWidget(m_changelogInput);
    clRow->addWidget(m_changelogOut);
    clBody->addLayout(clRow);

    auto* clBtns = new QHBoxLayout;
    auto* buildClBtn = new QPushButton(QStringLiteral("生成更新日志"), clCard);
    auto* pubClBtn = new QPushButton(QStringLiteral("发布这条"), clCard);
    clBtns->addWidget(buildClBtn);
    clBtns->addWidget(pubClBtn);
    clBtns->addStretch();
    clBody->addLayout(clBtns);
    lay->addWidget(clCard);

    // ---- 维护公告 ----
    QVBoxLayout* mtBody = nullptr;
    auto* mtCard = makeCard(QStringLiteral("维护公告"),
        QStringLiteral("固定文案，每次更新前发一条，告诉观众消息可能延迟"), &mtBody);
    auto* pubMtBtn = new QPushButton(QStringLiteral("发布维护公告"), mtCard);
    pubMtBtn->setObjectName("Primary");
    mtBody->addWidget(pubMtBtn, 0, Qt::AlignLeft);
    lay->addWidget(mtCard);

    // ---- 随手发 ----
    QVBoxLayout* freeBody = nullptr;
    auto* freeCard = makeCard(QStringLiteral("随手发一条"), QString(), &freeBody);
    m_freeText = new QTextEdit(freeCard);
    m_freeText->setMinimumHeight(110);
    m_freeText->setPlaceholderText(QStringLiteral("想说什么就写什么，直接发到动态"));
    freeBody->addWidget(m_freeText);
    auto* pubFreeBtn = new QPushButton(QStringLiteral("发布"), freeCard);
    pubFreeBtn->setObjectName("Primary");
    freeBody->addWidget(pubFreeBtn, 0, Qt::AlignLeft);
    lay->addWidget(freeCard);

    m_postStatus = new QLabel(inner);
    m_postStatus->setObjectName("CardHint");
    m_postStatus->setWordWrap(true);
    lay->addWidget(m_postStatus);
    lay->addStretch();

    // ---- 信号 ----
    connect(buildDailyBtn, &QPushButton::clicked, this, &PostPage::doBuildDaily);
    connect(pubDailyBtn, &QPushButton::clicked, this, &PostPage::doPublishDaily);
    connect(buildClBtn, &QPushButton::clicked, this, &PostPage::doBuildChangelog);
    connect(pubMtBtn, &QPushButton::clicked, this, &PostPage::doPublishMaintenance);
    connect(pubFreeBtn, &QPushButton::clicked, this, &PostPage::doPublishText);
    connect(pubClBtn, &QPushButton::clicked, this, [this]() {
        QString text = m_changelogOut->toPlainText().trimmed();
        if (text.isEmpty()) {
            m_postStatus->setText(QStringLiteral("先生成更新日志再发布"));
            return;
        }
        auto ret = QMessageBox::question(this, QStringLiteral("确认发布"),
            QStringLiteral("这条会公开到 B 站动态，确定发吗？"));
        if (ret != QMessageBox::Yes) return;
        QJsonObject r = Bridge::instance().reportCall("publish.text", {text});
        if (r.value("ok").toBool()) {
            m_postStatus->setText(QStringLiteral("更新日志已发布"));
            emit toast(QStringLiteral("已发布"), false);
        } else {
            QString err = r.value("error").toString();
            if (err.isEmpty()) err = QStringLiteral("发布失败");
            m_postStatus->setText(err);
            emit toast(err, true);
        }
    });
}

void PostPage::refresh() {
    QJsonObject st = Bridge::instance().reportCall("status");
    QString last = st.value("lastDailyDate").toString();
    if (!last.isEmpty()) {
        m_postStatus->setText(QStringLiteral("上次日报：%1").arg(last));
    }
}

void PostPage::doBuildDaily() {
    m_postStatus->setText(QStringLiteral("正在生成日报…"));
    QApplication::processEvents();
    QJsonObject r = Bridge::instance().reportCall("build.daily");
    if (r.value("ok").toBool()) {
        m_dailyText->setPlainText(r.value("text").toString());
        m_postStatus->setText(QStringLiteral("草稿已生成，检查一下再发布"));
    } else {
        QString err = r.value("error").toString();
        if (err.isEmpty()) err = QStringLiteral("生成失败");
        m_postStatus->setText(err);
        emit toast(err, true);
    }
}

void PostPage::doPublishDaily() {
    QString text = m_dailyText->toPlainText().trimmed();
    if (text.isEmpty()) {
        // 没草稿就先生成
        doBuildDaily();
        text = m_dailyText->toPlainText().trimmed();
        if (text.isEmpty()) return;
    }
    auto ret = QMessageBox::question(this, QStringLiteral("确认发布"),
        QStringLiteral("这条会公开到 B 站动态，确定发吗？"));
    if (ret != QMessageBox::Yes) return;

    m_postStatus->setText(QStringLiteral("正在发布…"));
    QApplication::processEvents();
    QJsonObject r = Bridge::instance().reportCall("publish.text", {text});
    if (r.value("ok").toBool()) {
        m_postStatus->setText(QStringLiteral("日报已发布"));
        emit toast(QStringLiteral("日报已发布"), false);
    } else {
        QString err = r.value("error").toString();
        if (err.isEmpty()) err = QStringLiteral("发布失败");
        m_postStatus->setText(err);
        emit toast(err, true);
    }
}

void PostPage::doBuildChangelog() {
    QString raw = m_changelogInput->toPlainText().trimmed();
    if (raw.isEmpty()) {
        m_postStatus->setText(QStringLiteral("先在左边写几条改动"));
        return;
    }
    QJsonArray changes;
    for (const QString& line : raw.split('\n', Qt::SkipEmptyParts)) {
        QString t = line.trimmed();
        if (!t.isEmpty()) changes.append(t);
    }
    m_postStatus->setText(QStringLiteral("正在生成更新日志…"));
    QApplication::processEvents();

    QString changesJson = QString::fromUtf8(
        QJsonDocument(changes).toJson(QJsonDocument::Compact));
    QJsonObject r = Bridge::instance().reportCall("build.changelog", {changesJson, 0LL});
    if (r.value("ok").toBool()) {
        m_changelogOut->setPlainText(r.value("text").toString());
        m_postStatus->setText(QStringLiteral("更新日志已生成"));
    } else {
        QString err = r.value("error").toString();
        if (err.isEmpty()) err = QStringLiteral("生成失败");
        m_postStatus->setText(err);
        emit toast(err, true);
    }
}

void PostPage::doPublishMaintenance() {
    auto ret = QMessageBox::question(this, QStringLiteral("确认发布"),
        QStringLiteral("维护公告会公开到 B 站动态，确定发吗？"));
    if (ret != QMessageBox::Yes) return;

    m_postStatus->setText(QStringLiteral("正在发布维护公告…"));
    QApplication::processEvents();
    QJsonObject r = Bridge::instance().reportCall("publish.maintenance");
    if (r.value("ok").toBool()) {
        m_postStatus->setText(QStringLiteral("维护公告已发布"));
        emit toast(QStringLiteral("已发布"), false);
    } else {
        QString err = r.value("error").toString();
        if (err.isEmpty()) err = QStringLiteral("发布失败");
        m_postStatus->setText(err);
        emit toast(err, true);
    }
}

void PostPage::doPublishText() {
    QString text = m_freeText->toPlainText().trimmed();
    if (text.isEmpty()) {
        m_postStatus->setText(QStringLiteral("内容不能为空"));
        return;
    }
    auto ret = QMessageBox::question(this, QStringLiteral("确认发布"),
        QStringLiteral("这条会公开到 B 站动态，确定发吗？"));
    if (ret != QMessageBox::Yes) return;

    m_postStatus->setText(QStringLiteral("正在发布…"));
    QApplication::processEvents();
    QJsonObject r = Bridge::instance().reportCall("publish.text", {text});
    if (r.value("ok").toBool()) {
        m_postStatus->setText(QStringLiteral("已发布"));
        m_freeText->clear();
        emit toast(QStringLiteral("已发布"), false);
    } else {
        QString err = r.value("error").toString();
        if (err.isEmpty()) err = QStringLiteral("发布失败");
        m_postStatus->setText(err);
        emit toast(err, true);
    }
}
