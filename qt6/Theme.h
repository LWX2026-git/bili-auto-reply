#pragma once
// Theme —— 加载 QSS 与全局外观

#include <QString>

class QApplication;

namespace Theme {

// 从 Qt 资源加载样式表；失败返回空字符串
QString loadStyleSheet();

// 应用全局主题（字体、QSS、调色板）
void apply(QApplication& app);

} // namespace Theme
