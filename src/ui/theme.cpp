#include "theme.h"
#include <QApplication>
#include <QPalette>
#include <QStyleFactory>

namespace pp::ui {

static const char *kStyle = R"(
QTabWidget#ribbon::pane { border: 0; border-bottom: 1px solid #c8c8c8; }
QTabWidget#ribbon QWidget#ribbonPage { background: #f8f8f8; }
QTabWidget#ribbon > QTabBar { background: #31752f; }
QTabWidget#ribbon { background: #31752f; }
QTabWidget#ribbon > QTabBar::tab { background: #31752f; color: white; padding: 6px 16px; border: 0; }
QTabWidget#ribbon > QTabBar::tab:selected { background: #f8f8f8; color: #31752f; }
QTabWidget#ribbon > QTabBar::tab:hover:!selected { background: #255a24; }
QToolButton#fileButton { background: #255a24; color: white; border: 0; padding: 6px 20px; font-weight: bold; }
QToolButton#fileButton:hover { background: #1c451b; }
QToolButton#fileButton::menu-indicator { image: none; }
QWidget#quickBar { background: #e6f1e6; }
QLabel#groupCaption { color: #777; font-size: 10px; padding-bottom: 2px; }
QFrame#groupLine { background: #d8d8d8; border: 0; margin: 6px 0; }
QWidget#viewBar { background: #ececec; border-right: 1px solid #c8c8c8; }
QToolButton:checked { background: #cfe3cf; border: 1px solid #9cc39b; border-radius: 3px; }
QHeaderView::section { background: #f7f7f7; color: #333; border: 0; border-right: 1px solid #dcdcdc; border-bottom: 1px solid #c2c2c2; padding: 2px 4px; }
QTreeView { selection-background-color: #d9ead8; selection-color: #191919; }
QTableView { gridline-color: #e7e7e7; selection-background-color: #d9ead8; selection-color: #191919; }
QStatusBar QLabel { color: #555; padding: 0 8px; }
QSplitter::handle { background: #d0d0d0; }
)";

void applyTheme(QApplication &app)
{
    app.setStyle(QStyleFactory::create("Fusion"));
    // One look on every platform, like the charts which are drawn for a light background.
    QPalette pal;
    pal.setColor(QPalette::Window, QColor("#f3f3f3"));
    pal.setColor(QPalette::WindowText, QColor("#191919"));
    pal.setColor(QPalette::Base, Qt::white);
    pal.setColor(QPalette::AlternateBase, QColor("#f7f7f7"));
    pal.setColor(QPalette::Text, QColor("#191919"));
    pal.setColor(QPalette::Button, QColor("#f0f0f0"));
    pal.setColor(QPalette::ButtonText, QColor("#191919"));
    pal.setColor(QPalette::ToolTipBase, Qt::white);
    pal.setColor(QPalette::ToolTipText, QColor("#191919"));
    pal.setColor(QPalette::PlaceholderText, QColor("#9a9a9a"));
    pal.setColor(QPalette::Highlight, QColor("#31752f"));
    pal.setColor(QPalette::HighlightedText, Qt::white);
    for (QPalette::ColorRole r : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) pal.setColor(QPalette::Disabled, r, QColor("#a0a0a0"));
    app.setPalette(pal);
    app.setStyleSheet(kStyle);
}

} // namespace pp::ui
