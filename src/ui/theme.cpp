#include "theme.h"
#include <QApplication>
#include <QPalette>
#include <QStyleFactory>

namespace pp::ui {

static const char *kStyle = R"(
QTabWidget#ribbon { background: #ffffff; }
QTabWidget#ribbon::pane { border: 0; border-top: 1px solid #dbe2ea; border-bottom: 1px solid #c9d3de; }
QTabWidget#ribbon QWidget#ribbonPage { background: #f5f8fb; }
QTabWidget#ribbon > QTabBar { background: #ffffff; }
QTabWidget#ribbon > QTabBar::tab { background: transparent; color: #44566a; padding: 6px 14px 4px 14px; border: 0; border-bottom: 3px solid transparent; }
QTabWidget#ribbon > QTabBar::tab:selected { color: #1f64c8; border-bottom-color: #1f64c8; }
QTabWidget#ribbon > QTabBar::tab:hover:!selected { color: #1f64c8; border-bottom-color: #c3d8f5; }
QToolButton#fileButton { background: #1f64c8; color: white; border: 0; border-radius: 4px; margin: 3px 8px 3px 6px; padding: 4px 20px; font-weight: bold; }
QToolButton#fileButton:hover { background: #174c9a; }
QToolButton#fileButton::menu-indicator { image: none; }
QWidget#quickBar { background: #ffffff; }
QFrame#groupLine { background: #d3dce6; border: 0; margin: 10px 0; }
QWidget#viewBar { background: #16304f; }
QWidget#viewBar QToolButton { color: #d5e0ec; border: 0; border-radius: 6px; }
QWidget#viewBar QToolButton:hover { background: #21446c; }
QWidget#viewBar QToolButton:checked { background: #2f5f97; color: white; }
QToolButton:checked { background: #d3e3f8; border: 1px solid #9dbfe9; border-radius: 3px; }
QHeaderView::section { background: #f7f7f7; color: #333; border: 0; border-right: 1px solid #dcdcdc; border-bottom: 1px solid #c2c2c2; padding: 2px 4px; }
QTreeView { selection-background-color: #d9e7fa; selection-color: #191919; }
QTableView { gridline-color: #e7e7e7; selection-background-color: #d9e7fa; selection-color: #191919; }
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
    pal.setColor(QPalette::Highlight, QColor("#1f64c8"));
    pal.setColor(QPalette::HighlightedText, Qt::white);
    for (QPalette::ColorRole r : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) pal.setColor(QPalette::Disabled, r, QColor("#a0a0a0"));
    app.setPalette(pal);
    app.setStyleSheet(kStyle);
}

} // namespace pp::ui
