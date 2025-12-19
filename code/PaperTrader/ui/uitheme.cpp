#include "uitheme.h"

#include <QColor>

namespace ui {
namespace {

QPalette makePalette(ThemeVariant variant)
{
    QPalette palette;
    if (variant == ThemeVariant::Light) {
        palette.setColor(QPalette::Window, QColor("#f5f6fa"));
        palette.setColor(QPalette::WindowText, QColor("#1b2332"));
        palette.setColor(QPalette::Base, QColor("#ffffff"));
        palette.setColor(QPalette::AlternateBase, QColor("#eef1f8"));
        palette.setColor(QPalette::Text, QColor("#1b2332"));
        palette.setColor(QPalette::Button, QColor("#eef1f8"));
        palette.setColor(QPalette::ButtonText, QColor("#1b2332"));
        palette.setColor(QPalette::Highlight, QColor("#2f6df7"));
        palette.setColor(QPalette::HighlightedText, QColor("#ffffff"));
        palette.setColor(QPalette::ToolTipBase, QColor("#ffffff"));
        palette.setColor(QPalette::ToolTipText, QColor("#1b2332"));
        return palette;
    }

    palette.setColor(QPalette::Window, QColor("#10131b"));
    palette.setColor(QPalette::WindowText, QColor("#e6ecf4"));
    palette.setColor(QPalette::Base, QColor("#0f1320"));
    palette.setColor(QPalette::AlternateBase, QColor("#161b2a"));
    palette.setColor(QPalette::Text, QColor("#e6ecf4"));
    palette.setColor(QPalette::Button, QColor("#1b2133"));
    palette.setColor(QPalette::ButtonText, QColor("#e6ecf4"));
    palette.setColor(QPalette::Highlight, QColor("#3366ff"));
    palette.setColor(QPalette::HighlightedText, QColor("#ffffff"));
    palette.setColor(QPalette::ToolTipBase, QColor("#0f1320"));
    palette.setColor(QPalette::ToolTipText, QColor("#e6ecf4"));
    return palette;
}

QString lightStyleSheet()
{
    return QStringLiteral(R"(
QWidget {
    color: #1b2332;
    background-color: #f5f6fa;
    font-family: "Inter", "Segoe UI", sans-serif;
    font-size: 13px;
}

QToolTip {
    background-color: #ffffff;
    color: #1b2332;
    border: 1px solid #dce1f0;
    border-radius: 8px;
    padding: 6px 8px;
}

QFrame#toolbar {
    background-color: #ffffff;
    border-radius: 10px;
    border: 1px solid #dce1f0;
}

QFrame#watchlistPanel,
QFrame#orderPanel,
QFrame#portfolioPanel {
    background-color: #ffffff;
    border-radius: 10px;
    border: 1px solid #d4d9e5;
}

QSplitter::handle {
    background-color: #e3e7f3;
}
QSplitter::handle:hover {
    background-color: #d7dbe8;
}

QLineEdit,
QComboBox,
QDateEdit,
QSpinBox,
QDoubleSpinBox {
    background-color: #eef1f8;
    border: 1px solid #c7cedd;
    border-radius: 6px;
    padding: 5px 8px;
    color: #1b2332;
}
QLineEdit:focus,
QComboBox:focus,
QDateEdit:focus,
QSpinBox:focus,
QDoubleSpinBox:focus {
    border: 1px solid #2f6df7;
}
QLineEdit:disabled,
QComboBox:disabled,
QDateEdit:disabled,
QSpinBox:disabled,
QDoubleSpinBox:disabled {
    color: #7a859f;
    background-color: #f3f5fb;
}

QPushButton {
    background-color: #eef1f8;
    border: 1px solid #c7cedd;
    border-radius: 6px;
    padding: 6px 14px;
}
QPushButton:hover {
    background-color: #e2e7f5;
}
QPushButton:pressed {
    background-color: #d9def0;
}
QPushButton:disabled {
    color: #8a93a8;
    background-color: #f3f5fb;
    border-color: #d7dbe8;
}

QPushButton[accent="buy"] {
    background-color: #2f6df7;
    border: 1px solid #2f6df7;
    color: #ffffff;
    font-weight: 600;
}
QPushButton[accent="buy"]:hover { background-color: #3a77ff; }
QPushButton[accent="buy"]:pressed { background-color: #275be0; }

QPushButton[accent="sell"] {
    background-color: #e04646;
    border: 1px solid #e04646;
    color: #ffffff;
    font-weight: 600;
}
QPushButton[accent="sell"]:hover { background-color: #e85a5a; }
QPushButton[accent="sell"]:pressed { background-color: #cf3c3c; }

QPushButton[accent="neutral"] {
    background-color: #eef1f8;
    color: #1b2332;
}

QPushButton#modeSegment {
    background-color: transparent;
    border: 1px solid #c7cedd;
    padding: 6px 12px;
    font-weight: 600;
}
QPushButton#modeSegment[segment="left"] {
    border-top-left-radius: 8px;
    border-bottom-left-radius: 8px;
    border-top-right-radius: 0px;
    border-bottom-right-radius: 0px;
    border-right: none;
}
QPushButton#modeSegment[segment="right"] {
    border-top-right-radius: 8px;
    border-bottom-right-radius: 8px;
    border-top-left-radius: 0px;
    border-bottom-left-radius: 0px;
    border-left: none;
}
QPushButton#modeSegment:checked {
    background-color: #2f6df7;
    border-color: #2f6df7;
    color: #ffffff;
}

QToolButton#panelToggle {
    min-width: 44px;
    min-height: 44px;
    border-radius: 14px;
    border: 1px solid #c7cedd;
    background-color: #ffffff;
    color: #4a556f;
    font-weight: 600;
}
QToolButton#panelToggle[active="true"] {
    background-color: #eef1f8;
    color: #1b2332;
}
QToolButton#panelToggle:hover { background-color: #f3f5fb; }

QToolButton#themeToggle {
    border: 1px solid #c7cedd;
    border-radius: 12px;
    background-color: #ffffff;
    padding: 4px 10px;
}
QToolButton#themeToggle:hover { background-color: #f3f5fb; }

QListWidget,
QTableWidget {
    background-color: #ffffff;
    border: 1px solid #d4d9e5;
    border-radius: 8px;
    color: #1b2332;
    gridline-color: transparent;
    selection-background-color: #e9f1ff;
    selection-color: #1b2332;
    alternate-background-color: #f6f8fe;
}
QListWidget::item,
QTableWidget::item {
    padding: 6px 8px;
}
QListWidget::item:selected,
QTableWidget::item:selected {
    background-color: #e9f1ff;
}

QHeaderView::section {
    background-color: #eef1f8;
    border: none;
    color: #4a556f;
    padding: 6px 8px;
    font-weight: 600;
}

QLabel#sectionTitle {
    font-weight: 600;
    font-size: 14px;
    color: #4a556f;
}
QLabel#metricValue {
    font-size: 18px;
    font-weight: 600;
    color: #1b2332;
}

QLabel[pnl="pos"] { color: #0b8a55; }
QLabel[pnl="neg"] { color: #b42318; }

QLabel#statusLabel {
    border-radius: 10px;
    padding: 4px 10px;
    border: 1px solid #d7dbe8;
    background-color: #eef1f8;
    color: #4a556f;
    font-weight: 600;
}
QLabel#statusLabel[tone="success"] { background-color: #e7f8ef; border-color: #a9e5c2; color: #0b8a55; }
QLabel#statusLabel[tone="info"]    { background-color: #e9f1ff; border-color: #b8d1ff; color: #1e4dd8; }
QLabel#statusLabel[tone="warning"] { background-color: #fff7e6; border-color: #f5d28a; color: #a66a00; }
QLabel#statusLabel[tone="error"]   { background-color: #fde8ea; border-color: #f2b0b7; color: #b42318; }

QScrollBar:vertical {
    background: transparent;
    width: 10px;
    margin: 2px;
}
QScrollBar::handle:vertical {
    background: #c7cedd;
    border-radius: 5px;
    min-height: 20px;
}
QScrollBar::handle:vertical:hover { background: #b8c0d3; }
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }
QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }
)");
}

QString darkStyleSheet()
{
    return QStringLiteral(R"(
QWidget {
    color: #e6ecf4;
    background-color: #10131b;
    font-family: "Inter", "Segoe UI", sans-serif;
    font-size: 13px;
}

QToolTip {
    background-color: #0f1320;
    color: #e6ecf4;
    border: 1px solid rgba(70, 80, 110, 0.7);
    border-radius: 8px;
    padding: 6px 8px;
}

QFrame#toolbar {
    background-color: #191e2b;
    border-radius: 10px;
    border: 1px solid rgba(70, 80, 110, 0.6);
}

QFrame#watchlistPanel,
QFrame#orderPanel,
QFrame#portfolioPanel {
    background-color: #161b2a;
    border-radius: 10px;
    border: 1px solid rgba(70, 80, 110, 0.6);
}

QSplitter::handle {
    background-color: rgba(255, 255, 255, 0.06);
}
QSplitter::handle:hover {
    background-color: rgba(255, 255, 255, 0.10);
}

QLineEdit,
QComboBox,
QDateEdit,
QSpinBox,
QDoubleSpinBox {
    background-color: #0f1320;
    border: 1px solid #2f3850;
    border-radius: 6px;
    padding: 5px 8px;
    color: #e6ecf4;
}
QLineEdit:focus,
QComboBox:focus,
QDateEdit:focus,
QSpinBox:focus,
QDoubleSpinBox:focus {
    border: 1px solid #3366ff;
}
QLineEdit:disabled,
QComboBox:disabled,
QDateEdit:disabled,
QSpinBox:disabled,
QDoubleSpinBox:disabled {
    color: #7b85a6;
    background-color: #0d111c;
}

QPushButton {
    background-color: #1b2133;
    border: 1px solid #2f3850;
    border-radius: 6px;
    padding: 6px 14px;
    color: #d7dbea;
}
QPushButton:hover {
    background-color: #242c43;
}
QPushButton:pressed {
    background-color: #2a3350;
}
QPushButton:disabled {
    color: #7b85a6;
    background-color: #141a2a;
    border-color: #25304b;
}

QPushButton[accent="buy"] {
    background-color: #3366ff;
    border: 1px solid #3366ff;
    color: #ffffff;
    font-weight: 600;
}
QPushButton[accent="buy"]:hover { background-color: #3f74ff; }
QPushButton[accent="buy"]:pressed { background-color: #2a57df; }

QPushButton[accent="sell"] {
    background-color: #ef5361;
    border: 1px solid #ef5361;
    color: #ffffff;
    font-weight: 600;
}
QPushButton[accent="sell"]:hover { background-color: #f16d78; }
QPushButton[accent="sell"]:pressed { background-color: #d94855; }

QPushButton[accent="neutral"] {
    background-color: #2a3145;
    color: #d7dbea;
}
QPushButton[accent="neutral"]:hover { background-color: #343c56; }

QPushButton#modeSegment {
    background-color: transparent;
    border: 1px solid rgba(70, 80, 110, 0.7);
    padding: 6px 12px;
    font-weight: 600;
    color: #aeb6d9;
}
QPushButton#modeSegment[segment="left"] {
    border-top-left-radius: 8px;
    border-bottom-left-radius: 8px;
    border-top-right-radius: 0px;
    border-bottom-right-radius: 0px;
    border-right: none;
}
QPushButton#modeSegment[segment="right"] {
    border-top-right-radius: 8px;
    border-bottom-right-radius: 8px;
    border-top-left-radius: 0px;
    border-bottom-left-radius: 0px;
    border-left: none;
}
QPushButton#modeSegment:checked {
    background-color: #1f2640;
    color: #eef2ff;
    border-color: rgba(70, 80, 110, 0.8);
}

QToolButton#panelToggle {
    min-width: 44px;
    min-height: 44px;
    border-radius: 14px;
    border: 1px solid rgba(70, 80, 110, 0.7);
    background-color: #121622;
    color: #aeb6d9;
    font-weight: 600;
}
QToolButton#panelToggle[active="true"] {
    background-color: #1f2640;
    color: #eef2ff;
}
QToolButton#panelToggle:hover { background-color: #283051; }

QToolButton#themeToggle {
    border: 1px solid rgba(70, 80, 110, 0.7);
    border-radius: 12px;
    background-color: #121622;
    padding: 4px 10px;
    color: #e6ecf4;
}
QToolButton#themeToggle:hover { background-color: #1f2640; }

QListWidget,
QTableWidget {
    background-color: #0f1320;
    border: 1px solid #2f3850;
    border-radius: 8px;
    color: #e6ecf4;
    gridline-color: transparent;
    selection-background-color: #1f2640;
    selection-color: #eef2ff;
    alternate-background-color: #121622;
}
QListWidget::item,
QTableWidget::item {
    padding: 6px 8px;
}
QListWidget::item:selected,
QTableWidget::item:selected {
    background-color: #1f2640;
}

QHeaderView::section {
    background-color: #1b2133;
    border: none;
    color: #aeb6d9;
    padding: 6px 8px;
    font-weight: 600;
}

QLabel#sectionTitle {
    font-weight: 600;
    font-size: 14px;
    color: #aeb6d9;
}
QLabel#metricValue {
    font-size: 18px;
    font-weight: 600;
    color: #e6ecf4;
}

QLabel[pnl="pos"] { color: #12d980; }
QLabel[pnl="neg"] { color: #ff6476; }

QLabel#statusLabel {
    border-radius: 10px;
    padding: 4px 10px;
    border: 1px solid rgba(70, 80, 110, 0.7);
    background-color: #121622;
    color: #aeb6d9;
    font-weight: 600;
}
QLabel#statusLabel[tone="success"] { background-color: rgba(18, 217, 128, 0.12); border-color: rgba(18, 217, 128, 0.35); color: #12d980; }
QLabel#statusLabel[tone="info"]    { background-color: rgba(96, 165, 250, 0.12); border-color: rgba(96, 165, 250, 0.35); color: #60a5fa; }
QLabel#statusLabel[tone="warning"] { background-color: rgba(255, 196, 0, 0.12); border-color: rgba(255, 196, 0, 0.35); color: #ffc400; }
QLabel#statusLabel[tone="error"]   { background-color: rgba(239, 83, 97, 0.12); border-color: rgba(239, 83, 97, 0.35); color: #ff6476; }

QScrollBar:vertical {
    background: transparent;
    width: 10px;
    margin: 2px;
}
QScrollBar::handle:vertical {
    background: rgba(174, 182, 217, 0.35);
    border-radius: 5px;
    min-height: 20px;
}
QScrollBar::handle:vertical:hover { background: rgba(174, 182, 217, 0.55); }
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }
QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }
)");
}

} // namespace

ThemeStyle themeStyle(ThemeVariant variant)
{
    ThemeStyle style;
    style.palette = makePalette(variant);
    style.styleSheet = (variant == ThemeVariant::Light) ? lightStyleSheet() : darkStyleSheet();
    return style;
}

} // namespace ui

