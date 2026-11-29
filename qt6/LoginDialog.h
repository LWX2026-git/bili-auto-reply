#pragma once
// LoginDialog —— 扫码登录 / Cookie 粘贴，两条路都能进主界面。

#include <QDialog>
#include <QJsonObject>
#include <QPixmap>

class QLabel;
class QPushButton;
class QLineEdit;
class QTabWidget;
class QTimer;

class LoginDialog : public QDialog {
    Q_OBJECT
public:
    explicit LoginDialog(QWidget* parent = nullptr);
    ~LoginDialog() override;

    QJsonObject userInfo() const { return m_user; }

private slots:
    void onRefreshQr();
    void onPollQr();
    void onCookieLogin();
    void onSwitchTab(int idx);

private:
    void buildUi();
    void startPolling();
    void stopPolling();
    void setBusy(bool busy, const QString& hint = QString());
    void showError(const QString& msg);
    void showInfo(const QString& msg);
    void acceptLogin(const QJsonObject& info);

    QTabWidget* m_tabs = nullptr;

    // 扫码页
    QLabel*      m_qrImage = nullptr;
    QLabel*      m_qrHint = nullptr;
    QPushButton* m_qrRefresh = nullptr;
    QTimer*      m_pollTimer = nullptr;
    QString      m_qrKey;
    int          m_qrElapsed = 0;

    // Cookie 页
    QLineEdit*   m_cookieEdit = nullptr;
    QPushButton* m_cookieBtn = nullptr;

    QLabel*      m_msg = nullptr;
    QJsonObject  m_user;
};
