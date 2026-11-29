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
#include <QScrollArea>
#include <QJsonDocument>
#include <QMessageBox>

// ---------------------------------------------------------------- 设置页

SettingsPage::SettingsPage(QWidget* parent) : BasePage(parent) {
    buildUi();
    refresh();
}

void SettingsPage::buildUi() {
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

    // ---- 轮询与频率 ----
    QVBoxLayout* pollBody = nullptr;
    auto* pollCard = makeCard(QStringLiteral("轮询与频率"),
                              QStringLiteral("控制多久看一次消息、发多快"), &pollBody);
    m_pollInterval = new QSpinBox; m_pollInterval->setRange(10, 3600); m_pollInterval->setSuffix(" 秒");
    m_replyGap = new QSpinBox;     m_replyGap->setRange(1, 120);       m_replyGap->setSuffix(" 秒");
    m_maxPerHour = new QSpinBox;   m_maxPerHour->setRange(1, 500);     m_maxPerHour->setSuffix(" 条");
    pollBody->addWidget(makeRow(QStringLiteral("轮询间隔"), m_pollInterval, QStringLiteral("多久检查一次新消息")));
    pollBody->addWidget(makeRow(QStringLiteral("回复间隔"), m_replyGap, QStringLiteral("两条之间歇一会，太快容易被风控")));
    pollBody->addWidget(makeRow(QStringLiteral("每小时上限"), m_maxPerHour, QStringLiteral("超过就等到下一小时")));
    lay->addWidget(pollCard);

    // ---- 重试 ----
    QVBoxLayout* retryBody = nullptr;
    auto* retryCard = makeCard(QStringLiteral("失败重试"), QString(), &retryBody);
    m_maxRetry = new QSpinBox;  m_maxRetry->setRange(0, 20);  m_maxRetry->setSuffix(" 次");
    m_retryDelay = new QSpinBox; m_retryDelay->setRange(1, 300); m_retryDelay->setSuffix(" 秒");
    retryBody->addWidget(makeRow(QStringLiteral("最多重试"), m_maxRetry, QStringLiteral("超过就放弃这条并记日志")));
    retryBody->addWidget(makeRow(QStringLiteral("重试间隔"), m_retryDelay));
    lay->addWidget(retryCard);

    // ---- 长度限制 ----
    QVBoxLayout* lenBody = nullptr;
    auto* lenCard = makeCard(QStringLiteral("长度限制"),
                             QStringLiteral("超长会被强制截断，B 站私信和评论上限不同"), &lenBody);
    m_dmMaxLen = new QSpinBox;      m_dmMaxLen->setRange(50, 2000);   m_dmMaxLen->setSuffix(" 字");
    m_commentMaxLen = new QSpinBox; m_commentMaxLen->setRange(50, 2000); m_commentMaxLen->setSuffix(" 字");
    m_minReplyLen = new QSpinBox;   m_minReplyLen->setRange(0, 500);  m_minReplyLen->setSuffix(" 字");
    m_minInputLen = new QSpinBox;   m_minInputLen->setRange(0, 500);  m_minInputLen->setSuffix(" 字");
    lenBody->addWidget(makeRow(QStringLiteral("私信最长"), m_dmMaxLen));
    lenBody->addWidget(makeRow(QStringLiteral("评论最长"), m_commentMaxLen));
    lenBody->addWidget(makeRow(QStringLiteral("回复最短"), m_minReplyLen, QStringLiteral("太短就重新生成")));
    lenBody->addWidget(makeRow(QStringLiteral("入站最短"), m_minInputLen, QStringLiteral("对方消息短于此值就跳过")));
    lay->addWidget(lenCard);

    // ---- AI ----
    QVBoxLayout* aiBody = nullptr;
    auto* aiCard = makeCard(QStringLiteral("AI 模型"),
                            QStringLiteral("填你自己的服务。密钥只存在本机 data\\config.json，不会上传"),
                            &aiBody);

    // 预设只负责「一键填好地址和模型名」，不绑定任何厂商。
    // 选「自定义」就全部手填，任何 OpenAI 兼容接口都能用。
    m_aiPreset = new QComboBox;
    m_aiPreset->addItem(QStringLiteral("自定义"), QString());
    m_aiPreset->addItem(QStringLiteral("DeepSeek"),
                        QStringLiteral("https://api.deepseek.com/chat/completions"));
    m_aiPreset->addItem(QStringLiteral("智谱 GLM"),
                        QStringLiteral("https://open.bigmodel.cn/api/paas/v4/chat/completions"));
    m_aiPreset->addItem(QStringLiteral("OpenAI"),
                        QStringLiteral("https://api.openai.com/v1/chat/completions"));
    m_aiPreset->addItem(QStringLiteral("月之暗面 Kimi"),
                        QStringLiteral("https://api.moonshot.cn/v1/chat/completions"));
    m_aiPreset->addItem(QStringLiteral("硅基流动"),
                        QStringLiteral("https://api.siliconflow.cn/v1/chat/completions"));

    m_aiModel = new QComboBox;
    m_aiModel->setEditable(true);
    m_aiModel->setInsertPolicy(QComboBox::NoInsert);
    m_aiModel->lineEdit()->setPlaceholderText(QStringLiteral("模型名，如 deepseek-chat / glm-4-flash"));

    m_apiKey = new QLineEdit;
    m_apiKey->setEchoMode(QLineEdit::Password);
    m_apiKey->setPlaceholderText(QStringLiteral("你的 API Key"));

    m_baseUrl = new QLineEdit;
    m_baseUrl->setPlaceholderText(QStringLiteral("https://…/chat/completions"));

    m_temperature = new QDoubleSpinBox; m_temperature->setRange(0.0, 2.0); m_temperature->setSingleStep(0.05);
    m_aiMaxTokens = new QSpinBox; m_aiMaxTokens->setRange(64, 8192);
    m_memoryTurns = new QSpinBox; m_memoryTurns->setRange(0, 50); m_memoryTurns->setSuffix(" 轮");

    aiBody->addWidget(makeRow(QStringLiteral("服务商"), m_aiPreset,
                              QStringLiteral("选中后自动填好地址，模型名可再改")));
    aiBody->addWidget(makeRow(QStringLiteral("接口地址"), m_baseUrl,
                              QStringLiteral("任何 OpenAI 兼容的 /chat/completions 都行")));
    aiBody->addWidget(makeRow(QStringLiteral("模型"), m_aiModel));
    aiBody->addWidget(makeRow(QStringLiteral("API Key"), m_apiKey));
    aiBody->addWidget(makeRow(QStringLiteral("温度"), m_temperature, QStringLiteral("越高越发散，0.85 比较自然")));
    aiBody->addWidget(makeRow(QStringLiteral("最大 token"), m_aiMaxTokens));
    aiBody->addWidget(makeRow(QStringLiteral("记忆轮数"), m_memoryTurns, QStringLiteral("每次喂多少轮历史")));

    // 切换服务商：填地址 + 换一份候选模型名，Key 不动（用户自己填）
    connect(m_aiPreset, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int idx) {
        const QString url = m_aiPreset->itemData(idx).toString();
        if (url.isEmpty()) return;   // 自定义，什么都不动
        m_baseUrl->setText(url);

        m_aiModel->clear();
        const QString name = m_aiPreset->itemText(idx);
        if (name == QStringLiteral("DeepSeek")) {
            m_aiModel->addItems({"deepseek-chat", "deepseek-reasoner"});
        } else if (name == QStringLiteral("智谱 GLM")) {
            m_aiModel->addItems({"glm-4-flash", "glm-4-air", "glm-4-plus", "glm-4"});
        } else if (name == QStringLiteral("OpenAI")) {
            m_aiModel->addItems({"gpt-4o-mini", "gpt-4o", "gpt-4.1-mini"});
        } else if (name == QStringLiteral("月之暗面 Kimi")) {
            m_aiModel->addItems({"moonshot-v1-8k", "moonshot-v1-32k"});
        } else if (name == QStringLiteral("硅基流动")) {
            m_aiModel->addItems({"deepseek-ai/DeepSeek-V3", "Qwen/Qwen2.5-7B-Instruct"});
        }
        if (m_aiModel->count() > 0) m_aiModel->setCurrentIndex(0);
    });

    m_systemPrompt = new QTextEdit;
    m_systemPrompt->setMinimumHeight(160);
    m_systemPrompt->setPlaceholderText(QStringLiteral("系统提示词：定义鲸鱼娘的性格与说话方式"));
    auto* spLabel = new QLabel(QStringLiteral("系统提示词"), aiCard);
    aiBody->addWidget(spLabel);
    aiBody->addWidget(m_systemPrompt);
    lay->addWidget(aiCard);

    // ---- 开关 ----
    QVBoxLayout* swBody = nullptr;
    auto* swCard = makeCard(QStringLiteral("行为开关"), QString(), &swBody);
    m_memoryEnabled = new QCheckBox(QStringLiteral("启用逐人记忆（每个人一份 记忆.md）"));
    m_dryRun = new QCheckBox(QStringLiteral("试运行模式（只生成不发送）"));
    m_autoStartRun = new QCheckBox(QStringLiteral("程序启动后自动开始回复"));
    m_dailyReport = new QCheckBox(QStringLiteral("每天 23:30 自动发鲸鱼日报"));
    m_autoMaintenance = new QCheckBox(QStringLiteral("版本更新时自动发维护公告"));
    m_launchAtBoot = new QCheckBox(QStringLiteral("开机自启"));
    swBody->addWidget(m_memoryEnabled);
    swBody->addWidget(m_dryRun);
    swBody->addWidget(m_autoStartRun);
    swBody->addWidget(m_dailyReport);
    swBody->addWidget(m_autoMaintenance);
    swBody->addWidget(m_launchAtBoot);
    lay->addWidget(swCard);

    // ---- 保存 ----
    auto* saveRow = new QHBoxLayout;
    saveRow->addStretch();
    auto* resetBtn = new QPushButton(QStringLiteral("恢复默认"));
    auto* saveBtn = new QPushButton(QStringLiteral("保存设置"));
    saveBtn->setObjectName("Primary");
    saveRow->addWidget(resetBtn);
    saveRow->addWidget(saveBtn);
    lay->addLayout(saveRow);
    lay->addStretch();

    connect(saveBtn, &QPushButton::clicked, this, &SettingsPage::save);
    connect(resetBtn, &QPushButton::clicked, this, [this]() {
        auto ret = QMessageBox::question(this, QStringLiteral("确认"),
            QStringLiteral("恢复默认设置会覆盖当前所有配置，确定吗？"));
        if (ret != QMessageBox::Yes) return;
        Bridge::instance().coreCall("config.reset");
        refresh();
        emit toast(QStringLiteral("已恢复默认"), false);
    });
    connect(m_launchAtBoot, &QCheckBox::toggled, this, [](bool on) {
        Bridge::instance().coreCall("autostart.set", {on ? 1 : 0});
    });
}

void SettingsPage::refresh() {
    loadFrom(Bridge::instance().config());
}

void SettingsPage::loadFrom(const QJsonObject& c) {
    auto I = [&](const char* k, int def) { return c.value(k).toInt(def); };
    auto D = [&](const char* k, double def) { return c.value(k).toDouble(def); };
    auto B = [&](const char* k, bool def) { return c.value(k).toBool(def); };
    auto S = [&](const char* k, const QString& def) { return c.value(k).toString(def); };

    m_pollInterval->setValue(I("pollInterval", 60));
    m_replyGap->setValue(I("replyGap", 6));
    m_maxPerHour->setValue(I("maxPerHour", 50));
    m_maxRetry->setValue(I("maxRetry", 3));
    m_retryDelay->setValue(I("retryDelay", 8));
    m_dmMaxLen->setValue(I("dmMaxLen", 450));
    m_commentMaxLen->setValue(I("commentMaxLen", 480));
    m_minReplyLen->setValue(I("minReplyLen", 0));
    m_minInputLen->setValue(I("minInputLen", 1));
    m_memoryTurns->setValue(I("memoryTurns", 8));
    m_aiMaxTokens->setValue(I("aiMaxTokens", 400));
    m_temperature->setValue(D("aiTemperature", 0.85));

    // 回填 AI 配置。先填地址和模型，再反查预设，避免信号把用户已存的值冲掉。
    m_apiKey->setText(S("aiApiKey", ""));
    const QString savedUrl = S("aiBaseUrl", "");
    const QString savedModel = S("aiModel", "");
    m_baseUrl->setText(savedUrl);

    m_aiModel->blockSignals(true);
    m_aiModel->clear();
    m_aiModel->setEditText(savedModel);
    m_aiModel->blockSignals(false);

    // 按地址反查属于哪个预设，纯粹为了界面显示对得上
    {
        int hit = 0;   // 0 = 自定义
        for (int i = 1; i < m_aiPreset->count(); ++i) {
            if (m_aiPreset->itemData(i).toString() == savedUrl) { hit = i; break; }
        }
        m_aiPreset->blockSignals(true);
        m_aiPreset->setCurrentIndex(hit);
        m_aiPreset->blockSignals(false);

        // 预设的候选模型名补进下拉，方便用户挑
        if (hit > 0) {
            const QString name = m_aiPreset->itemText(hit);
            QStringList cands;
            if (name == QStringLiteral("DeepSeek")) cands = {"deepseek-chat", "deepseek-reasoner"};
            else if (name == QStringLiteral("智谱 GLM")) cands = {"glm-4-flash", "glm-4-air", "glm-4-plus", "glm-4"};
            else if (name == QStringLiteral("OpenAI")) cands = {"gpt-4o-mini", "gpt-4o", "gpt-4.1-mini"};
            else if (name == QStringLiteral("月之暗面 Kimi")) cands = {"moonshot-v1-8k", "moonshot-v1-32k"};
            else if (name == QStringLiteral("硅基流动")) cands = {"deepseek-ai/DeepSeek-V3", "Qwen/Qwen2.5-7B-Instruct"};
            m_aiModel->blockSignals(true);
            m_aiModel->clear();
            m_aiModel->addItems(cands);
            m_aiModel->setEditText(savedModel);
            m_aiModel->blockSignals(false);
        }
    }

    m_systemPrompt->setPlainText(S("systemPrompt", ""));

    m_memoryEnabled->setChecked(B("memoryEnabled", true));
    m_dryRun->setChecked(B("dryRun", false));
    m_autoStartRun->setChecked(B("autoStartRun", true));
    m_dailyReport->setChecked(B("dailyReportEnabled", true));
    m_autoMaintenance->setChecked(B("autoMaintenanceAnnounce", true));

    QJsonObject as = Bridge::instance().coreCall("autostart.query");
    m_launchAtBoot->blockSignals(true);
    m_launchAtBoot->setChecked(as.value("enabled").toBool());
    m_launchAtBoot->blockSignals(false);
}

QJsonObject SettingsPage::collect() const {
    QJsonObject p;
    p["pollInterval"] = m_pollInterval->value();
    p["replyGap"] = m_replyGap->value();
    p["maxPerHour"] = m_maxPerHour->value();
    p["maxRetry"] = m_maxRetry->value();
    p["retryDelay"] = m_retryDelay->value();
    p["dmMaxLen"] = m_dmMaxLen->value();
    p["commentMaxLen"] = m_commentMaxLen->value();
    p["minReplyLen"] = m_minReplyLen->value();
    p["minInputLen"] = m_minInputLen->value();
    p["memoryTurns"] = m_memoryTurns->value();
    p["aiMaxTokens"] = m_aiMaxTokens->value();
    p["aiTemperature"] = m_temperature->value();
    p["aiModel"] = m_aiModel->currentText().trimmed();
    p["aiApiKey"] = m_apiKey->text().trimmed();
    p["aiBaseUrl"] = m_baseUrl->text().trimmed();
    p["aiProvider"] = m_aiPreset->currentText();
    p["systemPrompt"] = m_systemPrompt->toPlainText();
    p["memoryEnabled"] = m_memoryEnabled->isChecked();
    p["dryRun"] = m_dryRun->isChecked();
    p["autoStartRun"] = m_autoStartRun->isChecked();
    p["dailyReportEnabled"] = m_dailyReport->isChecked();
    p["autoMaintenanceAnnounce"] = m_autoMaintenance->isChecked();
    return p;
}

void SettingsPage::save() {
    QJsonObject p = collect();
    QJsonObject r = Bridge::instance().configSet(p);
    if (r.contains("error")) {
        emit toast(QStringLiteral("保存失败：") + r.value("error").toString(), true);
        return;
    }
    Bridge::instance().log("INFO", QStringLiteral("设置已保存"));
    emit toast(QStringLiteral("设置已保存"), false);
}
