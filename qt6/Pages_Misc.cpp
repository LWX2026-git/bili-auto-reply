#include "Pages.h"
#include "Bridge.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QTextEdit>
#include <QLineEdit>
#include <QComboBox>
#include <QTableWidget>
#include <QHeaderView>
#include <QSplitter>
#include <QMessageBox>
#include <QJsonDocument>
#include <QFile>
#include <QProcess>
#include <QDir>
#include <QScrollBar>

// ---------------------------------------------------------------- 记忆页

MemoryPage::MemoryPage(QWidget* parent) : BasePage(parent) {
    buildUi();
    refresh();
}

void MemoryPage::buildUi() {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(22, 20, 22, 20);
    root->setSpacing(14);

    auto* head = new QHBoxLayout;
    auto* title = new QLabel(QStringLiteral("对话记忆"), this);
    title->setObjectName("SectionTitle");
    head->addWidget(title);
    head->addStretch();

    m_search = new QLineEdit(this);
    m_search->setPlaceholderText(QStringLiteral("搜昵称…"));
    m_search->setMaximumWidth(220);
    head->addWidget(m_search);

    auto* reloadBtn = new QPushButton(QStringLiteral("刷新"), this);
    head->addWidget(reloadBtn);
    root->addLayout(head);

    auto* hint = new QLabel(
        QStringLiteral("每个对话对象一份独立的 记忆.md，保存在 data\\memory\\ 下"), this);
    hint->setObjectName("CardHint");
    root->addWidget(hint);

    auto* split = new QSplitter(Qt::Horizontal, this);
    m_table = new QTableWidget(0, 3, split);
    m_table->setHorizontalHeaderLabels(
        {QStringLiteral("对象"), QStringLiteral("大小"), QStringLiteral("最后更新")});
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_table->verticalHeader()->setVisible(false);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setShowGrid(false);

    m_view = new QTextEdit(split);
    m_view->setReadOnly(true);
    m_view->setPlaceholderText(QStringLiteral("左边选一个人看他的记忆"));
    m_view->setStyleSheet("font-family:'Cascadia Mono','Consolas',monospace;font-size:12px;");

    split->addWidget(m_table);
    split->addWidget(m_view);
    split->setStretchFactor(0, 1);
    split->setStretchFactor(1, 2);
    root->addWidget(split, 1);

    connect(reloadBtn, &QPushButton::clicked, this, &MemoryPage::refresh);
    connect(m_search, &QLineEdit::textChanged, this, [this](const QString&) { refresh(); });
    connect(m_table, &QTableWidget::cellClicked, this, [this](int r, int) {
        auto* it = m_table->item(r, 0);
        if (it) onSelect(it->data(Qt::UserRole).toString());
    });
}

void MemoryPage::refresh() {
    m_items = Bridge::instance().memoryList();
    QString q = m_search ? m_search->text().trimmed() : QString();

    QJsonArray filtered;
    for (const auto& v : m_items) {
        QJsonObject o = v.toObject();
        QString key = o.value("key").toString();
        QString name = o.value("name").toString(key);
        if (!q.isEmpty() && !name.contains(q, Qt::CaseInsensitive)
            && !key.contains(q, Qt::CaseInsensitive)) continue;
        filtered.append(o);
    }

    m_table->setRowCount(filtered.size());
    for (int i = 0; i < filtered.size(); ++i) {
        QJsonObject o = filtered.at(i).toObject();
        QString key = o.value("key").toString();
        QString name = o.value("name").toString(key);
        // name 带 .md 后缀，显示时去掉更清爽
        if (name.endsWith(".md", Qt::CaseInsensitive)) name.chop(3);

        auto* c0 = new QTableWidgetItem(name);
        c0->setData(Qt::UserRole, key);
        m_table->setItem(i, 0, c0);

        qint64 sz = o.value("size").toVariant().toLongLong();
        m_table->setItem(i, 1, new QTableWidgetItem(
            QStringLiteral("%1 KB").arg(QString::number(sz / 1024.0, 'f', 1))));
        m_table->setItem(i, 2, new QTableWidgetItem(o.value("mtime").toString()));
    }
}

void MemoryPage::onSelect(const QString& key) {
    if (key.isEmpty()) return;
    QString text = Bridge::instance().memoryGet(key, 0);
    if (text.trimmed().isEmpty()) {
        m_view->setPlainText(QStringLiteral("（这份记忆是空的）"));
        return;
    }
    m_view->setPlainText(text);
}

// ---------------------------------------------------------------- 敏感词页

SensitivePage::SensitivePage(QWidget* parent) : BasePage(parent) {
    buildUi();
    refresh();
}

void SensitivePage::buildUi() {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(22, 20, 22, 20);
    root->setSpacing(14);

    auto* title = new QLabel(QStringLiteral("敏感词过滤"), this);
    title->setObjectName("SectionTitle");
    root->addWidget(title);

    auto* hint = new QLabel(
        QStringLiteral("回复里出现这些词会被自动删掉再发送，用来避免风控。"
                       "注意别加太泛的词（比如「余额」），否则正常聊天也会被删得断句。"), this);
    hint->setObjectName("CardHint");
    hint->setWordWrap(true);
    root->addWidget(hint);

    auto* addRow = new QHBoxLayout;
    m_input = new QLineEdit(this);
    m_input->setPlaceholderText(QStringLiteral("输入要新增的敏感词"));
    auto* addBtn = new QPushButton(QStringLiteral("添加"), this);
    addBtn->setObjectName("Primary");
    auto* delBtn = new QPushButton(QStringLiteral("删除选中"), this);
    delBtn->setObjectName("Danger");
    addRow->addWidget(m_input, 1);
    addRow->addWidget(addBtn);
    addRow->addWidget(delBtn);
    root->addLayout(addRow);

    m_table = new QTableWidget(0, 1, this);
    m_table->setHorizontalHeaderLabels({QStringLiteral("敏感词")});
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->verticalHeader()->setVisible(false);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setShowGrid(false);
    root->addWidget(m_table, 1);

    connect(addBtn, &QPushButton::clicked, this, [this]() {
        QString w = m_input->text().trimmed();
        if (w.isEmpty()) return;
        Bridge::instance().coreCall("sensitive.add", {w});
        m_input->clear();
        reload();
    });
    connect(m_input, &QLineEdit::returnPressed, addBtn, &QPushButton::click);
    connect(delBtn, &QPushButton::clicked, this, [this]() {
        auto sel = m_table->selectedItems();
        if (sel.isEmpty()) return;
        QString w = sel.first()->text();
        auto ret = QMessageBox::question(this, QStringLiteral("确认"),
            QStringLiteral("确定删除「%1」？").arg(w));
        if (ret != QMessageBox::Yes) return;
        Bridge::instance().coreCall("sensitive.remove", {w});
        reload();
    });
}

void SensitivePage::refresh() { reload(); }

void SensitivePage::reload() {
    QJsonArray arr = Bridge::instance().sensitiveList();
    m_table->setRowCount(arr.size());
    for (int i = 0; i < arr.size(); ++i) {
        m_table->setItem(i, 0, new QTableWidgetItem(arr.at(i).toString()));
    }
}

// ---------------------------------------------------------------- 日志页

LogPage::LogPage(QWidget* parent) : BasePage(parent) {
    buildUi();
    refresh();
}

void LogPage::buildUi() {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(22, 20, 22, 20);
    root->setSpacing(12);

    auto* head = new QHBoxLayout;
    auto* title = new QLabel(QStringLiteral("运行日志"), this);
    title->setObjectName("SectionTitle");
    head->addWidget(title);
    head->addStretch();

    m_files = new QComboBox(this);
    m_files->setMinimumWidth(160);
    head->addWidget(m_files);

    auto* reloadBtn = new QPushButton(QStringLiteral("刷新"), this);
    head->addWidget(reloadBtn);
    auto* openDir = new QPushButton(QStringLiteral("打开日志目录"), this);
    head->addWidget(openDir);
    root->addLayout(head);

    auto* hint = new QLabel(QStringLiteral("日志保留 30 天，按天分文件"), this);
    hint->setObjectName("CardHint");
    root->addWidget(hint);

    m_view = new QTextEdit(this);
    m_view->setReadOnly(true);
    m_view->setStyleSheet(
        "font-family:'Cascadia Mono','Consolas',monospace;font-size:12px;"
        "background:rgba(8,13,20,0.94);");
    root->addWidget(m_view, 1);

    connect(reloadBtn, &QPushButton::clicked, this, &LogPage::refresh);
    connect(openDir, &QPushButton::clicked, this, []() {
        QString dir = Bridge::instance().dataDir() + "/logs";
        QProcess::startDetached("explorer.exe", {QDir::toNativeSeparators(dir)});
    });
}

void LogPage::refresh() {
    QJsonArray lines = Bridge::instance().logTail(2000);
    QStringList out;
    out.reserve(lines.size());
    for (const auto& v : lines) out << v.toString();
    m_view->setPlainText(out.join('\n'));

    // 滚到底
    auto sb = m_view->verticalScrollBar();
    sb->setValue(sb->maximum());
}
