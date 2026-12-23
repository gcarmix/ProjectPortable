#include "scheduler.h"
#include <QCoreApplication>
#include <algorithm>
#include <cmath>

namespace pp {

static QString tr(const char *s) { return QCoreApplication::translate("pp", s); }

QString statusText(const TaskCalc &c)
{
    switch (c.status) {
    case Status::NotStarted: return tr("Not started");
    case Status::OnTime: return tr("On time");
    case Status::Late: return tr("Late");
    case Status::Slipping: return c.overDeadline ? tr("Misses deadline") : tr("Behind baseline");
    case Status::Done: return tr("Complete");
    case Status::DoneLate: return tr("Completed late");
    }
    return {};
}

static WorkTime resourceTime(const Project &p, const Resource &r)
{
    const Calendar *c = p.findCalendar(r.calendar);
    return WorkTime({c ? *c : p.baseCalendar()}, r.daysOff);
}

WorkTime taskWorkTime(const Project &p, const Task &t)
{
    const Calendar *own = p.findCalendar(t.calendar);
    QVector<Calendar> cals{own ? *own : p.baseCalendar()};
    QVector<CalendarException> off;
    for (const Assignment &a : t.assignments) {
        const int r = p.resourceIndex(a.resource);
        if (r < 0 || p.resources[r].type != ResourceType::Work) continue;
        if (const Calendar *c = p.findCalendar(p.resources[r].calendar)) cals.append(*c);
        off += p.resources[r].daysOff;
    }
    return WorkTime(cals, off);
}

namespace {

struct Succ {
    int task;
    LinkType type;
    qint64 lag;
};

struct Scheduler {
    const Project &p;
    Schedule &s;
    int n;
    QVector<int> parent;
    QVector<WorkTime> time;
    QVector<QVector<Succ>> succs;
    QVector<Minutes> entryStart, entryFinish; // lower bounds inherited through summary tasks
    QHash<QString, int> idx;

    Scheduler(const Project &pr, Schedule &sc) : p(pr), s(sc), n(pr.tasks.size())
    {
        parent.fill(-1, n);
        succs.resize(n);
        entryStart.fill(kNoTime, n);
        entryFinish.fill(kNoTime, n);
        for (int i = 0; i < n; ++i) idx.insert(p.tasks[i].id, i);
        QHash<QString, WorkTime> cache;
        time.reserve(n);
        for (int i = 0; i < n; ++i) {
            const Task &t = p.tasks[i];
            parent[i] = idx.value(t.parent, -1);
            for (const Link &l : t.links) {
                const int pr = idx.value(l.pred, -1);
                if (pr >= 0) succs[pr].append({i, l.type, l.lag});
            }
            QString key = t.calendar;
            for (const Assignment &a : t.assignments) {
                const int r = p.resourceIndex(a.resource);
                if (r >= 0 && (!p.resources[r].calendar.isEmpty() || !p.resources[r].daysOff.isEmpty())) key += '|' + a.resource;
            }
            auto it = cache.find(key);
            if (it == cache.end()) {
                WorkTime w = taskWorkTime(p, t);
                if (!w.isValid()) w = WorkTime({p.baseCalendar()});
                it = cache.insert(key, w);
            }
            time.append(*it);
        }
    }

    // Milestones may sit exactly at the end of a working day, real work starts at the next working minute.
    Minutes snapStart(int i, Minutes t, qint64 dur) const
    {
        if (dur == 0 && time[i].prevWork(t) == t) return t;
        return time[i].nextWork(t);
    }

    void linkBounds(int i, Minutes &minStart, Minutes &minFinish) const
    {
        for (const Link &l : p.tasks[i].links) {
            const int pr = idx.value(l.pred, -1);
            if (pr < 0) continue;
            const TaskCalc &c = s.tasks[pr];
            const Minutes from = l.type == LinkType::FS || l.type == LinkType::FF ? c.finish : c.start;
            const Minutes b = time[i].shift(from, l.lag);
            Minutes &dst = l.type == LinkType::FS || l.type == LinkType::SS ? minStart : minFinish;
            dst = qMax(dst, b);
        }
    }

    void place(int i)
    {
        const Task &t = p.tasks[i];
        TaskCalc &c = s.tasks[i];
        const WorkTime &w = time[i];
        const qint64 dur = t.duration;
        c.duration = dur;
        c.milestone = dur == 0;
        Minutes minStart = s.time.dayStart(p.start), minFinish = kNoTime;
        const int par = parent[i];
        if (par >= 0) {
            minStart = qMax(minStart, entryStart[par]);
            minFinish = qMax(minFinish, entryFinish[par]);
        }
        linkBounds(i, minStart, minFinish);

        Minutes start = minStart;
        if (minFinish != kNoTime) start = qMax(start, w.subtract(minFinish, dur));
        if (t.manual && t.manualStart != kNoTime) {
            start = t.manualStart;
            if (minStart > start && !t.links.isEmpty()) c.warnings << tr("The manual start date is earlier than its predecessors allow");
        } else if (t.constraintDate.isValid()) {
            const Minutes ds = w.dayStart(t.constraintDate), de = w.dayEnd(t.constraintDate);
            const Minutes linked = start;
            switch (t.constraint) {
            case Constraint::SNET: start = qMax(start, ds); break;
            case Constraint::SNLT: start = qMin(start, ds); break;
            case Constraint::MSO: start = ds; break;
            case Constraint::FNET: start = qMax(start, w.subtract(de, dur)); break;
            case Constraint::FNLT: start = qMin(start, w.subtract(de, dur)); break;
            case Constraint::MFO: start = w.subtract(de, dur); break;
            default: break;
            }
            if (start < linked && !t.links.isEmpty()) c.warnings << tr("The date constraint conflicts with the predecessors");
        }
        if (t.actualStart != kNoTime) start = t.actualStart;
        c.start = t.actualStart != kNoTime ? start : snapStart(i, start, dur);
        c.finish = w.add(c.start, dur);
        if (t.actualFinish != kNoTime) {
            c.finish = qMax(c.start, t.actualFinish);
            if (dur > 0) c.duration = w.between(c.start, c.finish);
        }
    }

    // Latest finish allowed by the successors of task i and of the summary tasks that contain it.
    Minutes latestFinish(int i, bool useLate) const
    {
        const TaskCalc &c = s.tasks[i];
        const WorkTime &w = time[i];
        Minutes lf = s.total.finish;
        for (int a = i; a >= 0; a = parent[a])
            for (const Succ &x : succs[a]) {
                const bool fromStart = x.type == LinkType::SS || x.type == LinkType::SF;
                if (fromStart && a != i && c.start != s.tasks[a].start) continue; // does not drive the summary start
                const TaskCalc &sc = s.tasks[x.task];
                const bool toStart = x.type == LinkType::FS || x.type == LinkType::SS;
                const Minutes target = useLate ? (toStart ? lateStart(x.task) : sc.lateFinish) : (toStart ? sc.start : sc.finish);
                const Minutes b = time[x.task].shift(target, -x.lag);
                lf = qMin(lf, fromStart ? w.add(b, p.tasks[i].duration) : b);
            }
        return lf;
    }

    Minutes lateStart(int i) const
    {
        return s.tasks[i].summary ? m_lateStart[i] : time[i].subtract(s.tasks[i].lateFinish, s.tasks[i].duration);
    }
    QVector<Minutes> m_lateStart; // summary tasks: earliest late start of their children

    void rollDates(int i)
    {
        TaskCalc &c = s.tasks[i];
        const int end = p.subtreeEnd(i);
        c.start = std::numeric_limits<Minutes>::max();
        c.finish = kNoTime;
        for (int k = i + 1; k < end; ++k)
            if (parent[k] == i) {
                c.start = qMin(c.start, s.tasks[k].start);
                c.finish = qMax(c.finish, s.tasks[k].finish);
            }
        c.duration = time[i].between(c.start, c.finish);
    }

    void run()
    {
        const Graph g(p);
        for (int node : g.order) {
            const int i = node / 2;
            const bool entry = node % 2 == 0;
            if (s.tasks[i].summary) {
                if (entry) {
                    if (parent[i] >= 0) {
                        entryStart[i] = entryStart[parent[i]];
                        entryFinish[i] = entryFinish[parent[i]];
                    }
                    linkBounds(i, entryStart[i], entryFinish[i]);
                } else {
                    rollDates(i);
                }
            } else if (entry) {
                place(i);
            }
        }
        updateTotalDates();

        // Backward pass: late dates in reverse topological order.
        m_lateStart.fill(0, n);
        backward(g);

        // "As late as possible" tasks slide up to their (already placed) successors.
        bool alap = false;
        for (int k = g.order.size() - 1; k >= 0; --k) {
            const int i = g.order[k] / 2;
            const Task &t = p.tasks[i];
            TaskCalc &c = s.tasks[i];
            if (g.order[k] % 2) continue;
            if (c.summary) {
                if (alap) rollDates(i);
                continue;
            }
            if (t.constraint != Constraint::ALAP || t.manual || t.actualStart != kNoTime) continue;
            const Minutes lf = time[i].prevWork(latestFinish(i, false));
            const Minutes st = snapStart(i, time[i].subtract(lf, t.duration), t.duration);
            if (st > c.start) {
                c.start = st;
                c.finish = time[i].add(st, t.duration);
                alap = true;
            }
        }
        if (alap) backward(g);
    }

    void updateTotalDates()
    {
        Minutes a = std::numeric_limits<Minutes>::max(), b = kNoTime;
        for (int i = 0; i < n; ++i)
            if (parent[i] < 0) {
                a = qMin(a, s.tasks[i].start);
                b = qMax(b, s.tasks[i].finish);
            }
        if (!n) a = b = s.time.dayStart(p.start);
        s.total.start = a;
        s.total.finish = b;
        s.total.duration = s.time.between(a, b);
    }

    void backward(const Graph &g)
    {
        for (int k = g.order.size() - 1; k >= 0; --k) {
            if (g.order[k] % 2) continue; // entry nodes: all successors are already done
            const int i = g.order[k] / 2;
            TaskCalc &c = s.tasks[i];
            if (c.summary) {
                Minutes ls = std::numeric_limits<Minutes>::max(), lf = ls;
                const int end = p.subtreeEnd(i);
                Minutes own = kNoTime;
                for (int x = i + 1; x < end; ++x)
                    if (parent[x] == i) {
                        ls = qMin(ls, lateStart(x));
                        lf = qMin(lf, s.tasks[x].lateFinish);
                        own = qMax(own, s.tasks[x].lateFinish);
                    }
                m_lateStart[i] = ls;
                c.lateFinish = lf;
                c.slack = time[i].between(c.finish, own);
            } else {
                Minutes lf = latestFinish(i, true);
                if (p.tasks[i].deadline.isValid()) lf = qMin(lf, time[i].dayEnd(p.tasks[i].deadline));
                c.lateFinish = lf;
                c.slack = time[i].between(c.finish, lf);
            }
            c.critical = c.slack <= 0 && !(p.tasks[i].percent == 100 && !c.summary);
        }
    }
};

} // namespace

static void addTotals(TaskCalc &dst, const TaskCalc &c)
{
    dst.work += c.work;
    dst.actualWork += c.actualWork;
    dst.remainingWork += c.remainingWork;
    dst.cost += c.cost;
    dst.actualCost += c.actualCost;
    dst.remainingCost += c.remainingCost;
    dst.pv += c.pv;
    dst.ev += c.ev;
}

Schedule computeSchedule(const Project &p, const QDate &today)
{
    Schedule s;
    const int n = p.tasks.size();
    s.tasks.resize(n);
    s.resources.resize(p.resources.size());
    s.statusDate = p.statusDate.isValid() ? p.statusDate : today;
    s.time = WorkTime({p.baseCalendar()});
    for (int i = 0; i < n; ++i) s.tasks[i].summary = p.hasChildren(i);
    for (int r = 0; r < p.resources.size(); ++r) s.resources[r].time = resourceTime(p, p.resources[r]);

    Scheduler sch(p, s);
    sch.run();

    // WBS codes and levels
    QHash<int, int> counter;
    for (int i = 0; i < n; ++i) {
        const int par = sch.parent[i];
        const int k = ++counter[par];
        s.tasks[i].level = par < 0 ? 0 : s.tasks[par].level + 1;
        s.tasks[i].wbs = (par < 0 ? p.wbsPrefix : s.tasks[par].wbs + '.') + QString::number(k);
    }

    const Minutes now = toMinutes(s.statusDate); // progress is due at the beginning of the status day
    QVector<double> doneDur(n + 1, 0), dueDur(n + 1, 0), allDur(n + 1, 0);
    QVector<int> leaves(n + 1, 0), doneLeaves(n + 1, 0);
    QVector<bool> childLate(n + 1, false);

    for (int i = n - 1; i >= 0; --i) { // children before parents
        const Task &t = p.tasks[i];
        TaskCalc &c = s.tasks[i];
        const WorkTime &w = sch.time[i];
        const int slot = sch.parent[i] < 0 ? n : sch.parent[i];

        double ownCost = t.fixedCost, ownActual = 0;
        if (!c.summary) {
            c.percent = t.percent;
            const double done = t.percent / 100.0;
            bool anyWork = false;
            const qint64 span = w.between(c.start, c.finish);
            for (const Assignment &a : t.assignments) {
                const int ri = p.resourceIndex(a.resource);
                if (ri < 0) continue;
                const Resource &r = p.resources[ri];
                ResourceCalc &rc = s.resources[ri];
                double cost = 0, actual = 0;
                if (r.type == ResourceType::Work) {
                    anyWork = true;
                    const double work = t.duration * a.units;
                    c.work += work;
                    rc.work += work;
                    rc.remainingWork += work * (1 - done);
                    cost = work / 60 * r.rate + r.costPerUse;
                    if (work > 0) {
                        if (span <= 0) {
                            rc.days[dateOf(c.start)].planned += work;
                        } else {
                            for (QDate d = dateOf(c.start), e = dateOf(c.finish); d <= e; d = d.addDays(1)) {
                                const qint64 m = w.between(qMax(c.start, toMinutes(d)), qMin(c.finish, toMinutes(d, kDay)));
                                if (m > 0) rc.days[d].planned += work * m / span;
                            }
                        }
                    }
                    if (t.log.cend() != std::find_if(t.log.cbegin(), t.log.cend(), [&](const WorkLog &l) { return l.resource == a.resource; }))
                        actual += r.costPerUse;
                } else {
                    cost = r.type == ResourceType::Material ? a.units * r.rate + r.costPerUse : a.units;
                    actual = cost * done;
                    rc.actualCost += actual;
                }
                rc.cost += cost;
                if (r.type == ResourceType::Work) rc.actualCost += actual;
                ownCost += cost;
                ownActual += actual;
            }
            if (!anyWork) c.work = t.duration; // unassigned effort still counts as planned work
            c.remainingWork = c.work * (1 - done);

            // Progress against the plan
            const qint64 due = c.milestone ? (c.finish < now ? 1 : 0) : w.between(c.start, qBound(c.start, now, c.finish));
            const qint64 dur = c.milestone ? 1 : qMax<qint64>(1, c.duration);
            c.expectedPercent = 100.0 * due / dur;
            allDur[i] = c.milestone ? 0 : dur;
            doneDur[i] = allDur[i] * done;
            dueDur[i] = c.milestone ? 0 : due;
            leaves[i] = 1;
            doneLeaves[i] = t.percent == 100;
            if (t.actualStart != kNoTime || t.percent > 0) {
                const Minutes end = t.actualFinish != kNoTime ? t.actualFinish : t.percent == 100 ? c.finish : qMax(c.start, qMin(toMinutes(s.statusDate, kDay), toMinutes(today, kDay)));
                c.actualDuration = c.milestone ? 0 : w.between(c.start, end);
            }
        } else {
            c.percent = allDur[i] > 0 ? 100.0 * doneDur[i] / allDur[i] : leaves[i] ? 100.0 * doneLeaves[i] / leaves[i] : 0;
            if (doneLeaves[i] < leaves[i]) c.percent = qMin(c.percent, 99.0);
            c.expectedPercent = allDur[i] > 0 ? 100.0 * dueDur[i] / allDur[i] : 0;
            bool working = !t.assignments.isEmpty();
            if (working) c.warnings << tr("Resources assigned to a summary task are ignored; assign them to its subtasks");
            for (int k = i + 1, e = p.subtreeEnd(i); k < e; ++k)
                if (sch.parent[k] == i && s.tasks[k].actualDuration > 0) { // elapsed working time since the first real start
                    const Minutes end = c.percent >= 100 ? c.finish : qMax(c.start, qMin(c.finish, toMinutes(s.statusDate, kDay)));
                    c.actualDuration = w.between(c.start, end);
                    break;
                }
        }

        // Time sheets
        for (const WorkLog &l : t.log) {
            c.actualWork += l.minutes;
            const int ri = p.resourceIndex(l.resource);
            if (ri < 0) continue;
            ResourceCalc &rc = s.resources[ri];
            const double cost = p.resources[ri].type == ResourceType::Work ? l.minutes / 60.0 * p.resources[ri].rate : 0;
            rc.actualWork += l.minutes;
            rc.actualCost += cost;
            ownActual += cost;
            if (l.date.isValid()) rc.days[l.date].actual += l.minutes;
        }
        ownActual += t.fixedCost * c.percent / 100;

        // Own amounts (children were already added for summary tasks)
        c.cost += ownCost;
        c.actualCost += ownActual;
        c.remainingCost += ownCost * (1 - c.percent / 100);
        c.baselineWork = t.baseline.work;
        c.baselineCost = t.baseline.cost;
        const double bac = c.summary || !t.baseline.isSet() ? ownCost : t.baseline.cost;
        double planned = c.expectedPercent / 100;
        if (t.baseline.isSet() && !c.summary) {
            const qint64 bd = w.between(t.baseline.start, t.baseline.finish);
            planned = bd > 0 ? double(w.between(t.baseline.start, qBound(t.baseline.start, now, t.baseline.finish))) / bd : t.baseline.finish < now;
        }
        c.pv += bac * planned;
        c.ev += bac * c.percent / 100;

        // On time?
        const Minutes baseEnd = t.baseline.isSet() ? t.baseline.finish : kNoTime;
        const bool overDeadline = t.deadline.isValid() && c.finish > toMinutes(t.deadline, kDay);
        const bool overBase = baseEnd != kNoTime && c.finish > baseEnd;
        const bool complete = c.summary ? doneLeaves[i] == leaves[i] : t.percent == 100;
        const bool behind = c.summary ? childLate[i] : c.expectedPercent > t.percent + 0.5;
        if (overDeadline) c.warnings << tr("Finishes after its deadline (%1)").arg(formatDate(t.deadline));
        if (complete) c.status = overBase || overDeadline ? Status::DoneLate : Status::Done;
        else if (behind) c.status = Status::Late;
        else if (overBase || overDeadline) c.status = Status::Slipping;
        else if (c.percent > 0 || t.actualStart != kNoTime) c.status = Status::OnTime;
        else c.status = Status::NotStarted;

        // Explain the status
        c.overDeadline = overDeadline;
        const bool delayed = c.status == Status::DoneLate || c.status == Status::Slipping || c.status == Status::Late;
        if (c.status == Status::Late)
            c.reasons << (c.summary ? tr("At least one of its subtasks is late")
                                    : tr("%1% done, but the plan expects %2% by %3").arg(t.percent).arg(qRound(c.expectedPercent)).arg(formatDate(s.statusDate)));
        if (delayed && overBase) {
            const qint64 d = s.time.between(baseEnd, c.finish);
            c.reasons << (complete ? tr("Finished %1 after the baseline (%2)") : tr("Will finish %1 after the baseline (%2)")).arg(p.formatDuration(d), formatDate(dateOf(baseEnd)));
            if (!complete && !c.summary && t.duration > t.baseline.duration)
                c.reasons << tr("Its duration was %1 in the baseline and is %2 now").arg(p.formatDuration(t.baseline.duration), p.formatDuration(t.duration));
        }
        if (delayed && overDeadline) c.reasons << (complete ? tr("Finished after its deadline (%1)") : tr("Will finish after its deadline (%1)")).arg(formatDate(t.deadline));
        if (!c.summary) ++(t.baseline.isSet() ? s.withBaseline : s.withoutBaseline);
        if (t.baseline.setOn.isValid() && (!s.baselineDate.isValid() || t.baseline.setOn > s.baselineDate)) s.baselineDate = t.baseline.setOn;

        TaskCalc &dst = slot == n ? s.total : s.tasks[slot];
        addTotals(dst, c);
        allDur[slot] += allDur[i];
        doneDur[slot] += doneDur[i];
        dueDur[slot] += dueDur[i];
        leaves[slot] += leaves[i];
        doneLeaves[slot] += doneLeaves[i];
        if (behind && !complete) childLate[slot] = true;
        if (slot == n) {
            s.total.baselineWork += c.baselineWork;
            s.total.baselineCost += c.baselineCost;
        }
    }
    s.total.summary = true;
    s.total.percent = allDur[n] > 0 ? 100 * doneDur[n] / allDur[n] : leaves[n] ? 100.0 * doneLeaves[n] / leaves[n] : 0;
    s.total.expectedPercent = allDur[n] > 0 ? 100 * dueDur[n] / allDur[n] : 0;
    bool slipping = false, behindBase = false;
    for (int i = 0; i < n; ++i) {
        const bool x = s.tasks[i].status == Status::Slipping;
        slipping |= x;
        behindBase |= x && !s.tasks[i].overDeadline;
        // Without a baseline delays go unnoticed: say so where other tasks have one.
        if (s.withBaseline && !s.tasks[i].summary && !p.tasks[i].baseline.isSet())
            s.tasks[i].reasons << tr("Not part of the baseline, so a delay is not detected");
    }
    s.total.overDeadline = slipping && !behindBase;
    s.total.status = leaves[n] && leaves[n] == doneLeaves[n] ? Status::Done
                   : childLate[n] ? Status::Late : slipping ? Status::Slipping
                   : s.total.percent > 0 ? Status::OnTime : Status::NotStarted;

    for (int r = 0; r < p.resources.size(); ++r) {
        ResourceCalc &rc = s.resources[r];
        for (auto it = rc.days.cbegin(); it != rc.days.cend(); ++it) {
            if (it->planned <= 0) continue;
            const double cap = rc.capacity(it.key(), p.resources[r].maxUnits);
            const double ratio = cap > 0 ? it->planned / cap : 2.0;
            rc.peak = qMax(rc.peak, ratio);
            if (ratio > 1.001) ++rc.overloadedDays;
        }
    }
    return s;
}

static void storeBaseline(Task &t, const TaskCalc &c, const QDate &today)
{
    t.baseline = {c.start, c.finish, c.duration, c.work, c.cost, today};
}

void setBaseline(Project &p, const Schedule &s, const QDate &today)
{
    for (int i = 0; i < p.tasks.size() && i < s.tasks.size(); ++i) storeBaseline(p.tasks[i], s.tasks[i], today);
}

void setBaseline(Project &p, const Schedule &s, const QStringList &ids, const QDate &today)
{
    const int n = qMin(p.tasks.size(), s.tasks.size());
    QHash<QString, int> idx;
    for (int i = 0; i < n; ++i) idx.insert(p.tasks[i].id, i);
    QVector<bool> chosen(n, false), above(n, false);
    for (int i = 0; i < n; ++i) { // parents come first
        const int par = idx.value(p.tasks[i].parent, -1);
        chosen[i] = ids.contains(p.tasks[i].id) || (par >= 0 && chosen[par]);
        if (chosen[i]) storeBaseline(p.tasks[i], s.tasks[i], today);
    }
    for (int i = n - 1; i >= 0; --i) {
        const int par = idx.value(p.tasks[i].parent, -1);
        if (par >= 0 && !chosen[par] && (chosen[i] || above[i])) above[par] = true;
        if (!above[i]) continue;
        Baseline b;
        b.cost = p.tasks[i].fixedCost;
        b.setOn = today;
        for (int k = i + 1, e = p.subtreeEnd(i); k < e; ++k) {
            const Baseline &c = p.tasks[k].baseline;
            if (p.tasks[k].parent != p.tasks[i].id || !c.isSet()) continue;
            b.start = b.isSet() ? qMin(b.start, c.start) : c.start;
            b.finish = qMax(b.finish, c.finish);
            b.work += c.work;
            b.cost += c.cost;
        }
        if (!b.isSet()) continue;
        b.duration = s.time.between(b.start, b.finish);
        p.tasks[i].baseline = b;
    }
}

void setPercent(Project &p, const Schedule &s, int row, int percent)
{
    const int end = p.subtreeEnd(row);
    for (int i = row; i < end; ++i) {
        if (p.hasChildren(i)) continue;
        Task &t = p.tasks[i];
        t.percent = qBound(0, percent, 100);
        if (t.duration == 0) t.percent = percent >= 100 ? 100 : 0;
        if (t.percent == 0) t.actualStart = kNoTime;
        else if (t.actualStart == kNoTime) t.actualStart = s.tasks[i].start;
        if (t.percent < 100) t.actualFinish = kNoTime;
        else if (t.actualFinish == kNoTime) t.actualFinish = s.tasks[i].finish;
    }
}

void setActualStart(Project &p, int row, Minutes t)
{
    Task &k = p.tasks[row];
    k.actualStart = t;
    if (t == kNoTime) {
        k.percent = 0;
        k.actualFinish = kNoTime;
    } else if (k.actualFinish != kNoTime && k.actualFinish < t) {
        k.actualFinish = taskWorkTime(p, k).add(t, k.duration);
    }
}

void setActualFinish(Project &p, const Schedule &s, int row, Minutes t)
{
    Task &k = p.tasks[row];
    k.actualFinish = t;
    if (t == kNoTime) {
        if (k.percent == 100) k.percent = k.duration ? 99 : 0;
        return;
    }
    k.percent = 100;
    if (k.duration == 0) k.actualStart = t;
    else if (k.actualStart == kNoTime) k.actualStart = s.tasks[row].start;
    if (k.actualStart > t) k.actualStart = taskWorkTime(p, k).subtract(t, k.duration);
}

void setStartDate(Project &p, int row, const QDate &d)
{
    Task &t = p.tasks[row];
    const Minutes m = taskWorkTime(p, t).dayStart(d);
    if (t.actualStart != kNoTime) {
        setActualStart(p, row, m);
    } else if (t.manual) {
        t.manualStart = m;
    } else {
        t.constraint = Constraint::SNET;
        t.constraintDate = d;
    }
}

bool setFinishDate(Project &p, const Schedule &s, int row, const QDate &d)
{
    Task &t = p.tasks[row];
    const WorkTime w = taskWorkTime(p, t);
    const Minutes end = w.dayEnd(d), start = w.nextWork(s.tasks[row].start);
    if (end <= start) return false;
    if (t.actualFinish != kNoTime) t.actualFinish = end;
    else t.duration = w.between(start, end);
    return true;
}

} // namespace pp
