#include "Theme.h"

#include <QApplication>
#include <QFile>
#include <QFont>
#include <QFontDatabase>
#include <QPalette>
#include <QColor>
#include <QDebug>

namespace Theme {

QString loadStyleSheet() {
    QFile f(":/res/theme.qss");
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        qWarning() << "theme.qss 打不开：" << f.errorString();
        return QString();
    }
    return QString::fromUtf8(f.readAll());
}

void apply(QApplication& app) {
    // 字体：优先微软雅黑 UI，中文渲染比默认的 Segoe UI 好看
    QFont font(QStringLiteral("Microsoft YaHei UI"));
    font.setPointSize(10);
    app.setFont(font);

    // Fusion 风格是所有平台里最听话的，QSS 在它上面表现最一致
    app.setStyle("Fusion");

    // 调色板兜底：万一 QSS 有没覆盖到的地方，也不会闪出白底
    QPalette pal;
    pal.setColor(QPalette::Window,          QColor("#0f1621"));
    pal.setColor(QPalette::WindowText,      QColor("#d8e3f0"));
    pal.setColor(QPalette::Base,            QColor("#0b121c"));
    pal.setColor(QPalette::AlternateBase,   QColor("#131e2b"));
    pal.setColor(QPalette::Text,            QColor("#d8e3f0"));
    pal.setColor(QPalette::Button,          QColor("#16202e"));
    pal.setColor(QPalette::ButtonText,      QColor("#d8e3f0"));
    pal.setColor(QPalette::Highlight,       QColor("#2b9fd4"));
    pal.setColor(QPalette::HighlightedText, QColor("#06131e"));
    pal.setColor(QPalette::ToolTipBase,     QColor("#16202e"));
    pal.setColor(QPalette::ToolTipText,     QColor("#d8e3f0"));
    pal.setColor(QPalette::PlaceholderText, QColor("#5c6f85"));
    app.setPalette(pal);

    QString qss = loadStyleSheet();
    if (!qss.isEmpty()) app.setStyleSheet(qss);
}

} // namespace Theme
