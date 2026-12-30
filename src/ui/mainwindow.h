#pragma once
#include "common.h"
#include "dialogs.h"
#include <QMainWindow>
#include <QSettings>
#include <QTimer>

class QActionGroup;
class QLabel;
class QMenu;
class QSlider;
class QStackedWidget;

namespace pp::ui {

class GanttChart;
class ResourceView;
class TaskModel;
class TaskTable;
class WbsView;

// Row of headline figures above the Work and Cost tables.
class Tiles : public QWidget {
    Q_OBJECT
public:
    struct Tile { QString title, value, detail; QColor accent; };
    explicit Tiles(QWidget *parent = nullptr);
    void setTiles(const QVector<Tile> &t);
protected:
    void paintEvent(QPaintEvent *) override;
private:
    QVector<Tile> m_tiles;
};

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    enum View { GanttPage, WbsPage, ResourcePage, WorkPage, CostPage };
    MainWindow();
    ~MainWindow() override;
    bool openFile(const QString &path);
    void openRequested(const QString &path); // from the desktop: asks before leaving a modified project
    void showView(int v);
    Document *document() { return &m_doc; }

protected:
    void closeEvent(QCloseEvent *e) override;
    void dragEnterEvent(QDragEnterEvent *e) override;
    void dropEvent(QDropEvent *e) override;

private:
    QAction *action(const QString &name, const QString &iconName, const QString &text, const QString &tip, const QKeySequence &key, const std::function<void()> &f);
    QAction *a(const char *name) const { return m_actions.value(QLatin1String(name)); }
    void createActions();
    void createDateFormatMenu();
    QWidget *createRibbon();
    QWidget *createViewBar();
    QWidget *createTablePage(TaskTable *table, Tiles *tiles);
    void hookTable(TaskTable *t);

    void updateState();
    void updateFigures();
    void showNotice(const QString &text, const QStringList &details);
    void showError(const QString &text);

    bool confirmDiscard();
    bool save();
    bool saveAs();
    void open();
    void addRecent(const QString &path);
    void fillRecent();
    void showLicenses();
    void showProjectStart();
    void exportCsv();
    void exportExcel();
    void importMsProject();
    bool importFile(const QString &path);
    void exportMsProject();
    QString exportName(const QString &suffix) const;
    void exportPdf();

    TaskTable *currentTable() const;
    QStringList selection() const; // task ids
    QString currentTask() const;
    void selectTask(const QString &id);
    void withSelection(const QString &text, const std::function<void(Project &, const QStringList &)> &f);
    void openTask(const QString &id, TaskDialog::Page page = TaskDialog::General);
    void insertTask(bool milestone);
    void deleteTasks();
    void linkTasks(bool link);
    void setProgress(int percent); // -1 = as planned
    bool isEditing() const;

    Document m_doc;
    std::unique_ptr<QSettings> m_settings;
    QHash<QString, QAction *> m_actions;
    TaskModel *m_model;
    TaskTable *m_ganttTable, *m_workTable, *m_costTable;
    GanttChart *m_chart;
    WbsView *m_wbs;
    ResourceView *m_resources;
    Tiles *m_workTiles, *m_costTiles;
    QStackedWidget *m_stack;
    QActionGroup *m_viewGroup;
    QMenu *m_recentMenu;
    QLabel *m_info, *m_baseline, *m_sync;
    QSlider *m_zoom;
    QTimer m_poll, m_autoSave;
    QDate m_day;
};

} // namespace pp::ui
