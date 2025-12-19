#pragma once

#include <QPalette>
#include <QString>

namespace ui {

enum class ThemeVariant { Dark, Light };

struct ThemeStyle {
    QString styleSheet;
    QPalette palette;
};

ThemeStyle themeStyle(ThemeVariant variant);

} // namespace ui

