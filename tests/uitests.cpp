// Drives the real widgets. Set PP_SHOTS=<folder> to also save screenshots of every view.
#include "ui/ganttchart.h"
#include "core/mspdi.h"
#include "ui/excelexport.h"
#include "ui/mainwindow.h"
#include "ui/resourceview.h"
#include "ui/tasktable.h"
#include "ui/theme.h"
#include "ui/wbsview.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QDir>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QTabWidget>
#include <QTableView>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

using namespace pp;
using namespace pp::ui;

class UiTests : public QObject {
    Q_OBJECT
    std::unique_ptr<MainWindow> w;

    const Project &project() const { return w->document()->project(); }
    const TaskCalc &calc(int i) const { return w->document()->schedule().tasks[i]; }
    TaskTable *table() const
    {
        for (TaskTable *t : w->findChildren<TaskTable *>())
            if (t->isVisible()) return t;
        return nullptr;
    }
    void shot(const QString &name, QWidget *x = nullptr)
    {
        const QString dir = qEnvironmentVariable("PP_SHOTS");
        if (dir.isEmpty()) return;
        QTest::qWait(30);
        (x ? x : w.get())->grab().save(QDir(dir).filePath(name + ".png"));
    }
    void type(TaskTable *t, const QModelIndex &i, const QString &text)
    {
        t->setCurrentIndex(i);
        t->edit(i);
        auto *e = t->viewport()->findChild<QLineEdit *>();
        QVERIFY(e);
        e->selectAll();
        QTest::keyClicks(e, text);
        QTest::keyClick(e, Qt::Key_Return);
        QCoreApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }

private slots:
    void init()
    {
        w = std::make_unique<MainWindow>();
        w->resize(1400, 820);
        w->show();
        QVERIFY(QTest::qWaitForWindowExposed(w.get()));
    }

    void buildAPlanByTyping()
    {
        TaskTable *t = table();
        for (const char *n : {"Phase", "Design", "Build", "Done"}) type(t, t->taskModel()->newRowIndex(), n);
        QCOMPARE(project().tasks.size(), 4);
        QVERIFY(t->taskModel()->isNewRow(t->currentIndex())); // ready for the next task
        type(t, t->taskModel()->indexOf(1, TaskModel::Duration), "3d");
        type(t, t->taskModel()->indexOf(3, TaskModel::Duration), "0");
        type(t, t->taskModel()->indexOf(2, TaskModel::Predecessors), "2");
        type(t, t->taskModel()->indexOf(3, TaskModel::Predecessors), "3FS+1d");
        type(t, t->taskModel()->indexOf(1, TaskModel::Resources), "Anna; Bob[50%]");
        QCOMPARE(project().resources.size(), 2);
        QCOMPARE(project().tasks[1].assignments[1].units, 0.5);
        QVERIFY(calc(3).milestone);

        QItemSelection s;
        for (int r : {1, 2, 3}) s.select(t->taskModel()->indexOf(r, 0), t->taskModel()->indexOf(r, 0));
        t->selectionModel()->select(s, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        t->setFocus();
        for (QAction *a : w->actions())
            if (a->text() == "Indent") a->trigger();
        QCOMPARE(project().tasks[3].parent, project().tasks[0].id);
        QCOMPARE(t->selectedIds().size(), 3); // selection survives the rebuild
        QVERIFY(calc(0).summary);
        QCOMPARE(calc(0).duration, 5 * 480);
        for (int i = 0; i < 30 && w->document()->canUndo(); ++i) w->document()->undo();
        QCOMPARE(project().tasks.size(), 0);
        for (int i = 0; i < 30 && w->document()->canRedo(); ++i) w->document()->redo();
        QCOMPARE(project().tasks[3].parent, project().tasks[0].id);
    }

    void ganttMouse()
    {
        Document *d = w->document();
        d->edit("x", [](Project &p) {
            p.start = QDate(2026, 1, 5);
            for (const char *n : {"a", "b", "c"}) { Task t; t.id = t.name = n; t.duration = 960; p.tasks.append(t); }
            p.tasks[2].links = {{"b"}};
        });
        auto *g = w->findChild<GanttChart *>();
        QWidget *v = g->viewport();
        // origin is the Monday of the week before the start
        const auto pos = [&](double day, int row) { return QPoint(int((7 + day) * g->zoom()) - g->horizontalScrollBar()->value(), kHeaderHeight + row * kRowHeight + 11); };
        const auto drag = [&](QPoint a, QPoint b) {
            QTest::mousePress(v, Qt::LeftButton, {}, a);
            QTest::mouseMove(v, (a + b) / 2);
            QTest::mouseMove(v, b);
            QTest::mouseRelease(v, Qt::LeftButton, {}, b);
        };
        drag(pos(1, 0), pos(3, 0)); // move by two days
        QCOMPARE(project().tasks[0].constraint, Constraint::SNET);
        QCOMPARE(dateOf(calc(0).start), QDate(2026, 1, 7));
        drag(pos(4, 0) - QPoint(2, 0), pos(5, 0) - QPoint(2, 0)); // stretch the right edge
        QCOMPARE(project().tasks[0].duration, 3 * 480);
        drag(pos(1, 1), pos(3, 0)); // link b -> a
        QCOMPARE(project().tasks[0].links.size(), 1);
        QCOMPARE(project().tasks[0].links[0].pred, QString("b"));
        drag(pos(2, 1) - QPoint(int(2 * g->zoom()) - 1, 0), pos(1, 1)); // progress handle at the left edge
        QCOMPARE(project().tasks[1].percent, 50);
    }

    void wbsEditor()
    {
        w->showView(MainWindow::WbsPage);
        auto *v = w->findChild<WbsView *>();
        const auto name = [&](const char *n) {
            auto *e = v->viewport()->findChild<QLineEdit *>();
            QVERIFY(e && e->isVisible());
            e->selectAll();
            QTest::keyClicks(e, n);
            QTest::keyClick(e, Qt::Key_Return);
        };
        v->addSibling();
        name("One");
        const QString one = v->currentId();
        v->addChild();
        name("Child");
        v->setCurrentId(one);
        v->addSibling();
        name("Two");
        QCOMPARE(project().tasks.size(), 3);
        QCOMPARE(project().tasks[1].parent, one);
        QCOMPARE(project().tasks[2].name, QString("Two"));
        QCOMPARE(calc(2).wbs, QString("2"));
        v->setCurrentId(project().tasks[1].id);
        v->addSibling();
        name("Child 2");
        QCOMPARE(project().tasks[2].parent, one);
        QCOMPARE(calc(2).wbs, QString("1.2"));
    }

    void msProjectOpensUnsaved()
    {
        QTemporaryDir dir;
        QFile::copy(PP_EXAMPLE, dir.filePath("plan0.prjp"));
        QVERIFY(w->openFile(dir.filePath("plan0.prjp")));
        const int tasks = project().tasks.size();
        QVERIFY(tasks > 0);
        QFile f(dir.filePath("plan.xml"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(mspdi::exportXml(project(), w->document()->schedule()));
        f.close();
        QVERIFY(w->openFile(f.fileName()));
        QCOMPARE(project().tasks.size(), tasks);
        QVERIFY(w->document()->path().isEmpty()); // saving must not overwrite the XML file
        QVERIFY(w->document()->isModified());
        QString err;
        QVERIFY2(w->document()->saveAs(dir.filePath("plan.prjp"), &err), qPrintable(err));
        QVERIFY(!w->document()->isModified());
        w->findChild<QTabWidget *>("ribbon")->setCurrentIndex(2);
        shot("11-import");
    }
    void licensesInsideProgram()
    {
        QAction *about = nullptr;
        for (QAction *a : w->findChildren<QAction *>()) if (a->text() == "About") about = a;
        QVERIFY(about);
        int pages = 0;
        QTimer::singleShot(0, this, [&] {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (!box) return;
            shot("12-about", box);
            QTimer::singleShot(0, this, [&] {
                QWidget *d = QApplication::activeModalWidget();
                if (!d) return;
                shot("13-licenses", d);
                for (auto *t : d->findChildren<QPlainTextEdit *>()) pages += t->toPlainText().size() > 5000;
                d->close();
            });
            for (QAbstractButton *b : box->buttons()) if (box->buttonRole(b) == QMessageBox::ActionRole) b->click();
        });
        about->trigger();
        QCOMPARE(pages, 3);
    }
    void excelExport()
    {
        QVERIFY(w->openFile(QStringLiteral(PP_EXAMPLE)));
        w->document()->edit("x", [](Project &p) {
            p.tasks[1].name = "=1+1 <&\"'\x01 \u00e8 \u20ac";
            p.tasks[1].notes = "two\nlines";
            setBaseline(p, computeSchedule(p));
        });
        const xlsx::Workbook b = excelWorkbook(project(), w->document()->schedule());
        QCOMPARE(b.sheets.size(), 4);
        QCOMPARE(b.sheets[0].rows.size(), project().tasks.size() + 1);
        QCOMPARE(b.sheets[0].rows[2][6].value, QVariant(QDate(2026, 1, 12))); // real dates and numbers, not text
        QCOMPARE(b.sheets[0].rows[2][17].value.toDouble(), 24.0);
        const QByteArray data = b.toBytes();
        QVERIFY(data.startsWith("PK\x03\x04"));
        if (qEnvironmentVariableIsSet("PP_SHOTS")) {
            QFile f(qEnvironmentVariable("PP_SHOTS") + "/test.xlsx");
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(data);
        }
        Project empty = Project::createNew();
        QVERIFY(!excelWorkbook(empty, computeSchedule(empty)).toBytes().isEmpty());
    }

    void baselineDialog()
    {
        Document *d = w->document();
        d->edit("x", [](Project &p) {
            p.start = QDate(2099, 1, 5);
            for (const char *n : {"Scouting", "Buying"}) { Task t; t.id = t.name = n; p.tasks.append(t); }
        });
        BaselineDialog(d, {}).accept();
        QVERIFY(calc(1).status == Status::NotStarted && project().tasks[1].baseline.isSet());
        d->edit("y", [](Project &p) { p.tasks[0].duration *= 60; Task t; t.id = t.name = "Later"; p.tasks.append(t); });
        QCOMPARE(table()->taskModel()->indexOf(0, TaskModel::StatusCol).data().toString(), QString("Behind baseline"));
        QVERIFY(table()->taskModel()->indexOf(0, TaskModel::StatusCol).data(Qt::ToolTipRole).toString().contains("59 days"));
        w->showView(MainWindow::WorkPage);
        shot("12-behind");
        BaselineDialog dlg(d, {});
        dlg.show();
        shot("13-baseline", &dlg);
        dlg.accept();
        QCOMPARE(calc(0).status, Status::NotStarted);
        QCOMPARE(d->schedule().withoutBaseline, 0);
    }

    void dateFormat()
    {
        const auto choose = [&](const QString &f) {
            for (QAction *a : w->findChildren<QAction *>())
                if (a->isCheckable() && a->data().isValid() && a->data().toString() == f) return a->trigger();
            QFAIL("format not offered");
        };
        QVERIFY(w->openFile(QStringLiteral(PP_EXAMPLE)));
        const auto start = [&] { return table()->taskModel()->indexOf(1, TaskModel::Start).data().toString(); };
        choose("yyyy-MM-dd");
        QCOMPARE(start(), QString("Mon 2026-01-12"));
        QVERIFY(!w->document()->isModified()); // a preference, not a change to the project
        init(); // remembered at the next start
        QVERIFY(w->openFile(QStringLiteral(PP_EXAMPLE)));
        QCOMPARE(start(), QString("Mon 2026-01-12"));
        choose("dd/MM/yy");
        QCOMPARE(start(), QString("Mon 12/01/26"));
        TaskTable *t = table();
        t->edit(t->taskModel()->indexOf(6, TaskModel::Start));
        auto *e = t->viewport()->findChild<QDateEdit *>();
        QVERIFY(e);
        QCOMPARE(e->displayFormat(), QString("dd/MM/yyyy"));
        QTest::keyClick(e, Qt::Key_Escape);
        choose("dd/MM/yyyy");
        QCOMPARE(start(), QString("Mon 12/01/2026"));
        w->findChild<QTabWidget *>("ribbon")->setCurrentIndex(3);
        shot("11-dateformat");
    }

    void destroyWhileEditing()
    {
        w->showView(MainWindow::WbsPage);
        w->findChild<WbsView *>()->addSibling();
        w.reset(); // an open editor must not touch the destroyed document
        init();
        TaskTable *t = table();
        t->edit(t->taskModel()->newRowIndex());
        w.reset();
    }

    void taskDialogKeepsUntouchedValues()
    {
        Document *d = w->document();
        d->edit("x", [](Project &p) {
            Task t;
            t.id = t.name = "a";
            t.duration = 100;
            p.resources.append(Resource{});
            p.resources[0].id = "r";
            t.assignments = {{"r", 0.25}};
            t.log = {{"l", "r", QDate(2026, 1, 5), 45, "n"}};
            p.tasks.append(t);
        });
        const Project before = project();
        for (int page = 0; page < 6; ++page) TaskDialog(d, "a", TaskDialog::Page(page)).accept();
        QCOMPARE(d->undoText(), QString("x"));
        QVERIFY(project() == before);
        ProjectDialog(d).accept();
        CalendarDialog(d).accept();
        ResourceDialog(d, "r").accept();
        QVERIFY(project() == before);
    }

    void exampleProject()
    {
        QVERIFY(w->openFile(QStringLiteral(PP_EXAMPLE)));
        QVERIFY(project().tasks.size() > 10);
        auto *g = w->findChild<GanttChart *>();
        g->zoomToFit();
        shot("1-gantt");
        const char *names[] = {"1-gantt", "2-wbs", "3-resources", "4-work", "5-cost"};
        for (int i = 1; i < 5; ++i) {
            w->showView(i);
            shot(names[i]);
        }
        w->findChild<QTabWidget *>("ribbon")->setCurrentIndex(3);
        w->showView(0);
        g->setZoom(24);
        shot("6-gantt-zoom");
        const auto dialog = [&](QDialog &&x, const QString &n) { x.show(); shot(n, &x); };
        dialog(TaskDialog(w->document(), project().tasks[3].id, TaskDialog::General), "7-task");
        dialog(TaskDialog(w->document(), project().tasks[3].id, TaskDialog::WorkLogPage), "8-log");
        dialog(CalendarDialog(w->document()), "9-calendar");
        dialog(ResourceDialog(w->document(), project().resources[0].id), "10-resource");
        QTemporaryDir dir;
        QVERIFY(g->exportPdf(dir.filePath("x.pdf")));
        QVERIFY(QFileInfo(dir.filePath("x.pdf")).size() > 5000);
        if (qEnvironmentVariableIsSet("PP_SHOTS")) g->exportPdf(qEnvironmentVariable("PP_SHOTS") + "/gantt.pdf");
    }
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedKingdom));
    applyTheme(app);
    UiTests t;
    return QTest::qExec(&t, argc, argv);
}
#include "uitests.moc"
