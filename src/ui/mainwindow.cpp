#include "mainwindow.h"
#include "ganttchart.h"
#include "core/mspdi.h"
#include "excelexport.h"
#include "resourceview.h"
#include "tasktable.h"
#include "wbsview.h"
#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QDialogButtonBox>
#include <QDir>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QSlider>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTabBar>
#include <QTabWidget>
#include <QTextStream>
#include <QToolButton>

namespace pp::ui {

// ---------------------------------------------------------------- tiles

Tiles::Tiles(QWidget *parent) : QWidget(parent) { setFixedHeight(84); }

void Tiles::setTiles(const QVector<Tile> &t)
{
    m_tiles = t;
    update();
}

void Tiles::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), col::page);
    p.setRenderHint(QPainter::Antialiasing);
    if (m_tiles.isEmpty()) return;
    const double gap = 8, w = qMin(230.0, (width() - gap * (m_tiles.size() + 1)) / m_tiles.size());
    double x = gap;
    for (const Tile &t : std::as_const(m_tiles)) {
        const QRectF r(x, gap, w, height() - 2 * gap);
        p.setPen(QColor("#dcdcdc"));
        p.setBrush(Qt::white);
        p.drawRoundedRect(r, 4, 4);
        p.fillRect(QRectF(r.left() + 1, r.top() + 4, 3, r.height() - 8), t.accent);
        const auto text = [&](double y, double h, int px, bool bold, const QColor &c, const QString &s) {
            QFont f = font();
            f.setPixelSize(px);
            f.setBold(bold);
            p.setFont(f);
            p.setPen(c);
            p.drawText(QRectF(r.left() + 12, r.top() + y, w - 18, h), Qt::AlignLeft | Qt::AlignVCenter, p.fontMetrics().elidedText(s, Qt::ElideRight, int(w - 18)));
        };
        text(5, 15, 11, false, col::inkSoft, t.title);
        text(20, 26, 19, true, col::ink, t.value);
        text(47, 15, 11, false, col::inkSoft, t.detail);
        x += w + gap;
    }
}

// ---------------------------------------------------------------- window

// Portable: settings live next to the executable when possible.
static std::unique_ptr<QSettings> openSettings()
{
    QString dir = QCoreApplication::applicationDirPath();
#ifdef Q_OS_MACOS
    // Next to the application, never inside: that would break its signature. "Applications" is no place for settings.
    if (dir.endsWith(QLatin1String(".app/Contents/MacOS"))) dir = QDir::cleanPath(dir + "/../../..");
    if (dir.endsWith(QLatin1String("/Applications"))) dir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
#endif
    if (!QFileInfo(dir).isWritable()) dir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    QDir().mkpath(dir);
    return std::make_unique<QSettings>(dir + "/ProjectPortable.ini", QSettings::IniFormat);
}

MainWindow::MainWindow() : m_settings(openSettings()), m_day(QDate::currentDate())
{
    setWindowIcon(icon("app"));
    setAcceptDrops(true);
    resize(1360, 820);
    QString user = qEnvironmentVariable("USERNAME");
    if (user.isEmpty()) user = qEnvironmentVariable("USER");
    m_doc.setUser(user);
    m_doc.isBusy = [this] { return isEditing(); };

    using M = TaskModel;
    m_model = new TaskModel(&m_doc, this);
    connect(m_model, &TaskModel::error, this, &MainWindow::showError, Qt::QueuedConnection);

    m_ganttTable = new TaskTable(m_model, {{M::Number, 34}, {M::Indicator, 40}, {M::Wbs, 50}, {M::Name, 230}, {M::Duration, 72}, {M::Start, 116}, {M::Finish, 116},
                                           {M::Predecessors, 90}, {M::Resources, 130}, {M::Percent, 100}, {M::StatusCol, 134}, {M::Slack, 72}, {M::Deadline, 116},
                                           {M::BaselineStart, 116}, {M::BaselineFinish, 116}, {M::FinishVariance, 80}});
    m_chart = new GanttChart(m_ganttTable);
    m_wbs = new WbsView(&m_doc);
    m_resources = new ResourceView(&m_doc);
    m_workTable = new TaskTable(m_model, {{M::Number, 34}, {M::Name, 230}, {M::StatusCol, 134}, {M::Percent, 100}, {M::Expected, 78},
                                          {M::PlannedDuration, 96}, {M::ActualDuration, 100}, {M::PlannedWork, 100}, {M::ActualWork, 100}, {M::RemainingWork, 112}, {M::WorkVariance, 104}, {M::BaselineWork, 100},
                                          {M::Start, 116}, {M::Finish, 116}, {M::ActualStart, 116}, {M::ActualFinish, 116}, {M::Resources, 150}});
    m_costTable = new TaskTable(m_model, {{M::Number, 34}, {M::Name, 230}, {M::FixedCost, 90}, {M::Cost, 100}, {M::BaselineCost, 100}, {M::ActualCost, 100}, {M::RemainingCost, 100},
                                          {M::CostVariance, 100}, {M::Percent, 100}, {M::Pv, 95}, {M::Ev, 95}, {M::Cpi, 60}, {M::Spi, 60}, {M::Resources, 160}});
    m_workTiles = new Tiles;
    m_costTiles = new Tiles;

    auto *gantt = new QSplitter(Qt::Horizontal);
    gantt->addWidget(m_ganttTable);
    gantt->addWidget(m_chart);
    gantt->setHandleWidth(4);
    gantt->setSizes({640, 720});
    m_ganttTable->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    m_stack = new QStackedWidget;
    m_stack->addWidget(gantt);
    m_stack->addWidget(m_wbs);
    m_stack->addWidget(m_resources);
    m_stack->addWidget(createTablePage(m_workTable, m_workTiles));
    m_stack->addWidget(createTablePage(m_costTable, m_costTiles));

    createActions();
    auto *central = new QWidget;
    auto *v = new QVBoxLayout(central);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    v->addWidget(createRibbon());
    auto *h = new QHBoxLayout;
    h->setSpacing(0);
    h->addWidget(createViewBar());
    h->addWidget(m_stack, 1);
    v->addLayout(h, 1);
    setCentralWidget(central);

    m_info = new QLabel;
    m_sync = new QLabel;
    m_baseline = new QLabel;
    m_baseline->setToolTip(tr("The stored plan that tasks are compared with. Change it with Project → Set baseline."));
    m_zoom = new QSlider(Qt::Horizontal);
    m_zoom->setRange(0, 100);
    m_zoom->setFixedWidth(140);
    m_zoom->setToolTip(tr("Zoom (Ctrl + mouse wheel)"));
    statusBar()->addPermanentWidget(m_info);
    statusBar()->addPermanentWidget(m_baseline);
    statusBar()->addPermanentWidget(m_sync);
    statusBar()->addPermanentWidget(m_zoom);
    const auto toSlider = [this](double z) {
        const QSignalBlocker b(m_zoom);
        m_zoom->setValue(qRound(100 * std::log(z / 0.25) / std::log(320.0)));
    };
    connect(m_zoom, &QSlider::valueChanged, this, [this](int s) { m_chart->setZoom(0.25 * std::pow(320.0, s / 100.0)); });
    connect(m_chart, &GanttChart::zoomChanged, this, toSlider);
    toSlider(m_chart->zoom());

    hookTable(m_ganttTable);
    hookTable(m_workTable);
    hookTable(m_costTable);
    connect(m_chart, &GanttChart::openTask, this, [this](const QString &id) { openTask(id); });
    connect(m_chart, &GanttChart::message, this, &MainWindow::showError);
    connect(m_wbs, &WbsView::openTask, this, [this](const QString &id) { openTask(id); });
    connect(m_wbs, &WbsView::deleteTask, this, &MainWindow::deleteTasks);
    connect(m_resources, &ResourceView::openTask, this, [this](const QString &id) { openTask(id); });
    connect(m_resources, &ResourceView::openResource, this, [this](const QString &id) { ResourceDialog(&m_doc, id, this).exec(); });

    connect(&m_doc, &Document::changed, this, &MainWindow::updateFigures);
    connect(&m_doc, &Document::stateChanged, this, &MainWindow::updateState);
    connect(&m_doc, &Document::notice, this, &MainWindow::showNotice, Qt::QueuedConnection);

    m_poll.setInterval(3000);
    connect(&m_poll, &QTimer::timeout, this, [this] {
        if (m_day != QDate::currentDate() && !isEditing()) { // "today" moved on
            m_day = QDate::currentDate();
            m_doc.recalculate();
        }
        if (!isEditing()) m_doc.checkRemote();
    });
    m_poll.start();
    m_autoSave.setSingleShot(true);
    m_autoSave.setInterval(1500);
    connect(&m_autoSave, &QTimer::timeout, this, [this] {
        if (!a("autosave")->isChecked() || m_doc.path().isEmpty() || !m_doc.isModified()) return;
        if (isEditing()) return m_autoSave.start();
        QString err;
        if (!m_doc.save(&err)) statusBar()->showMessage(tr("Auto-save failed, trying again: %1").arg(err), 10000), m_autoSave.start(15000);
        else m_autoSave.setInterval(1500);
    });
    connect(&m_doc, &Document::changed, this, [this] { if (m_doc.isModified()) m_autoSave.start(1500); });

    if (m_settings->contains("geometry")) restoreGeometry(m_settings->value("geometry").toByteArray());
    a("autosave")->setChecked(m_settings->value("autosave", false).toBool());
    updateState();
    updateFigures();
}

MainWindow::~MainWindow()
{
    // Widgets use the document until the very end (an open editor commits when it loses focus): delete them first.
    m_doc.blockSignals(true);
    m_model->blockSignals(true);
    delete takeCentralWidget();
}

QWidget *MainWindow::createTablePage(TaskTable *table, Tiles *tiles)
{
    auto *w = new QWidget;
    auto *l = new QVBoxLayout(w);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(0);
    l->addWidget(tiles);
    l->addWidget(table, 1);
    return w;
}

void MainWindow::hookTable(TaskTable *t)
{
    connect(t, &TaskTable::openTask, this, [this, t](const QString &id) { openTask(id, t == m_workTable ? TaskDialog::WorkLogPage : TaskDialog::General); });
    t->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(t, &QWidget::customContextMenuRequested, this, [this, t](const QPoint &pos) {
        QMenu m;
        for (const char *n : {"info", "insert", "milestone", "delete", "", "indent", "outdent", "up", "down", "", "link", "unlink", "", "ontrack", "pct100"})
            if (*n) m.addAction(a(n));
            else m.addSeparator();
        m.exec(t->viewport()->mapToGlobal(pos));
    });
}

QAction *MainWindow::action(const QString &name, const QString &iconName, const QString &text, const QString &tip, const QKeySequence &key, const std::function<void()> &f)
{
    auto *x = new QAction(text, this);
    if (!iconName.isEmpty()) x->setIcon(icon(iconName));
    if (!key.isEmpty()) x->setShortcut(key);
    x->setToolTip((tip.isEmpty() ? text : tip) + (key.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(key.toString(QKeySequence::NativeText))));
    if (f) connect(x, &QAction::triggered, this, f);
    addAction(x);
    m_actions.insert(name, x);
    return x;
}

void MainWindow::createActions()
{
    using K = QKeySequence;
    action("new", "new", tr("New"), {}, K::New, [this] { if (confirmDiscard()) m_doc.newProject(); });
    action("open", "open", tr("Open…"), {}, K::Open, [this] { open(); });
    action("save", "save", tr("Save"), tr("Save and merge with the changes of other users"), K::Save, [this] { save(); });
    action("saveas", "save", tr("Save as…"), {}, K("Ctrl+Shift+S"), [this] { saveAs(); });
    action("pdf", "export", tr("Export Gantt to PDF…"), {}, K("Ctrl+P"), [this] { exportPdf(); });
    action("msimport", "msimport", tr("Import from Microsoft Project…"), tr("Open a project saved by Microsoft Project in XML format"), {}, [this] { importMsProject(); });
    action("msexport", "msexport", tr("Export to Microsoft Project…"), tr("Write an XML file that Microsoft Project can open"), {}, [this] { exportMsProject(); });
    action("excel", "excel", tr("Export to Excel…"), tr("Export tasks, resources, work log and project figures to an Excel workbook"), K("Ctrl+E"), [this] { exportExcel(); });
    action("csv", "export", tr("Export table to CSV…"), {}, {}, [this] { exportCsv(); });
    action("quit", "", tr("Exit"), {}, K::Quit, [this] { close(); });
    action("undo", "undo", tr("Undo"), {}, K::Undo, [this] { m_doc.undo(); });
    action("redo", "redo", tr("Redo"), {}, K::Redo, [this] { m_doc.redo(); });
    action("autosave", "sync", tr("Auto-save"), tr("Save every change immediately, so that other users of the shared file see it"), {}, {})->setCheckable(true);
    connect(a("autosave"), &QAction::toggled, this, [this](bool on) {
        m_settings->setValue("autosave", on);
        if (on && m_doc.isModified()) m_autoSave.start(100);
        updateState();
    });

    action("insert", "task-add", tr("Task"), tr("Insert a task above the current one"), K(Qt::Key_Insert), [this] { insertTask(false); });
    action("milestone", "milestone", tr("Milestone"), tr("Insert a task with zero duration"), {}, [this] { insertTask(true); });
    action("delete", "delete", tr("Delete"), tr("Delete the selected tasks"), K(Qt::Key_Delete), [this] { deleteTasks(); });
    action("indent", "indent", tr("Indent"), tr("Make subtask"), K("Alt+Shift+Right"), [this] { withSelection(tr("Indent"), [](Project &p, const QStringList &s) { outline::indent(p, s); }); });
    action("outdent", "outdent", tr("Outdent"), tr("Move up one outline level"), K("Alt+Shift+Left"), [this] { withSelection(tr("Outdent"), [](Project &p, const QStringList &s) { outline::outdent(p, s); }); });
    action("up", "up", tr("Move up"), {}, K("Alt+Shift+Up"), [this] { withSelection(tr("Move task"), [](Project &p, const QStringList &s) { outline::move(p, s, -1); }); });
    action("down", "down", tr("Move down"), {}, K("Alt+Shift+Down"), [this] { withSelection(tr("Move task"), [](Project &p, const QStringList &s) { outline::move(p, s, 1); }); });
    action("link", "link", tr("Link"), tr("Link the selected tasks one after the other"), K("Ctrl+F2"), [this] { linkTasks(true); });
    action("unlink", "unlink", tr("Unlink"), tr("Remove the links between the selected tasks, or all links of a single task"), K("Ctrl+Shift+F2"), [this] { linkTasks(false); });
    action("info", "info", tr("Information"), tr("Task information"), K("Shift+F2"), [this] {
        if (m_stack->currentIndex() == ResourcePage) {
            const QStringList r = m_resources->selectedIds();
            if (!r.isEmpty()) ResourceDialog(&m_doc, r.first(), this).exec();
        } else if (!currentTask().isEmpty()) openTask(currentTask());
    });
    for (int pct : {0, 25, 50, 75, 100})
        action(QStringLiteral("pct%1").arg(pct), QStringLiteral("pct%1").arg(pct), QStringLiteral("%1%").arg(pct), tr("Mark as %1% complete").arg(pct), {}, [this, pct] { setProgress(pct); });
    action("ontrack", "ontrack", tr("On track"), tr("Set the progress the plan expects at the status date"), {}, [this] { setProgress(-1); });
    action("manual", "manual", tr("Manual"), tr("Schedule manually: keep the dates whatever the predecessors do"), {}, [this] {
        const Schedule s = m_doc.schedule();
        withSelection(tr("Schedule manually"), [&](Project &p, const QStringList &ids) {
            for (int i = 0; i < p.tasks.size(); ++i)
                if (ids.contains(p.tasks[i].id) && !p.tasks[i].manual && !s.tasks[i].summary) {
                    p.tasks[i].manual = true;
                    p.tasks[i].manualStart = s.tasks[i].start;
                }
        });
    });
    action("auto", "auto", tr("Automatic"), tr("Schedule automatically and remove date constraints"), {}, [this] {
        withSelection(tr("Schedule automatically"), [&](Project &p, const QStringList &ids) {
            for (Task &t : p.tasks)
                if (ids.contains(t.id)) {
                    t.manual = false;
                    t.manualStart = kNoTime;
                    t.constraint = Constraint::ASAP;
                    t.constraintDate = {};
                }
        });
    });
    action("worklog", "work", tr("Log work"), tr("Enter the hours really spent"), {}, [this] { if (!currentTask().isEmpty()) openTask(currentTask(), TaskDialog::WorkLogPage); });
    action("assign", "assign", tr("Assign"), tr("Assign resources to the current task"), K("Alt+F10"), [this] { if (!currentTask().isEmpty()) openTask(currentTask(), TaskDialog::Resources); });
    action("resadd", "resource-add", tr("New resource"), {}, {}, [this] {
        Resource r;
        r.id = newId();
        r.name = tr("New resource");
        r.initials = "N";
        m_doc.edit(tr("New resource"), [&](Project &p) { p.resources.append(r); });
        showView(ResourcePage);
        m_resources->setCurrentId(r.id);
        ResourceDialog(&m_doc, r.id, this).exec();
    });
    action("resinfo", "resource", tr("Resource details"), tr("Rates, calendar and days off of the selected resource"), {}, [this] {
        const QStringList r = m_resources->selectedIds();
        if (m_stack->currentIndex() != ResourcePage || r.isEmpty()) {
            showView(ResourcePage);
            statusBar()->showMessage(tr("Select a resource first."), 5000);
        } else ResourceDialog(&m_doc, r.first(), this).exec();
    });
    action("resdel", "delete", tr("Delete resource"), {}, {}, [this] {
        if (m_stack->currentIndex() != ResourcePage) return showView(ResourcePage);
        const QStringList ids = m_resources->selectedIds();
        if (ids.isEmpty()) return;
        m_doc.edit(tr("Delete resource"), [&](Project &p) { p.resources.removeIf([&](const Resource &r) { return ids.contains(r.id); }); });
    });
    action("calendar", "calendar", tr("Working time"), tr("Calendars, holidays and days off"), {}, [this] { CalendarDialog(&m_doc, this).exec(); });
    action("project", "project", tr("Project information"), {}, {}, [this] { ProjectDialog(&m_doc, this).exec(); });
    action("baseline", "baseline", tr("Set baseline"), tr("Store the plan as approved, to see later which tasks fall behind it"), {}, [this] {
        if (m_doc.project().tasks.isEmpty()) return statusBar()->showMessage(tr("Add some tasks first."), 5000);
        if (BaselineDialog(&m_doc, selection(), this).exec() == QDialog::Accepted) statusBar()->showMessage(tr("Baseline saved."), 5000);
    });
    action("nobaseline", "delete", tr("Clear baseline"), tr("Forget the stored plan: tasks are no longer compared with it"), {}, [this] { m_doc.edit(tr("Clear baseline"), [](Project &p) { for (Task &t : p.tasks) t.baseline = {}; }); });

    m_viewGroup = new QActionGroup(this);
    const struct { const char *name, *icon; QString text; } views[] = {
        {"v0", "gantt", tr("Gantt chart")}, {"v1", "wbs", tr("WBS editor")}, {"v2", "resource", tr("Resources")}, {"v3", "work", tr("Work")}, {"v4", "cost", tr("Cost")}};
    for (int i = 0; i < 5; ++i) {
        QAction *x = action(views[i].name, views[i].icon, views[i].text, {}, K(QStringLiteral("Ctrl+%1").arg(i + 1)), [this, i] { showView(i); });
        x->setCheckable(true);
        m_viewGroup->addAction(x);
    }
    a("v0")->setChecked(true);
    const auto option = [this](const char *name, const char *ic, const QString &text, bool GanttOptions::*field) {
        QAction *x = action(name, ic, text, {}, {}, {});
        x->setCheckable(true);
        x->setChecked(true);
        connect(x, &QAction::toggled, this, [this, field](bool on) {
            GanttOptions o = m_chart->options();
            o.*field = on;
            m_chart->setOptions(o);
        });
    };
    option("ocrit", "critical", tr("Critical path"), &GanttOptions::critical);
    option("obase", "baseline", tr("Baseline"), &GanttOptions::baseline);
    option("olinks", "link", tr("Links"), &GanttOptions::links);
    option("onames", "resource", tr("Bar labels"), &GanttOptions::names);
    const auto zoom = [this](double f) {
        if (m_stack->currentIndex() == WbsPage) m_wbs->setZoom(m_wbs->zoom() * f);
        else m_chart->setZoom(m_chart->zoom() * f);
    };
    action("zoomin", "zoom-in", tr("Zoom in"), {}, K::ZoomIn, [zoom] { zoom(1.3); });
    action("zoomout", "zoom-out", tr("Zoom out"), {}, K::ZoomOut, [zoom] { zoom(1 / 1.3); });
    action("fit", "fit", tr("Entire project"), tr("Fit the whole project in the chart"), {}, [this] { showView(GanttPage); m_chart->zoomToFit(); });
    action("today", "today", tr("Go to today"), {}, {}, [this] { showView(GanttPage); m_chart->scrollToDate(m_doc.schedule().statusDate); });
    createDateFormatMenu();
    action("about", "app", tr("About"), {}, {}, [this] {
        QMessageBox b(QMessageBox::NoIcon, tr("About ProjectPortable"),
                      tr("<b>ProjectPortable %1</b><br>Portable project planning.<br><br>"
                         "Copyright (C) 2026 Carmix.<br>"
                         "Free software under the GNU Lesser General Public License version 3, without any warranty.<br><br>"
                         "Uses Qt %2, copyright (C) The Qt Company Ltd. and other contributors, under the same license.").arg(PP_VERSION, qVersion()),
                      QMessageBox::Close, this);
        b.setIconPixmap(icon("app").pixmap(48));
        const QAbstractButton *licenses = b.addButton(tr("Licenses…"), QMessageBox::ActionRole);
        b.exec();
        if (b.clickedButton() == licenses) showLicenses();
    });
}

void MainWindow::showLicenses()
{
    QDialog d(this);
    d.setObjectName("licenses");
    d.setWindowTitle(tr("Licenses"));
    d.resize(780, 560);
    auto *tabs = new QTabWidget(&d);
    const std::pair<QString, const char *> pages[] = {
        {tr("LGPL version 3"), "COPYING.LESSER"}, {tr("GPL version 3"), "COPYING"}, {tr("Third-party software"), "THIRD-PARTY-NOTICES.txt"}};
    for (const auto &[title, name] : pages) {
        auto *text = new QPlainTextEdit;
        text->setReadOnly(true);
        text->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        if (QFile f(QStringLiteral(":/licenses/") + QLatin1String(name)); f.open(QIODevice::ReadOnly)) text->setPlainText(QString::fromUtf8(f.readAll()));
        tabs->addTab(text, title);
    }
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &d);
    connect(buttons, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    auto *layout = new QVBoxLayout(&d);
    layout->addWidget(tabs);
    layout->addWidget(buttons);
    d.exec();
}

void MainWindow::createDateFormatMenu()
{
    const QString current = m_settings->value("dateFormat", "dd/MM/yyyy").toString();
    setDateFormat(current);
    auto *menu = new QMenu(this);
    auto *group = new QActionGroup(menu);
    const QDate sample = QDate::currentDate();
    for (const char *f : {"dd/MM/yyyy", "dd/MM/yy", "dd.MM.yyyy", "dd-MM-yyyy", "d MMM yyyy", "MM/dd/yyyy", "yyyy-MM-dd", ""}) {
        const QString format = QString::fromLatin1(f);
        const QString shown = QLocale().toString(sample, format.isEmpty() ? QLocale().dateFormat(QLocale::ShortFormat) : format);
        QAction *x = menu->addAction(format.isEmpty() ? tr("System format (%1)").arg(shown) : QStringLiteral("%1   (%2)").arg(format.toLower(), shown));
        x->setCheckable(true);
        x->setChecked(format == current);
        x->setData(format);
        group->addAction(x);
    }
    connect(group, &QActionGroup::triggered, this, [this](QAction *x) {
        m_settings->setValue("dateFormat", x->data());
        setDateFormat(x->data().toString());
        m_doc.recalculate(); // refreshes every view
    });
    action("dateformat", "calendar", tr("Date format"), tr("Choose how dates are shown on this computer"), {}, {})->setMenu(menu);
}

QWidget *MainWindow::createRibbon()
{
    auto *tabs = new QTabWidget;
    tabs->setObjectName("ribbon");
    tabs->setDocumentMode(true);
    tabs->setFixedHeight(112);
    tabs->tabBar()->setDrawBase(false);

    const auto page = [&](const QString &title, const QVector<std::pair<QString, QStringList>> &groups) {
        auto *w = new QWidget;
        w->setObjectName("ribbonPage");
        auto *h = new QHBoxLayout(w);
        h->setContentsMargins(4, 3, 4, 3);
        h->setSpacing(0);
        for (const auto &[name, items] : groups) {
            auto *g = new QWidget;
            auto *gv = new QVBoxLayout(g);
            gv->setContentsMargins(6, 0, 6, 0);
            gv->setSpacing(0);
            auto *row = new QHBoxLayout;
            row->setSpacing(2);
            QVBoxLayout *small = nullptr;
            QVector<QVBoxLayout *> columns;
            int inColumn = 0;
            for (QString n : items) {
                const bool isSmall = n.startsWith('.');
                if (isSmall) n.remove(0, 1);
                auto *b = new QToolButton;
                Q_ASSERT_X(m_actions.contains(n), "ribbon", qPrintable(n));
                b->setDefaultAction(m_actions.value(n));
                if (b->defaultAction()->menu()) b->setPopupMode(QToolButton::InstantPopup);
                b->setAutoRaise(true);
                b->setFocusPolicy(Qt::NoFocus);
                if (isSmall) {
                    b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
                    b->setIconSize({16, 16});
                    if (!small || inColumn == 3) {
                        small = new QVBoxLayout;
                        small->setSpacing(0);
                        row->addLayout(small);
                        inColumn = 0;
                    }
                    b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                    small->addWidget(b);
                    ++inColumn;
                    columns << small;
                } else {
                    small = nullptr;
                    b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
                    b->setIconSize({30, 30});
                    b->setMinimumWidth(54);
                    b->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
                    row->addWidget(b);
                }
            }
            columns.erase(std::unique(columns.begin(), columns.end()), columns.end());
            for (QVBoxLayout *c : std::as_const(columns)) c->addStretch();
            gv->addLayout(row, 1);
            g->setAccessibleName(name);
            h->addWidget(g);
            auto *sep = new QFrame;
            sep->setObjectName("groupLine");
            sep->setFixedWidth(1);
            h->addWidget(sep);
        }
        h->addStretch();
        tabs->addTab(w, title);
    };
    page(tr("Task"), {{tr("Insert"), {"insert", "milestone", "delete"}},
                      {tr("Outline"), {".indent", ".outdent", ".up", ".down"}},
                      {tr("Links"), {".link", ".unlink"}},
                      {tr("Progress"), {"pct0", "pct25", "pct50", "pct75", "pct100", "ontrack", "worklog"}},
                      {tr("Schedule"), {".manual", ".auto"}},
                      {tr("Properties"), {"info", "assign"}}});
    page(tr("Resource"), {{tr("Resources"), {"resadd", "resinfo", "resdel"}}, {tr("Assignments"), {"assign", "worklog"}}});
    page(tr("Project"), {{tr("Properties"), {"project", "calendar"}}, {tr("Baseline"), {"baseline", "nobaseline"}}, {tr("Shared file"), {"save", "autosave"}}, {tr("Microsoft Project"), {".msimport", ".msexport"}}, {tr("Export"), {"excel", "pdf", "csv"}}});
    page(tr("View"), {{tr("Views"), {"v0", "v1", "v2", "v3", "v4"}}, {tr("Zoom"), {".zoomin", ".zoomout", ".fit", "today"}}, {tr("Gantt chart"), {".ocrit", ".obase", ".olinks", ".onames"}}, {tr("Options"), {"dateformat"}}, {tr("Help"), {"about"}}});

    auto *file = new QToolButton;
    file->setObjectName("fileButton");
    file->setText(tr("File"));
    file->setPopupMode(QToolButton::InstantPopup);
    file->setFocusPolicy(Qt::NoFocus);
    auto *menu = new QMenu(file);
    menu->addAction(a("new"));
    menu->addAction(a("open"));
    m_recentMenu = menu->addMenu(tr("Recent projects"));
    connect(m_recentMenu, &QMenu::aboutToShow, this, &MainWindow::fillRecent);
    menu->addSeparator();
    menu->addAction(a("save"));
    menu->addAction(a("saveas"));
    menu->addSeparator();
    menu->addAction(a("msimport"));
    menu->addAction(a("msexport"));
    menu->addAction(a("excel"));
    menu->addAction(a("pdf"));
    menu->addAction(a("csv"));
    menu->addSeparator();
    menu->addAction(a("project"));
    menu->addAction(a("quit"));
    file->setMenu(menu);
    tabs->setCornerWidget(file, Qt::TopLeftCorner);

    auto *quick = new QWidget;
    quick->setObjectName("quickBar");
    quick->setAttribute(Qt::WA_StyledBackground);
    auto *q = new QHBoxLayout(quick);
    q->setContentsMargins(8, 1, 8, 1);
    q->setSpacing(2);
    for (const char *n : {"save", "undo", "redo"}) {
        auto *b = new QToolButton;
        b->setDefaultAction(a(n));
        b->setAutoRaise(true);
        b->setIconSize({18, 18});
        b->setFocusPolicy(Qt::NoFocus);
        q->addWidget(b);
    }
    tabs->setCornerWidget(quick, Qt::TopRightCorner);
    return tabs;
}

QWidget *MainWindow::createViewBar()
{
    auto *w = new QWidget;
    w->setObjectName("viewBar");
    w->setAttribute(Qt::WA_StyledBackground);
    auto *l = new QVBoxLayout(w);
    l->setContentsMargins(4, 6, 4, 6);
    l->setSpacing(4);
    for (int i = 0; i < 5; ++i) {
        auto *b = new QToolButton;
        QAction *view = m_actions.value(QStringLiteral("v%1").arg(i));
        b->setText(view->text());
        b->setToolTip(view->toolTip());
        b->setCheckable(true);
        b->setChecked(view->isChecked());
        connect(b, &QToolButton::clicked, this, [b, view] { view->trigger(); b->setChecked(view->isChecked()); });
        connect(view, &QAction::toggled, b, &QToolButton::setChecked);
        static const char *names[] = {"gantt@light", "wbs@light", "resource@light", "work@light", "cost@light"};
        b->setIcon(icon(names[i])); // not the icon of the action, which is made for light backgrounds
        b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        b->setIconSize({28, 28});
        b->setAutoRaise(true);
        b->setFixedSize(84, 62);
        b->setFocusPolicy(Qt::NoFocus);
        l->addWidget(b);
    }
    l->addStretch();
    return w;
}

// ---------------------------------------------------------------- state

void MainWindow::showView(int v)
{
    const QString id = currentTask();
    m_stack->setCurrentIndex(v);
    m_actions.value(QStringLiteral("v%1").arg(v))->setChecked(true);
    if (!id.isEmpty()) selectTask(id);
    if (TaskTable *t = currentTable()) t->setFocus();
    else if (v == WbsPage) m_wbs->setFocus();
    m_zoom->setEnabled(v == GanttPage);
}

void MainWindow::updateState()
{
    const QString file = m_doc.path().isEmpty() ? tr("Untitled") : QFileInfo(m_doc.path()).fileName();
    setWindowTitle(QStringLiteral("%1[*] – %2 – ProjectPortable").arg(file, m_doc.project().name));
    setWindowModified(m_doc.isModified());
    a("undo")->setEnabled(m_doc.canUndo());
    a("redo")->setEnabled(m_doc.canRedo());
    a("undo")->setText(m_doc.canUndo() ? tr("Undo: %1").arg(m_doc.undoText()) : tr("Undo"));
    a("redo")->setText(m_doc.canRedo() ? tr("Redo: %1").arg(m_doc.redoText()) : tr("Redo"));
    a("undo")->setToolTip(a("undo")->text() + " (Ctrl+Z)");
    const store::FileInfo i = m_doc.fileInfo();
    if (m_doc.path().isEmpty()) {
        m_sync->setText(tr("Not saved yet"));
    } else {
        const QDateTime t = QDateTime::fromString(i.savedAt, Qt::ISODate).toLocalTime();
        m_sync->setText(tr("Revision %1 by %2, %3%4").arg(i.revision).arg(i.savedBy.isEmpty() ? tr("unknown") : i.savedBy, formatDate(t.date()) + ' ' + QLocale().toString(t.time(), QLocale::ShortFormat),
                                                          m_doc.isModified() ? tr(" · unsaved changes") : QString()));
    }
}

void MainWindow::updateFigures()
{
    const Project &p = m_doc.project();
    const TaskCalc &t = m_doc.schedule().total;
    int late = 0, leaves = 0;
    for (const TaskCalc &c : m_doc.schedule().tasks) {
        leaves += !c.summary;
        late += !c.summary && (c.status == Status::Late || c.status == Status::Slipping);
    }
    m_info->setText(p.tasks.isEmpty() ? QString() : tr("%1 tasks · %2 → %3 · %4% done").arg(leaves).arg(dateText(t.start), dateText(t.finish)).arg(qRound(t.percent)));

    const Schedule &sc = m_doc.schedule();
    QString base = !sc.withBaseline ? tr("No baseline") : sc.baselineDate.isValid() ? tr("Baseline of %1").arg(formatDate(sc.baselineDate)) : tr("Baseline set");
    if (sc.withBaseline && sc.withoutBaseline) base += tr(" (%1 tasks not included)").arg(sc.withoutBaseline);
    m_baseline->setText(p.tasks.isEmpty() ? QString() : base);

    const auto h = [](double m) { return Project::formatWork(m); };
    const auto m = [&](double v) { return moneyText(p, v); };
    const auto sign = [](double d, const QString &s) { return (d > 0 ? QStringLiteral("+") : QString()) + s; };
    const double dw = t.forecastWork() - t.work, dc = t.forecastCost() - t.cost;
    m_workTiles->setTiles({
        {tr("Completion"), QStringLiteral("%1%").arg(qRound(t.percent)), tr("expected %1%").arg(qRound(t.expectedPercent)), statusColor(t.status)},
        {tr("Status"), statusText(t), late ? tr("%n task(s) late or delayed", nullptr, late) : tr("no late tasks"), statusColor(t.status)},
        {tr("Planned work"), h(t.work), t.baselineWork > 0 ? tr("baseline %1").arg(h(t.baselineWork)) : tr("no baseline"), col::blue},
        {tr("Effective work"), h(t.actualWork), t.work > 0 ? tr("%1% of the planned work").arg(qRound(100 * t.actualWork / t.work)) : QString(), col::orange},
        {tr("Remaining work"), h(t.remainingWork), {}, col::blueLight},
        {tr("Forecast at completion"), h(t.forecastWork()), tr("%1 against the plan").arg(sign(dw, h(dw))), dw > 0.5 ? col::critical : col::good}});
    QVector<Tiles::Tile> cost{
        {tr("Planned cost"), m(t.cost), t.baselineCost > 0 ? tr("baseline %1").arg(m(t.baselineCost)) : tr("no baseline"), col::blue},
        {tr("Effective cost"), m(t.actualCost), t.cost > 0 ? tr("%1% of the planned cost").arg(qRound(100 * t.actualCost / t.cost)) : QString(), col::orange},
        {tr("Forecast at completion"), m(t.forecastCost()), tr("%1 against the plan").arg(sign(dc, m(dc))), dc > 0.005 ? col::critical : col::good},
        {tr("Earned value"), m(t.ev), tr("planned value %1").arg(m(t.pv)), t.ev + 0.005 < t.pv ? col::critical : col::good},
        {tr("CPI / SPI"), QStringLiteral("%1 / %2").arg(t.actualCost > 0 ? QLocale().toString(t.ev / t.actualCost, 'f', 2) : QStringLiteral("–"), t.pv > 0 ? QLocale().toString(t.ev / t.pv, 'f', 2) : QStringLiteral("–")),
         tr("below 1: over budget / late"), col::blueLight}};
    if (p.budget > 0) {
        const double left = p.budget - t.forecastCost();
        cost.prepend({tr("Budget"), m(p.budget), left < 0 ? tr("exceeded by %1").arg(m(-left)) : tr("%1 left at completion").arg(m(left)), left < 0 ? col::critical : col::good});
    }
    m_costTiles->setTiles(cost);
}

void MainWindow::showNotice(const QString &text, const QStringList &details)
{
    if (details.isEmpty()) {
        statusBar()->showMessage(text, 8000);
        return;
    }
    auto *b = new QMessageBox(QMessageBox::Information, tr("ProjectPortable"), text + QStringLiteral(".\n\n• ") + details.mid(0, 12).join("\n• "), QMessageBox::Ok, this);
    if (details.size() > 12) b->setDetailedText(details.join('\n'));
    b->setAttribute(Qt::WA_DeleteOnClose);
    b->open();
}

void MainWindow::showError(const QString &text) { QMessageBox::warning(this, tr("ProjectPortable"), text); }

bool MainWindow::isEditing() const
{
    return QApplication::activeModalWidget() || QApplication::activePopupWidget() || m_ganttTable->isEditing() || m_workTable->isEditing() || m_costTable->isEditing()
        || m_wbs->isEditing() || m_resources->isEditing() || QApplication::mouseButtons() != Qt::NoButton;
}

// ---------------------------------------------------------------- files

static const char *kFilter = QT_TRANSLATE_NOOP("pp::ui::MainWindow", "ProjectPortable projects (*.prjp);;All files (*)");

bool MainWindow::confirmDiscard()
{
    if (QWidget *f = QApplication::focusWidget()) f->clearFocus(); // commits an open cell editor
    if (!m_doc.isModified()) return true;
    const auto r = QMessageBox::question(this, tr("ProjectPortable"), tr("Save the changes to \"%1\"?").arg(m_doc.project().name),
                                         QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    return r == QMessageBox::Discard || (r == QMessageBox::Save && save());
}

void MainWindow::importMsProject()
{
    if (!confirmDiscard()) return;
    const QString f = QFileDialog::getOpenFileName(this, tr("Import from Microsoft Project"), m_settings->value("folder").toString(),
                                                   tr("Microsoft Project files (*.xml *.mpp);;All files (*)"));
    if (!f.isEmpty()) importFile(f);
}

bool MainWindow::importFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        showError(tr("Cannot read %1: %2").arg(path, file.errorString()));
        return false;
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const mspdi::ImportResult r = mspdi::importXml(file.readAll());
    if (r.ok) m_doc.adopt(r.project);
    QApplication::restoreOverrideCursor();
    if (!r.ok) {
        showError(r.error);
        return false;
    }
    m_settings->setValue("folder", QFileInfo(path).absolutePath());
    showProjectStart();
    showNotice(tr("Imported %1 tasks and %2 resources. Save the project to keep it").arg(r.project.tasks.size()).arg(r.project.resources.size()), r.notes);
    return true;
}

void MainWindow::exportMsProject()
{
    QString f = QFileDialog::getSaveFileName(this, tr("Export to Microsoft Project"), exportName("xml"), tr("Microsoft Project XML (*.xml)"));
    if (f.isEmpty()) return;
    if (QFileInfo(f).suffix().compare("xml", Qt::CaseInsensitive)) {
        f += ".xml";
        if (QFileInfo::exists(f) && QMessageBox::question(this, tr("Export to Microsoft Project"), tr("%1 already exists. Replace it?").arg(QFileInfo(f).fileName())) != QMessageBox::Yes) return;
    }
    const QByteArray data = mspdi::exportXml(m_doc.project(), m_doc.schedule());
    QSaveFile file(f);
    if (file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit())
        statusBar()->showMessage(tr("Exported to %1. In Microsoft Project use File → Open and choose the XML file type.").arg(f), 10000);
    else showError(tr("Cannot write %1: %2").arg(f, file.errorString()));
}

bool MainWindow::openFile(const QString &path)
{
    if (QFile probe(path); probe.open(QIODevice::ReadOnly) && mspdi::looksLikeProjectFile(probe.read(4096))) {
        probe.close();
        return importFile(path);
    }
    QString err;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool ok = m_doc.load(QFileInfo(path).absoluteFilePath(), &err);
    QApplication::restoreOverrideCursor();
    if (!ok) {
        showError(err);
        return false;
    }
    addRecent(m_doc.path());
    showProjectStart();
    return true;
}

void MainWindow::showProjectStart()
{
    if (!m_doc.project().resources.isEmpty()) m_resources->setCurrentId(m_doc.project().resources.first().id);
    if (!m_doc.project().tasks.isEmpty()) {
        selectTask(m_doc.project().tasks.first().id);
        m_chart->scrollToDate(dateOf(m_doc.schedule().total.start));
    }
}

void MainWindow::open()
{
    if (!confirmDiscard()) return;
    const QString f = QFileDialog::getOpenFileName(this, tr("Open project"), m_settings->value("folder").toString(),
                                                   tr("Projects (*.prjp *.json *.xml *.mpp);;ProjectPortable projects (*.prjp *.json);;Microsoft Project XML (*.xml);;All files (*)"));
    if (!f.isEmpty()) openFile(f);
}

bool MainWindow::save()
{
    if (m_doc.path().isEmpty()) return saveAs();
    if (QWidget *f = QApplication::focusWidget(); f && isEditing()) f->clearFocus();
    QString err;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool ok = m_doc.save(&err);
    QApplication::restoreOverrideCursor();
    if (!ok) showError(err);
    else statusBar()->showMessage(tr("Saved."), 3000);
    return ok;
}

bool MainWindow::saveAs()
{
    QString name = m_doc.path();
    if (name.isEmpty()) {
        QString n = m_doc.project().name;
        for (const QChar c : QStringLiteral("/\\:*?\"<>|")) n.replace(c, '_');
        name = QDir(m_settings->value("folder").toString()).filePath(n + '.' + store::kSuffix);
    } else if (const QFileInfo old(name); old.suffix().compare("json", Qt::CaseInsensitive) == 0) { // development versions before 1.0
        name = old.dir().filePath(old.completeBaseName() + '.' + store::kSuffix);
    }
    QString f = QFileDialog::getSaveFileName(this, tr("Save project as"), name, tr(kFilter));
    if (f.isEmpty()) return false;
    if (const QString x = QFileInfo(f).suffix().toLower(); x != store::kSuffix && x != "json") { // also for names like "Plan 1.2"
        f += QLatin1Char('.') + QLatin1String(store::kSuffix);
        if (QFileInfo::exists(f) && QMessageBox::question(this, tr("Save project as"), tr("%1 already exists. Replace it?").arg(QFileInfo(f).fileName())) != QMessageBox::Yes) return false;
    }
    QString err;
    if (!m_doc.saveAs(f, &err)) {
        showError(err);
        return false;
    }
    addRecent(f);
    return true;
}

void MainWindow::addRecent(const QString &path)
{
    QStringList l = m_settings->value("recent").toStringList();
    l.removeAll(path);
    l.prepend(path);
    m_settings->setValue("recent", l.mid(0, 10));
    m_settings->setValue("folder", QFileInfo(path).absolutePath());
}

void MainWindow::fillRecent()
{
    m_recentMenu->clear();
    for (const QString &f : m_settings->value("recent").toStringList())
        m_recentMenu->addAction(QDir::toNativeSeparators(f), this, [this, f] { if (confirmDiscard()) openFile(f); });
    if (m_recentMenu->isEmpty()) m_recentMenu->addAction(tr("(none)"))->setEnabled(false);
}

void MainWindow::exportPdf()
{
    const QString f = QFileDialog::getSaveFileName(this, tr("Export Gantt chart"), exportName("pdf"), tr("PDF files (*.pdf)"));
    if (f.isEmpty()) return;
    if (m_chart->exportPdf(f)) statusBar()->showMessage(tr("Exported to %1").arg(f), 6000);
    else showError(tr("Cannot write %1").arg(f));
}

// Proposes the name of the project file, or of the project when it was not saved yet.
QString MainWindow::exportName(const QString &suffix) const
{
    QString n = m_doc.path().isEmpty() ? m_doc.project().name : QFileInfo(m_doc.path()).completeBaseName();
    for (const QChar c : QStringLiteral("/\\:*?\"<>|")) n.replace(c, '_');
    return QDir(m_settings->value("folder").toString()).filePath(n + '.' + suffix);
}

void MainWindow::exportExcel()
{
    QString f = QFileDialog::getSaveFileName(this, tr("Export to Excel"), exportName("xlsx"), tr("Excel workbooks (*.xlsx)"));
    if (f.isEmpty()) return;
    if (QFileInfo(f).suffix().compare("xlsx", Qt::CaseInsensitive)) {
        f += ".xlsx";
        if (QFileInfo::exists(f) && QMessageBox::question(this, tr("Export to Excel"), tr("%1 already exists. Replace it?").arg(QFileInfo(f).fileName())) != QMessageBox::Yes) return;
    }
    const QByteArray data = excelWorkbook(m_doc.project(), m_doc.schedule()).toBytes();
    QSaveFile file(f);
    if (file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit()) statusBar()->showMessage(tr("Exported to %1").arg(f), 6000);
    else showError(tr("Cannot write %1: %2\n\nIf the file is open in Excel, close it there first.").arg(f, file.errorString()));
}

void MainWindow::exportCsv()
{
    TaskTable *t = currentTable() ? currentTable() : m_ganttTable;
    const QString f = QFileDialog::getSaveFileName(this, tr("Export table"), exportName("csv"), tr("CSV files (*.csv)"));
    if (f.isEmpty()) return;
    QVector<int> cols;
    for (int v = 0; v < t->header()->count(); ++v) {
        const int c = t->header()->logicalIndex(v);
        if (!t->header()->isSectionHidden(c) && c != TaskModel::Indicator) cols << c;
    }
    const auto cell = [](QString s) {
        if (!s.isEmpty() && QStringLiteral("=+@").contains(s[0])) s.prepend('\''); // never let a spreadsheet run a task name as formula
        return '"' + s.replace('"', "\"\"") + '"';
    };
    QSaveFile file(f);
    bool ok = file.open(QIODevice::WriteOnly);
    if (ok) {
        QTextStream out(&file);
        out.setGenerateByteOrderMark(true); // for Excel
        const QString sep = QLocale().decimalPoint() == "," ? ";" : ",";
        QStringList l;
        for (int c : cols) l << cell(m_model->headerData(c, Qt::Horizontal, Qt::DisplayRole).toString());
        out << l.join(sep) << "\r\n";
        for (int r = 0; r < m_doc.project().tasks.size(); ++r) {
            l.clear();
            for (int c : cols) l << cell(m_model->indexOf(r, c).data().toString());
            out << l.join(sep) << "\r\n";
        }
        out.flush();
        ok = file.commit();
    }
    if (ok) statusBar()->showMessage(tr("Exported to %1").arg(f), 6000);
    else showError(tr("Cannot write %1: %2").arg(f, file.errorString()));
}

void MainWindow::closeEvent(QCloseEvent *e)
{
    if (!confirmDiscard()) return e->ignore();
    m_settings->setValue("geometry", saveGeometry());
    e->accept();
}

void MainWindow::dragEnterEvent(QDragEnterEvent *e)
{
    if (e->mimeData()->hasUrls() && e->mimeData()->urls().first().isLocalFile()) e->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent *e)
{
    const QString f = e->mimeData()->urls().first().toLocalFile();
    openRequested(f);
}

void MainWindow::openRequested(const QString &path)
{
    if (!QApplication::activeModalWidget() && confirmDiscard()) openFile(path);
}

// ---------------------------------------------------------------- task commands

TaskTable *MainWindow::currentTable() const
{
    switch (m_stack->currentIndex()) {
    case GanttPage: return m_ganttTable;
    case WorkPage: return m_workTable;
    case CostPage: return m_costTable;
    default: return nullptr;
    }
}

QStringList MainWindow::selection() const
{
    if (const TaskTable *t = currentTable()) return t->selectedIds();
    if (m_stack->currentIndex() == WbsPage && !m_wbs->currentId().isEmpty()) return {m_wbs->currentId()};
    return {};
}

QString MainWindow::currentTask() const
{
    if (const TaskTable *t = currentTable()) return t->currentId();
    return m_stack->currentIndex() == WbsPage ? m_wbs->currentId() : QString();
}

void MainWindow::selectTask(const QString &id)
{
    if (TaskTable *t = currentTable()) t->setCurrentId(id);
    else if (m_stack->currentIndex() == WbsPage) m_wbs->setCurrentId(id);
}

void MainWindow::withSelection(const QString &text, const std::function<void(Project &, const QStringList &)> &f)
{
    const QStringList ids = selection();
    if (ids.isEmpty()) {
        statusBar()->showMessage(tr("Select one or more tasks first."), 4000);
        return;
    }
    m_doc.edit(text, [&](Project &p) { f(p, ids); });
}

void MainWindow::openTask(const QString &id, TaskDialog::Page page)
{
    if (m_doc.project().taskIndex(id) >= 0) TaskDialog(&m_doc, id, page, this).exec();
}

void MainWindow::insertTask(bool milestone)
{
    if (m_stack->currentIndex() == ResourcePage) return;
    if (m_stack->currentIndex() == WbsPage && !milestone) return m_wbs->addSibling();
    Task t;
    t.id = newId();
    t.name = milestone ? tr("New milestone") : tr("New task");
    t.duration = milestone ? 0 : m_doc.project().minutesPerDay;
    const int row = m_doc.project().taskIndex(currentTask());
    m_doc.edit(milestone ? tr("New milestone") : tr("New task"), [&](Project &p) { outline::insert(p, row, t); });
    selectTask(t.id);
    if (TaskTable *table = currentTable()) {
        table->setFocus();
        table->edit(m_model->indexOf(m_doc.project().taskIndex(t.id), TaskModel::Name));
    } else {
        m_wbs->rename();
    }
}

void MainWindow::deleteTasks()
{
    if (m_stack->currentIndex() == ResourcePage) return a("resdel")->trigger();
    const QStringList ids = selection();
    if (ids.isEmpty()) return;
    const int row = m_doc.project().taskIndex(ids.first());
    m_doc.edit(tr("Delete task"), [&](Project &p) { outline::remove(p, ids); });
    const auto &tasks = m_doc.project().tasks;
    if (!tasks.isEmpty()) selectTask(tasks[qMin<int>(row, tasks.size() - 1)].id);
}

void MainWindow::linkTasks(bool link)
{
    QStringList refused;
    withSelection(link ? tr("Link tasks") : tr("Unlink tasks"), [&](Project &p, const QStringList &ids) {
        if (!link) {
            for (Task &t : p.tasks) {
                if (ids.size() == 1) t.links.removeIf([&](const Link &l) { return t.id == ids[0] || l.pred == ids[0]; });
                else if (ids.contains(t.id)) t.links.removeIf([&](const Link &l) { return ids.contains(l.pred); });
            }
            return;
        }
        for (int i = 1; i < ids.size(); ++i) {
            Task &t = p.tasks[p.taskIndex(ids[i])];
            if (std::any_of(t.links.begin(), t.links.end(), [&](const Link &l) { return l.pred == ids[i - 1]; })) continue;
            if (p.wouldCycle(ids[i - 1], ids[i])) refused << t.name;
            else t.links.append({ids[i - 1]});
        }
    });
    if (link && selection().size() == 1) statusBar()->showMessage(tr("Select two or more tasks to link them."), 5000);
    if (!refused.isEmpty()) showError(tr("Not linked, because it would create a circular dependency: %1").arg(refused.join(", ")));
}

void MainWindow::setProgress(int percent)
{
    const Schedule s = m_doc.schedule();
    withSelection(tr("Update progress"), [&](Project &p, const QStringList &ids) {
        for (int i = 0; i < p.tasks.size(); ++i) {
            if (!ids.contains(p.tasks[i].id)) continue;
            if (percent >= 0) {
                setPercent(p, s, i, percent);
            } else {
                for (int k = i; k < p.subtreeEnd(i); ++k)
                    if (!s.tasks[k].summary) setPercent(p, s, k, qRound(s.tasks[k].expectedPercent));
            }
        }
    });
}

} // namespace pp::ui
