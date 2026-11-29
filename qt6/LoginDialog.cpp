#include "LoginDialog.h"
#include "Bridge.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QLineEdit>
#include <QTabWidget>
#include <QTimer>
#include <QPainter>
#include <QMessageBox>
#include <QApplication>
#include <QClipboard>
#include <QJsonArray>

#include "qrcodegen.hpp"

// 把二维码内容画成 QPixmap。
// qrcodegen 只给模块矩阵，绘制要自己做——用整数倍缩放保证边缘锐利，
// 再加 4 个模块的静区（quiet zone），否则很多手机扫不出来。
static QPixmap renderQr(const QString& text, int targetPx) {
    using qrcodegen::QrCode;
    QByteArray utf8 = text.toUtf8();
    QrCode qr = QrCode::encodeText(utf8.constData(), QrCode::Ecc::MEDIUM);

    const int quiet = 4;
    int size = qr.getSize() + quiet * 2;
    int scale = qMax(1, targetPx / size);
    int px = size * scale;

    QPixmap pm(px, px);
    pm.fill(Qt::white);
    QPainter p(&pm);
    p.setPen(Qt::NoPen);
    p.setBrush(Qt::black);
    for (int y = 0; y < qr.getSize(); ++y) {
        for (int x = 0; x < qr.getSize(); ++x) {
            if (qr.getModule(x, y)) {
                p.drawRect((x + quiet) * scale, (y + quiet) * scale, scale, scale);
            }
        }
    }
    p.end();
    return pm;
}

LoginDialog::LoginDialog(QWidget* parent) : QDialog(parent) {
    setWindowTitle(QStringLiteral("登录 B 站"));
    setFixedSize(460, 560);
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
    buildUi();

    // 这里不做「已登录就自动跳过」的判断。
    // QDialog::exec() 一开始就会 setResult(0)，把构造函数里 accept() 的结果冲掉，
    // 放这里永远不会生效 —— 之前就是这么踩的坑。
    // 跳过登录的逻辑统一放在 main.cpp，在构造本对话框之前判断。
}

LoginDialog::~LoginDialog() = default;

void LoginDialog::buildUi() {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(28, 26, 28, 22);
    root->setSpacing(14);

    // 标题
    auto* title = new QLabel(QStringLiteral("鲸鱼娘 · 消息自动回复"), this);
    title->setObjectName("SectionTitle");
    title->setAlignment(Qt::AlignCenter);
    root->addWidget(title);

    auto* sub = new QLabel(QStringLiteral("先登录，才能替你看着消息"), this);
    sub->setObjectName("SectionSub");
    sub->setAlignment(Qt::AlignCenter);
    root->addWidget(sub);

    m_tabs = new QTabWidget(this);
    root->addWidget(m_tabs, 1);

    // ---------------- 扫码页 ----------------
    auto* qrPage = new QWidget;
    auto* qrLay = new QVBoxLayout(qrPage);
    qrLay->setContentsMargins(14, 18, 14, 14);
    qrLay->setSpacing(12);

    m_qrImage = new QLabel(qrPage);
    m_qrImage->setAlignment(Qt::AlignCenter);
    m_qrImage->setFixedSize(260, 260);
    m_qrImage->setStyleSheet("background:#ffffff;border-radius:12px;");
    qrLay->addWidget(m_qrImage, 0, Qt::AlignHCenter);

    m_qrHint = new QLabel(QStringLiteral("用手机 B 站扫一扫"), qrPage);
    m_qrHint->setObjectName("CardHint");
    m_qrHint->setAlignment(Qt::AlignCenter);
    m_qrHint->setWordWrap(true);
    qrLay->addWidget(m_qrHint);

    m_qrRefresh = new QPushButton(QStringLiteral("刷新二维码"), qrPage);
    qrLay->addWidget(m_qrRefresh, 0, Qt::AlignHCenter);
    qrLay->addStretch();

    m_tabs->addTab(qrPage, QStringLiteral("扫码登录"));

    // ---------------- Cookie 页 ----------------
    auto* ckPage = new QWidget;
    auto* ckLay = new QVBoxLayout(ckPage);
    ckLay->setContentsMargins(14, 18, 14, 14);
    ckLay->setSpacing(10);

    auto* tip = new QLabel(
        QStringLiteral("从浏览器复制完整 Cookie 粘进来。\n"
                       "需要包含 SESSDATA、bili_jct、DedeUserID 三项。\n"
                       "F12 → Application → Cookies → bilibili.com"),
        ckPage);
    tip->setObjectName("CardHint");
    tip->setWordWrap(true);
    ckLay->addWidget(tip);

    m_cookieEdit = new QLineEdit(ckPage);
    m_cookieEdit->setPlaceholderText(QStringLiteral("SESSDATA=xxx; bili_jct=yyy; DedeUserID=zzz"));
    ckLay->addWidget(m_cookieEdit);

    m_cookieBtn = new QPushButton(QStringLiteral("用这个 Cookie 登录"), ckPage);
    m_cookieBtn->setObjectName("Primary");
    ckLay->addWidget(m_cookieBtn);
    ckLay->addStretch();

    m_tabs->addTab(ckPage, QStringLiteral("粘贴 Cookie"));

    // 状态提示
    m_msg = new QLabel(this);
    m_msg->setWordWrap(true);
    m_msg->setMinimumHeight(38);
    m_msg->setAlignment(Qt::AlignCenter);
    root->addWidget(m_msg);

    // 关闭按钮
    auto* closeBtn = new QPushButton(QStringLiteral("先不登录"), this);
    root->addWidget(closeBtn);

    // ---------------- 信号 ----------------
    connect(m_qrRefresh, &QPushButton::clicked, this, &LoginDialog::onRefreshQr);
    connect(m_cookieBtn, &QPushButton::clicked, this, &LoginDialog::onCookieLogin);
    connect(m_cookieEdit, &QLineEdit::returnPressed, this, &LoginDialog::onCookieLogin);
    connect(m_tabs, &QTabWidget::currentChanged, this, &LoginDialog::onSwitchTab);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::reject);

    m_pollTimer = new QTimer(this);
    m_pollTimer->setInterval(2000);
    connect(m_pollTimer, &QTimer::timeout, this, &LoginDialog::onPollQr);

    // 默认直接开始扫码
    QTimer::singleShot(120, this, &LoginDialog::onRefreshQr);
}

void LoginDialog::onSwitchTab(int idx) {
    if (idx == 0) {
        if (m_qrKey.isEmpty()) onRefreshQr();
    } else {
        stopPolling();
    }
}

void LoginDialog::onRefreshQr() {
    setBusy(true, QStringLiteral("正在获取二维码…"));
    stopPolling();
    m_qrKey.clear();
    m_qrElapsed = 0;

    QJsonObject r = Bridge::instance().biliCall("qr.generate");
    if (!r.value("ok").toBool()) {
        QString err = r.value("error").toString();
        if (err.isEmpty()) err = QStringLiteral("获取二维码失败");
        showError(err);
        setBusy(false);
        return;
    }
    m_qrKey = r.value("qrcodeKey").toString();
    QString url = r.value("url").toString();
    if (m_qrKey.isEmpty() || url.isEmpty()) {
        showError(QStringLiteral("二维码数据不完整，请重试"));
        setBusy(false);
        return;
    }

    m_qrImage->setPixmap(renderQr(url, 250));
    showInfo(QStringLiteral("用手机 B 站扫码，扫完在手机上点确认"));
    setBusy(false);
    startPolling();
}

void LoginDialog::startPolling() {
    m_qrElapsed = 0;
    m_pollTimer->start();
}

void LoginDialog::stopPolling() {
    if (m_pollTimer) m_pollTimer->stop();
}

void LoginDialog::onPollQr() {
    if (m_qrKey.isEmpty()) return;
    m_qrElapsed += 2;
    // B 站二维码有效期约 180 秒，超时就停，别一直空转
    if (m_qrElapsed > 180) {
        stopPolling();
        showError(QStringLiteral("二维码已过期，点「刷新二维码」重新获取"));
        return;
    }

    QJsonObject r = Bridge::instance().biliCall("qr.poll", {m_qrKey});
    QString state = r.value("state").toString();

    if (state == "ok") {
        stopPolling();
        acceptLogin(r);
        return;
    }
    if (state == "scanned") {
        showInfo(QStringLiteral("已扫码，请在手机上确认登录"));
        return;
    }
    if (state == "expired") {
        stopPolling();
        showError(QStringLiteral("二维码已过期，点「刷新二维码」重新获取"));
        return;
    }
    // waiting / 其他：继续等
}

void LoginDialog::onCookieLogin() {
    QString ck = m_cookieEdit->text().trimmed();
    if (ck.isEmpty()) {
        showError(QStringLiteral("先粘贴 Cookie 再点登录"));
        return;
    }
    if (!ck.contains("SESSDATA=", Qt::CaseInsensitive)) {
        showError(QStringLiteral("这段内容里没有 SESSDATA，请复制完整 Cookie"));
        return;
    }

    setBusy(true, QStringLiteral("正在验证 Cookie…"));
    QApplication::processEvents();

    QJsonObject r = Bridge::instance().biliCall("login.cookie", {ck});
    setBusy(false);

    if (!r.value("ok").toBool()) {
        // 这里必须把真实原因显示出来。以前界面层只传 ok 不传 error，
        // 用户只能看到「未知错误」，白折腾半天。
        QString err = r.value("error").toString();
        if (err.isEmpty()) err = r.value("message").toString();
        if (err.isEmpty()) err = QStringLiteral("登录失败（未返回原因）");
        showError(err);
        return;
    }
    acceptLogin(r);
}

void LoginDialog::acceptLogin(const QJsonObject& info) {
    m_user = info;
    // 补一次 status，拿到完整字段（头像、等级）
    QJsonObject st = Bridge::instance().status();
    if (st.value("signedIn").toBool()) m_user = st;

    Bridge::instance().log("INFO",
        QStringLiteral("登录成功：%1").arg(m_user.value("uname").toString()));
    accept();
}

void LoginDialog::setBusy(bool busy, const QString& hint) {
    m_qrRefresh->setEnabled(!busy);
    m_cookieBtn->setEnabled(!busy);
    if (busy) {
        m_qrRefresh->setText(QStringLiteral("请稍候…"));
        if (!hint.isEmpty()) showInfo(hint);
    } else {
        m_qrRefresh->setText(QStringLiteral("刷新二维码"));
    }
}

void LoginDialog::showError(const QString& msg) {
    m_msg->setStyleSheet("color:#ff9a9d;");
    m_msg->setText(msg);
}

void LoginDialog::showInfo(const QString& msg) {
    m_msg->setStyleSheet("color:#7c92a9;");
    m_msg->setText(msg);
}
