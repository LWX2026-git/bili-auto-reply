#include <QApplication>
#include <QMessageBox>
#include <QDir>
#include <QIcon>
#include <QDebug>

#include "Theme.h"
#include "Bridge.h"
#include "LoginDialog.h"
#include "MainWindow.h"

#include "bf_report.h"

// 版本号变更会触发维护公告，和旧版保持同一套机制
#define BF_APP_VERSION "0.1.2"

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("大肥鱼消息自动回复"));
    app.setOrganizationName(QStringLiteral("bigfish"));
    app.setApplicationVersion(QStringLiteral(BF_APP_VERSION));

    // 图标同时给窗口和托盘用
    QIcon appIcon(QStringLiteral(":/res/icon.png"));
    if (!appIcon.isNull()) app.setWindowIcon(appIcon);

    Theme::apply(app);

    // 数据目录固定在 exe 同级 data，和旧版共用同一份数据
    QString dataDir = QCoreApplication::applicationDirPath() + "/data";
    if (!Bridge::instance().init(dataDir)) {
        QMessageBox::critical(nullptr, QStringLiteral("启动失败"),
            QStringLiteral("数据目录初始化失败：\n%1").arg(dataDir));
        return 1;
    }

    // ---- 命令行开关 ----
    // 安装程序用它来开关开机自启，避免装完还要用户自己进设置页点。
    {
        const QStringList args = QCoreApplication::arguments();
        if (args.contains(QStringLiteral("--set-autostart"))) {
            QJsonObject r = Bridge::instance().coreCall("autostart.set",
                                                        {QVariant(true)});
            Bridge::instance().log("INFO",
                r.contains("error")
                    ? QStringLiteral("写入开机自启失败：") + r.value("error").toString()
                    : QStringLiteral("已按安装选项写入开机自启"));
            return 0;   // 只做这一件事，不启界面
        }
        if (args.contains(QStringLiteral("--clear-autostart"))) {
            Bridge::instance().coreCall("autostart.set", {QVariant(false)});
            return 0;
        }
    }

    // report 依赖 core / bili 已初始化，必须在它们之后
    {
        QByteArray d = dataDir.toUtf8();
        char* r = bf_report_init(d.constData());
        if (r) bf_report_free(r);

        QByteArray v = QString(BF_APP_VERSION).toUtf8();
        char* vr = bf_report_check_version(v.constData());
        if (vr) bf_report_free(vr);

        bf_report_start_scheduler();
    }

    Bridge::instance().log("INFO",
        QStringLiteral("Qt6 版启动，版本 %1").arg(BF_APP_VERSION));

    // ---- 登录 ----
    // 注意：不能靠 LoginDialog 构造函数里调 accept() 来跳过登录。
    // QDialog::exec() 开头会 setResult(0)，把构造函数里设的结果冲掉，
    // 于是 exec() 永远返回 Rejected —— 这就是「每次打开都要登录」的真正原因。
    // 判断必须放在这里，在构造对话框之前做完。
    QJsonObject user;
    {
        QJsonObject st = Bridge::instance().status();
        const bool signedIn  = st.value("signedIn").toBool();
        const bool hasCookie = st.value("hasCookie").toBool();
        const bool netFailed = !st.value("ok").toBool() || st.contains("error");

        if (signedIn) {
            // 凭证有效，直接进主界面
            user = st;
            Bridge::instance().log("INFO",
                QStringLiteral("已登录：%1，跳过登录窗口")
                    .arg(st.value("uname").toString()));
        } else if (hasCookie && netFailed) {
            // 凭证还在，只是这次没验成（网络问题）。不打扰用户，让引擎自己重试。
            user = st;
            Bridge::instance().log("WARN",
                QStringLiteral("登录状态暂时无法验证（网络问题），先用本地凭证继续"));
        } else {
            // 本地没凭证，或凭证确实过期了 —— 这时候才需要用户登录
            LoginDialog dlg;
            if (dlg.exec() != QDialog::Accepted) {
                Bridge::instance().log("INFO", QStringLiteral("用户取消了登录，程序退出"));
                return 0;
            }
            user = dlg.userInfo();
        }
    }

    // ---- 主界面 ----
    MainWindow w;
    w.setUserInfo(user);
    w.show();

    // 按配置决定是否自动开跑
    QJsonObject cfg = Bridge::instance().config();
    if (cfg.value("autoStartRun").toBool(true)) {
        Bridge::instance().engineStart();
    }

    int ret = app.exec();
    Bridge::instance().engineStop();
    return ret;
}
