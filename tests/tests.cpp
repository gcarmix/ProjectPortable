#include "core/document.h"
#include "core/merge.h"
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

using namespace pp;

static const QDate MON(2026, 1, 5);

static Minutes at(const QDate &d, int h, int m = 0) { return toMinutes(d, h * 60 + m); }

static Project base()
{
    Project p = Project::createNew();
    p.start = MON;
    p.statusDate = MON;
    return p;
}

static QString add(Project &p, const QString &id, double days, QVector<Link> links = {}, const QString &parent = {})
{
    Task t;
    t.id = t.name = id;
    t.parent = parent;
    t.duration = qint64(days * 480);
    t.links = links;
    p.tasks.append(t);
    return id;
}

class Tests : public QObject {
    Q_OBJECT
private slots:
    void workTimeSkipsWeekendsAndHolidays()
    {
        Calendar c;
        WorkTime w({c});
        QCOMPARE(w.add(at(MON, 8), 480), at(MON, 17));
        QCOMPARE(w.add(at(MON, 8), 5 * 480 + 60), at(MON.addDays(7), 9));
        QCOMPARE(w.subtract(at(MON.addDays(7), 9), 5 * 480 + 60), at(MON, 8));
        QCOMPARE(w.between(at(MON, 8), at(MON.addDays(7), 9)), 5 * 480 + 60);
        QCOMPARE(w.nextWork(at(MON, 12)), at(MON, 13));
        QCOMPARE(w.prevWork(at(MON, 8)), at(MON.addDays(-3), 17));
        c.exceptions.append({"h", "Holiday", QDate(2020, 1, 6), QDate(2020, 1, 6), false, true});
        w = WorkTime({c});
        QCOMPARE(w.add(at(MON, 8), 960), at(MON.addDays(2), 17));
        c.exceptions.append({"s", "Working saturday", MON.addDays(5), {}, true, false});
        QCOMPARE(WorkTime({c}).minutesOn(MON.addDays(5)), 480);
    }

    void impossibleCalendarTerminates()
    {
        Calendar c;
        c.exceptions.append({"x", "Forever", QDate(2000, 1, 1), QDate(2900, 1, 1), false, false});
        WorkTime w({c});
        w.add(at(MON, 8), 480);
        w.between(at(MON, 8), at(MON.addYears(500), 8));
        for (DayHours &h : c.week) h.clear();
        QVERIFY(!WorkTime({c}).isValid());
    }

    void linksAndLags()
    {
        Project p = base();
        add(p, "a", 2);
        add(p, "fs", 1, {{"a", LinkType::FS, 480}});
        add(p, "ss", 1, {{"a", LinkType::SS, 0}});
        add(p, "ff", 1, {{"a", LinkType::FF, 0}});
        add(p, "sf", 1, {{"fs", LinkType::SF, 0}});
        add(p, "m", 0, {{"a", LinkType::FS, 0}});
        const Schedule s = computeSchedule(p, MON);
        QCOMPARE(s.tasks[0].finish, at(MON.addDays(1), 17));
        QCOMPARE(s.tasks[1].start, at(MON.addDays(3), 8));
        QCOMPARE(s.tasks[2].start, at(MON, 8));
        QCOMPARE(s.tasks[3].start, at(MON.addDays(1), 8));
        QCOMPARE(s.tasks[4].finish, at(MON.addDays(2), 17));
        QVERIFY(s.tasks[5].milestone);
        QCOMPARE(s.tasks[5].start, at(MON.addDays(1), 17));
    }

    void summariesCriticalPathAndWbs()
    {
        Project p = base();
        add(p, "S", 1);
        add(p, "a", 3, {}, "S");
        add(p, "b", 1, {}, "S");
        add(p, "c", 2, {{"S"}});
        const Schedule s = computeSchedule(p, MON);
        QVERIFY(s.tasks[0].summary);
        QCOMPARE(s.tasks[0].duration, 3 * 480);
        QCOMPARE(s.tasks[3].start, at(MON.addDays(3), 8));
        QVERIFY(s.tasks[1].critical && s.tasks[3].critical && !s.tasks[2].critical);
        QCOMPARE(s.tasks[2].slack, 2 * 480);
        QCOMPARE(s.tasks[2].wbs, QString("1.2"));
        QCOMPARE(s.total.finish, at(MON.addDays(4), 17));
        // links to a summary push all of its children
        p = base();
        add(p, "x", 2);
        add(p, "S", 1, {{"x"}});
        add(p, "a", 1, {}, "S");
        QCOMPARE(computeSchedule(p, MON).tasks[2].start, at(MON.addDays(2), 8));
    }

    void constraints()
    {
        Project p = base();
        add(p, "long", 5);
        add(p, "snet", 1);
        p.tasks[1].constraint = Constraint::SNET;
        p.tasks[1].constraintDate = MON.addDays(2);
        add(p, "mfo", 2);
        p.tasks[2].constraint = Constraint::MFO;
        p.tasks[2].constraintDate = MON.addDays(3);
        add(p, "alap", 1);
        p.tasks[3].constraint = Constraint::ALAP;
        add(p, "alap2", 1, {{"alap"}});
        p.tasks[4].constraint = Constraint::ALAP;
        const Schedule s = computeSchedule(p, MON);
        QCOMPARE(s.tasks[1].start, at(MON.addDays(2), 8));
        QCOMPARE(s.tasks[2].start, at(MON.addDays(2), 8));
        QCOMPARE(s.tasks[4].start, at(MON.addDays(4), 8));
        QCOMPARE(s.tasks[3].start, at(MON.addDays(3), 8));
    }

    void costsWorkLoadAndStatus()
    {
        Project p = base();
        Resource r;
        r.id = "bob";
        r.rate = 50;
        r.daysOff.append({"v", "Vacation", MON.addDays(1), MON.addDays(1), false, false});
        p.resources.append(r);
        add(p, "a", 2);
        add(p, "b", 1);
        p.tasks[0].assignments = p.tasks[1].assignments = {{"bob", 1.0}};
        p.tasks[0].fixedCost = 100;
        Schedule s = computeSchedule(p, MON);
        QCOMPARE(s.tasks[0].finish, at(MON.addDays(2), 17)); // vacation skipped
        QCOMPARE(s.tasks[0].work, 960.0);
        QCOMPARE(s.tasks[0].cost, 900.0);
        QCOMPARE(s.resources[0].peak, 2.0);
        QCOMPARE(s.resources[0].overloadedDays, 1);
        setBaseline(p, s);
        p.tasks[0].log.append({"l", "bob", MON, 600, ""});
        p.tasks[0].percent = 50;
        p.statusDate = MON.addDays(1);
        s = computeSchedule(p, MON);
        QCOMPARE(s.tasks[0].actualWork, 600.0);
        QCOMPARE(s.tasks[0].forecastWork(), 1080.0); // 10 h spent + 8 h to go against 16 h planned
        QCOMPARE(s.tasks[0].actualCost, 550.0);
        QCOMPARE(s.tasks[0].ev, 450.0);
        QCOMPARE(s.tasks[0].status, Status::OnTime);
        QCOMPARE(s.tasks[1].status, Status::Late);
        QCOMPARE(s.total.status, Status::Late);
        p.tasks[1].percent = 100;
        p.tasks[0].duration = 3 * 480;
        p.statusDate = MON;
        s = computeSchedule(p, MON);
        QCOMPARE(s.tasks[0].status, Status::Slipping);
        QCOMPARE(s.tasks[1].status, Status::Done);
    }

    void baselineReasonsAndPartialUpdate()
    {
        Project p = base();
        add(p, "S", 1);
        add(p, "a", 1, {}, "S");
        setBaseline(p, computeSchedule(p, MON), MON);
        p.tasks[1].duration = 60 * 480;
        add(p, "b", 10, {{"a"}}, "S");
        Schedule s = computeSchedule(p, MON);
        QCOMPARE(s.tasks[1].status, Status::Slipping);
        QCOMPARE(statusText(s.tasks[1]), QString("Behind baseline"));
        QVERIFY2(s.tasks[1].reasons.first().contains("59 days"), qPrintable(s.tasks[1].reasons.join('|')));
        QCOMPARE(s.withBaseline, 1);
        QCOMPARE(s.withoutBaseline, 1);
        QCOMPARE(s.tasks[2].reasons.size(), 1); // told that it is not compared
        QCOMPARE(s.baselineDate, MON);

        setBaseline(p, s, {"b"}, MON.addDays(1)); // only the new task; the summary follows its subtasks
        QCOMPARE(p.tasks[1].baseline.duration, 480);
        QCOMPARE(p.tasks[0].baseline.finish, s.tasks[2].finish);
        s = computeSchedule(p, MON);
        QCOMPARE(s.tasks[0].status, Status::NotStarted);
        QCOMPARE(s.tasks[1].status, Status::Slipping);
        QCOMPARE(s.withoutBaseline, 0);

        setBaseline(p, s, MON);
        p.tasks[1].deadline = MON;
        s = computeSchedule(p, MON);
        QCOMPARE(statusText(s.tasks[1]), QString("Misses deadline"));
        p.tasks[1].deadline = {};
        s = computeSchedule(p, MON);
        QCOMPARE(s.tasks[1].status, Status::NotStarted);
        QVERIFY(s.tasks[1].reasons.isEmpty());
    }

    void progressUpdates()
    {
        Project p = base();
        add(p, "S", 1);
        add(p, "a", 2, {}, "S");
        add(p, "m", 0, {{"a"}}, "S");
        Schedule s = computeSchedule(p, MON);
        setPercent(p, s, 0, 50);
        QCOMPARE(p.tasks[1].percent, 50);
        QCOMPARE(p.tasks[1].actualStart, at(MON, 8));
        QCOMPARE(p.tasks[2].percent, 0);
        setActualFinish(p, s, 1, at(MON.addDays(2), 17)); // one day more than planned
        s = computeSchedule(p, MON);
        QCOMPARE(s.tasks[1].duration, 3 * 480);
        QCOMPARE(s.tasks[1].work, 960.0);
        QCOMPARE(s.tasks[2].start, at(MON.addDays(2), 17));
        setPercent(p, s, 1, 0);
        QCOMPARE(p.tasks[1].actualFinish, kNoTime);
        setStartDate(p, 1, MON.addDays(1));
        s = computeSchedule(p, MON);
        QCOMPARE(s.tasks[1].start, at(MON.addDays(1), 8));
        QVERIFY(setFinishDate(p, s, 1, MON.addDays(3)));
        QCOMPARE(p.tasks[1].duration, 3 * 480);
        QVERIFY(!setFinishDate(p, s, 1, MON));
    }

    void cyclesAreRejectedAndRepaired()
    {
        Project p = base();
        add(p, "S", 1);
        add(p, "a", 1, {}, "S");
        add(p, "b", 1, {{"a"}});
        QVERIFY(p.wouldCycle("b", "a"));
        QVERIFY(p.wouldCycle("b", "S"));
        QVERIFY(p.wouldCycle("S", "a"));
        QVERIFY(!p.wouldCycle("S", "b"));
        p.tasks[1].links.append({"b"});
        p.tasks[0].parent = "a";
        QVERIFY(!p.normalize().isEmpty());
        QVERIFY(Graph(p).isAcyclic());
        QCOMPARE(p.tasks.size(), 3);
    }

    void outlineOperations()
    {
        Project p = base();
        for (const char *n : {"a", "b", "c", "d"}) add(p, n, 1);
        QVERIFY(outline::indent(p, {"b", "c"}));
        QCOMPARE(p.tasks[2].parent, QString("a"));
        QVERIFY(!outline::indent(p, {"a"}));
        QVERIFY(outline::outdent(p, {"b"}));
        QCOMPARE(p.tasks[2].parent, QString("b")); // order preserved
        QVERIFY(outline::move(p, {"d"}, -1));
        QCOMPARE(p.tasks[1].id, QString("d"));
        QVERIFY(outline::move(p, {"d"}, 1));
        QCOMPARE(p.tasks[3].id, QString("d"));
        outline::remove(p, {"b"});
        QCOMPARE(p.tasks.size(), 2);
    }

    void textParsing()
    {
        Project p = base();
        add(p, "a", 1);
        add(p, "b", 1);
        qint64 m = 0;
        QVERIFY(p.parseDuration("1.5d", &m) && m == 720);
        QVERIFY(p.parseDuration("2", &m) && m == 960);
        QVERIFY(p.parseDuration("1 w", &m) && m == 2400);
        QVERIFY(p.parseDuration("90 min", &m) && m == 90);
        QVERIFY(!p.parseDuration("abc", &m));
        QVector<Link> l;
        QString e;
        QVERIFY(p.parseLinks("1SS+2d, 2FF-4h", &l, &e));
        QCOMPARE(l.size(), 2);
        QCOMPARE(l[1].lag, -240);
        p.tasks[1].links = {{"a", LinkType::SS, 720}};
        QVERIFY(p.parseLinks(p.formatLinks(p.tasks[1]), &l, &e));
        QCOMPARE(l, p.tasks[1].links);
        QVERIFY(!p.parseLinks("9", &l, &e));
    }

    void jsonRoundTrip()
    {
        Project p = base();
        Resource r;
        r.id = "r";
        r.name = "R";
        r.rate = 12.5;
        r.daysOff = {{"o", "off", MON, MON, false, false}};
        p.resources.append(r);
        add(p, "a", 1);
        add(p, "b", 2, {{"a", LinkType::FF, 60}}, "a");
        p.tasks[1].assignments = {{"r", 0.5}};
        p.tasks[1].log = {{"l", "r", MON, 30, "n"}};
        p.tasks[1].actualStart = at(MON, 8);
        p.tasks[1].deadline = MON;
        setBaseline(p, computeSchedule(p, MON));
        p.calendars[0].exceptions = {{"x", "Xmas", QDate(2025, 12, 25), QDate(2025, 12, 26), false, true}};
        QVERIFY(Project::fromJson(store::canonical(p.toJson())) == p);
    }

    void mergeCombinesIndependentChanges()
    {
        Project b = base();
        add(b, "a", 1);
        add(b, "b", 1);
        add(b, "c", 1);
        Project m = b, t = b;
        m.tasks[0].name = "mine";
        m.tasks[1].log.append({"1", "", MON, 60, ""});
        m.tasks.remove(2);
        t.tasks[0].duration = 960;
        t.tasks[1].log.append({"2", "", MON, 30, ""});
        add(t, "d", 1);
        MergeResult r = mergeDocuments(store::canonical(b.toJson()), store::canonical(m.toJson()), store::canonical(t.toJson()));
        QVERIFY2(r.conflicts.isEmpty(), qPrintable(r.conflicts.join('\n')));
        Project x = Project::fromJson(r.json);
        QCOMPARE(x.tasks.size(), 3);
        QCOMPARE(x.tasks[0].name, QString("mine"));
        QCOMPARE(x.tasks[0].duration, 960);
        QCOMPARE(x.tasks[1].log.size(), 2);
        QCOMPARE(x.tasks[2].id, QString("d"));

        t = b;
        t.tasks[2].name = "edited";
        t.tasks[0].name = "theirs";
        r = mergeDocuments(store::canonical(b.toJson()), store::canonical(m.toJson()), store::canonical(t.toJson()));
        QCOMPARE(r.conflicts.size(), 2);
        x = Project::fromJson(r.json);
        QCOMPARE(x.tasks[0].name, QString("mine"));
        QCOMPARE(x.tasks[2].name, QString("edited")); // edits win over deletions
    }

    void twoUsersShareAFile()
    {
        QTemporaryDir dir;
        const QString f = dir.filePath("p.json");
        QString err;
        Document a, b;
        a.setUser("A");
        b.setUser("B");
        a.edit("x", [](Project &p) { p = base(); add(p, "one", 1); });
        QVERIFY(a.saveAs(f, &err));
        QVERIFY(b.load(f, &err));
        a.edit("x", [](Project &p) { p.tasks[0].name = "renamed"; });
        b.edit("x", [](Project &p) { add(p, "two", 1); });
        QVERIFY(a.save(&err));
        QVERIFY(b.save(&err));
        QCOMPARE(b.project().tasks.size(), 2);
        QCOMPARE(b.project().tasks[0].name, QString("renamed"));
        a.edit("dur", [](Project &p) { p.tasks[0].duration = 960; });
        a.checkRemote();
        QTRY_COMPARE(a.project().tasks.size(), 2);
        a.undo(); // only our own change is undone
        QCOMPARE(a.project().tasks.size(), 2);
        QCOMPARE(a.project().tasks[0].duration, 480);
        a.redo();
        QCOMPARE(a.project().tasks[0].duration, 960);
        QVERIFY(!QFile::exists(f + ".lock"));
    }

    void damagedFileIsNotOverwritten()
    {
        QTemporaryDir dir;
        const QString f = dir.filePath("p.json");
        QString err;
        Document a;
        QVERIFY(a.saveAs(f, &err));
        QFile file(f);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{ broken");
        file.close();
        a.edit("x", [](Project &p) { p.name = "n"; });
        QVERIFY(!a.save(&err));
        QVERIFY(a.isModified());
        Document b;
        QVERIFY(!b.load(f, &err));
    }

    // Several real processes append tasks to the same file at the same time.
    void concurrentProcesses()
    {
        QTemporaryDir dir;
        const QString f = dir.filePath("p.json");
        QString err;
        Document a;
        QVERIFY(a.saveAs(f, &err));
        constexpr int procs = 6, rounds = 15;
        QVector<QProcess *> ps;
        for (int i = 0; i < procs; ++i) {
            auto *p = new QProcess(this);
            p->start(QCoreApplication::applicationFilePath(), {"--writer", f, QString::number(i), QString::number(rounds)});
            ps << p;
        }
        bool running = true;
        while (running) { // readers must never see a broken file
            running = false;
            for (QProcess *p : ps) running |= !p->waitForFinished(5) && p->state() != QProcess::NotRunning;
            const store::ReadResult r = store::read(f);
            QVERIFY2(r.ok, qPrintable(r.error));
        }
        for (QProcess *p : ps) QCOMPARE(p->exitCode(), 0);
        QVERIFY(a.load(f, &err));
        QCOMPARE(a.project().tasks.size(), procs * rounds);
    }

    void largeProjectIsFast()
    {
        Project p = base();
        Resource r;
        r.id = "r";
        p.resources.append(r);
        for (int i = 0; i < 3000; ++i) {
            add(p, QString::number(i), 3, i % 10 > 1 ? QVector<Link>{{QString::number(i - 1)}} : QVector<Link>{}, i % 10 ? QString::number(i / 10 * 10) : QString());
            p.tasks[i].assignments = {{"r", 0.1}};
        }
        QElapsedTimer t;
        t.start();
        p.normalize();
        computeSchedule(p, MON);
        qInfo("3000 tasks: %lld ms", t.elapsed());
        QVERIFY(t.elapsed() < 1500);
    }
};

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc == 5 && qstrcmp(argv[1], "--writer") == 0) {
        Document d;
        QString err;
        if (!d.load(argv[2], &err)) return 1;
        for (int i = 0; i < atoi(argv[4]); ++i) {
            d.edit("add", [&](Project &p) { add(p, QString("%1-%2").arg(argv[3]).arg(i), 1); });
            if (!d.save(&err)) {
                qWarning() << err;
                return 2;
            }
        }
        return 0;
    }
    Tests t;
    return QTest::qExec(&t, argc, argv);
}
#include "tests.moc"
