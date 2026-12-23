#include "mspdi.h"
#include <QCoreApplication>
#include <QRegularExpression>
#include <QSet>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <algorithm>
#include <cmath>

namespace pp::mspdi {

static QString tr(const char *s) { return QCoreApplication::translate("pp", s); }

static const char *kNamespace = "http://schemas.microsoft.com/project";
static const QByteArray kOle = QByteArray::fromHex("d0cf11e0a1b11ae1"); // container of binary .mpp files

// Index = Microsoft's code
static const Constraint kConstraints[] = {Constraint::ASAP, Constraint::ALAP, Constraint::MSO, Constraint::MFO,
                                          Constraint::SNET, Constraint::SNLT, Constraint::FNET, Constraint::FNLT};
static const LinkType kLinkTypes[] = {LinkType::FF, LinkType::FS, LinkType::SF, LinkType::SS};

template<class T, size_t N> static int codeOf(const T (&table)[N], T v)
{
    return int(std::find(std::begin(table), std::end(table), v) - std::begin(table));
}

bool looksLikeProjectFile(const QByteArray &head) { return head.startsWith(kOle) || (head.contains(kNamespace) && !head.trimmed().startsWith('{')); }

// ---------------------------------------------------------------- reading

namespace {

struct Node {
    QString name, text;
    QVector<Node> children;

    const Node *child(QLatin1String n) const
    {
        for (const Node &c : children)
            if (c.name == n) return &c;
        return nullptr;
    }
    QVector<const Node *> all(const char *n) const
    {
        QVector<const Node *> r;
        for (const Node &c : children)
            if (c.name == QLatin1String(n)) r << &c;
        return r;
    }
    QVector<const Node *> list(const char *outer, const char *inner) const
    {
        const Node *o = child(QLatin1String(outer));
        return o ? o->all(inner) : QVector<const Node *>();
    }
    QString str(const char *n) const
    {
        const Node *c = child(QLatin1String(n));
        return c ? c->text : QString();
    }
    bool has(const char *n) const { return !str(n).isEmpty(); }
    int num(const char *n, int fallback = 0) const
    {
        bool ok;
        const double v = str(n).toDouble(&ok);
        return ok && std::abs(v) < 2e9 ? int(v) : fallback;
    }
    double real(const char *n, double fallback = 0) const
    {
        bool ok;
        const double v = str(n).toDouble(&ok);
        return ok && std::isfinite(v) ? v : fallback;
    }
    bool flag(const char *n) const { const QString s = str(n); return s == QLatin1String("1") || s == QLatin1String("true"); }
    Minutes time(const char *n) const
    {
        const Minutes t = fromIso(str(n));
        const int year = t == kNoTime ? 0 : dateOf(t).year();
        return year < 1984 || year > 2149 ? kNoTime : t; // the range of Microsoft Project; other values mean "NA"
    }
    QDate date(const char *n) const { const Minutes t = time(n); return t == kNoTime ? QDate() : dateOf(t); }
};

Node readNode(QXmlStreamReader &x, int depth = 0)
{
    Node n;
    n.name = x.name().toString();
    while (!x.atEnd()) {
        x.readNext();
        if (x.isStartElement()) {
            if (depth > 30) {
                x.raiseError(tr("the file is nested too deeply"));
                break;
            }
            n.children.append(readNode(x, depth + 1));
        } else if (x.isCharacters()) {
            n.text += x.text();
        } else if (x.isEndElement()) {
            break;
        }
    }
    if (!n.children.isEmpty()) n.text.clear();
    return n;
}

// "PT12H30M0S", also with days
double minutesOf(const QString &s)
{
    static const QRegularExpression re(QStringLiteral("^(-)?P(?:(\\d+)D)?(?:T(?:([\\d.]+)H)?(?:([\\d.]+)M)?(?:([\\d.]+)S)?)?$"));
    const auto m = re.match(s.trimmed());
    if (!m.hasMatch()) return 0;
    const double v = m.captured(2).toDouble() * 1440 + m.captured(3).toDouble() * 60 + m.captured(4).toDouble() + m.captured(5).toDouble() / 60;
    return m.captured(1).isEmpty() ? v : -v;
}

bool isElapsed(int format) { return QVector<int>{4, 6, 8, 10, 12, 20, 36, 38, 40, 42, 44, 52}.contains(format); }
bool isPercent(int format) { return QVector<int>{19, 20, 51, 52}.contains(format); }

DayHours hoursOf(const Node &day)
{
    DayHours h;
    for (const Node *w : day.list("WorkingTimes", "WorkingTime")) {
        const auto minute = [](const QString &s) { return s.section(':', 0, 0).toInt() * 60 + s.section(':', 1, 1).toInt(); };
        Interval i{minute(w->str("FromTime")), minute(w->str("ToTime"))};
        if (i.to == 0) i.to = kDay; // midnight at the end of the day
        if (w->has("FromTime") && w->has("ToTime") && i.from >= 0 && i.from < i.to && i.to <= kDay) h.append(i);
    }
    std::sort(h.begin(), h.end(), [](const Interval &a, const Interval &b) { return a.from < b.from; });
    for (int i = 1; i < h.size();)
        if (h[i].from < h[i - 1].to) h.removeAt(i);
        else ++i;
    return h;
}

// Days covered by a recurring exception. Types: 1/7 daily, 3 yearly and 5 monthly by position, 4 monthly by day, 6 weekly.
QVector<QDate> occurrences(const Node &e, QDate from, QDate to)
{
    constexpr int kMax = 1000;
    QVector<QDate> r;
    const int type = e.num("Type"), period = qMax(1, e.num("Period", 1));
    if (from.daysTo(to) > 36525) to = from.addDays(36525);
    if (type == 6) {
        const int mask = e.num("DaysOfWeek"); // bit 0 = Sunday
        const QDate week = from.addDays(-(from.dayOfWeek() % 7));
        for (QDate d = from; d <= to && r.size() < kMax; d = d.addDays(1))
            if (mask >> (d.dayOfWeek() % 7) & 1 && week.daysTo(d) / 7 % period == 0) r << d;
    } else if (type == 3 || type == 4 || type == 5) {
        QDate month(from.year(), type == 3 ? qBound(1, e.num("Month") + 1, 12) : from.month(), 1);
        for (; month <= to && r.size() < kMax; month = month.addMonths(type == 3 ? 12 : period)) {
            QDate d;
            if (type == 4) {
                d = QDate(month.year(), month.month(), e.num("MonthDay", 1));
            } else {
                const int item = e.num("MonthItem"), pos = e.num("MonthPosition"); // position 4 = last
                QVector<QDate> fits;
                for (QDate x = month; x.month() == month.month(); x = x.addDays(1)) {
                    const int wd = x.dayOfWeek();
                    if (item == 0 || (item == 1 && wd <= 5) || (item == 2 && wd > 5) || item - 3 == wd % 7) fits << x;
                }
                d = pos >= 4 ? (fits.isEmpty() ? QDate() : fits.last()) : fits.value(pos);
            }
            if (d.isValid() && d >= from && d <= to) r << d;
        }
    } else {
        for (QDate d = from; d <= to && r.size() < kMax; d = d.addDays(period)) r << d;
    }
    return r;
}

struct Importer {
    ImportResult r;
    Project &p = r.project;
    QHash<int, QString> calendarIds; // UID -> id of base calendars
    QHash<int, const Node *> calendarNodes;
    QHash<QString, Minutes> fileStart, fileFinish;
    QSet<QString> levelled;

    QVector<CalendarException> exceptions(const Node &c, bool *specialHours)
    {
        QVector<CalendarException> out;
        const auto add = [&](const QString &name, const QDate &a, const QDate &b, bool working, bool yearly) {
            if (a.isValid()) out.append({newId(), name, a, b.isValid() && b >= a ? b : a, working, yearly});
        };
        const auto checkHours = [&](const Node &n) {
            const DayHours h = hoursOf(n);
            if (!h.isEmpty() && h != Calendar::standardWeek().first()) *specialHours = true;
        };
        const QVector<const Node *> modern = c.list("Exceptions", "Exception");
        for (const Node *e : modern) {
            const Node *t = e->child(QLatin1String("TimePeriod"));
            if (!t) continue;
            const QDate a = t->date("FromDate"), b = t->date("ToDate");
            const bool working = e->flag("DayWorking");
            const QString name = e->has("Name") ? e->str("Name") : working ? tr("Extra working day") : tr("Holiday");
            const int type = e->num("Type", 1);
            if (!a.isValid()) continue;
            if (working) checkHours(*e);
            if (type == 2) {
                QDate d(a.year(), qBound(1, e->num("Month") + 1, 12), qBound(1, e->num("MonthDay", 1), 31));
                if (d < a) d = d.addYears(1);
                add(name, d, d, working, e->num("Occurrences", 2) > 1);
            } else if ((type == 1 || type == 7 || type < 1 || type > 7) && e->num("Period", 1) <= 1) {
                add(name, a, b, working, false);
            } else {
                for (const QDate &d : occurrences(*e, a, b.isValid() ? b : a)) add(name, d, d, working, false);
            }
        }
        if (modern.isEmpty()) // files of Project 2003 and older
            for (const Node *d : c.list("WeekDays", "WeekDay"))
                if (const Node *t = d->child(QLatin1String("TimePeriod")); t && d->num("DayType") == 0) {
                    const bool working = d->flag("DayWorking");
                    if (working) checkHours(*d);
                    add(working ? tr("Extra working day") : tr("Holiday"), t->date("FromDate"), t->date("ToDate"), working, false);
                }
        return out;
    }

    // Returns true when the calendar defines week days of its own.
    bool week(const Node &c, QVector<DayHours> &w)
    {
        bool own = false;
        for (const Node *d : c.list("WeekDays", "WeekDay")) {
            const int type = d->num("DayType"); // 1 = Sunday
            if (type < 1 || type > 7) continue;
            w[(type + 5) % 7] = d->flag("DayWorking") ? hoursOf(*d) : DayHours();
            own = true;
        }
        return own;
    }

    void calendars(const Node &root)
    {
        bool special = false;
        for (const Node *c : root.list("Calendars", "Calendar")) {
            calendarNodes.insert(c->num("UID"), c);
            if (!c->flag("IsBaseCalendar")) continue;
            Calendar k;
            k.id = newId();
            k.name = c->has("Name") ? c->str("Name") : tr("Calendar");
            week(*c, k.week);
            k.exceptions = exceptions(*c, &special);
            if (!c->list("WorkWeeks", "WorkWeek").isEmpty()) r.notes << tr("Calendar \"%1\": temporary work weeks are not supported and were left out").arg(k.name);
            calendarIds.insert(c->num("UID"), k.id);
            p.calendars.append(k);
        }
        p.calendar = calendarIds.value(root.num("CalendarUID", -1));
        if (special) r.notes << tr("Extra working days with special hours use the normal working hours instead");
    }

    void resources(const Node &root, QHash<int, QString> &ids)
    {
        QStringList changing;
        for (const Node *n : root.list("Resources", "Resource")) {
            if (n->flag("IsNull") || n->num("UID") <= 0 || !n->has("Name")) continue;
            Resource x;
            x.id = newId();
            x.name = n->str("Name");
            x.initials = n->str("Initials");
            x.group = n->str("Group");
            x.email = n->str("EmailAddress");
            const int type = n->num("Type", 1);
            x.type = n->flag("IsCostResource") || type == 2 ? ResourceType::Cost : type == 0 ? ResourceType::Material : ResourceType::Work;
            x.maxUnits = n->real("MaxUnits", 1);
            x.rate = n->real("StandardRate");           // always per hour (or per unit), whatever the display format
            x.costPerUse = n->real("CostPerUse") / 100; // money is stored in hundredths
            if (const Node *c = calendarNodes.value(n->num("CalendarUID", -1)); c && x.type == ResourceType::Work) {
                bool special = false;
                const QString base = c->flag("IsBaseCalendar") ? calendarIds.value(c->num("UID")) : calendarIds.value(c->num("BaseCalendarUID", -1));
                x.calendar = base == p.calendar ? QString() : base;
                if (!c->flag("IsBaseCalendar")) {
                    const QVector<CalendarException> ex = exceptions(*c, &special);
                    const Calendar *b = p.findCalendar(base);
                    Calendar own = b ? *b : p.baseCalendar();
                    const QVector<DayHours> before = own.week;
                    const bool extra = std::any_of(ex.begin(), ex.end(), [](const CalendarException &e) { return e.working; });
                    if ((week(*c, own.week) && own.week != before) || extra) { // personal hours need a calendar of their own
                        own.id = newId();
                        own.name = x.name;
                        for (CalendarException &e : own.exceptions) e.id = newId();
                        own.exceptions += ex;
                        p.calendars.append(own);
                        x.calendar = own.id;
                    } else {
                        x.daysOff = ex;
                    }
                }
            }
            int rates = 0;
            for (const Node *q : n->list("Rates", "Rate")) rates += q->num("RateTable") == 0;
            if (rates > 1) changing << x.name;
            ids.insert(n->num("UID"), x.id);
            p.resources.append(x);
        }
        if (!changing.isEmpty()) r.notes << tr("Rates that change over time are not supported; one rate was kept for: %1").arg(shortList(changing));
    }

    void tasks(const Node &root, QHash<int, QString> &ids)
    {
        QVector<std::pair<int, QString>> stack; // outline level, id
        QStringList left, elapsed;
        QVector<const Node *> kept;
        int skipBelow = -1;
        for (const Node *n : root.list("Tasks", "Task")) {
            const int uid = n->num("UID"), level = n->num("OutlineLevel", 1);
            if (skipBelow >= 0 && level > skipBelow) continue;
            skipBelow = -1;
            if (uid == 0 || n->flag("IsNull") || level == 0) continue; // project summary and blank lines
            const bool inactive = n->has("Active") && !n->flag("Active");
            if (inactive || n->flag("ExternalTask")) {
                left << n->str("Name");
                if (n->flag("Summary")) skipBelow = level;
                continue;
            }
            Task t;
            t.id = newId();
            t.name = n->str("Name");
            while (!stack.isEmpty() && stack.last().first >= level) stack.removeLast();
            if (!stack.isEmpty()) t.parent = stack.last().second;
            stack.append({level, t.id});
            t.notes = n->str("Notes");
            t.manual = n->flag("Manual");
            t.calendar = calendarIds.value(n->num("CalendarUID", -1));
            t.percent = qBound(0, n->num("PercentComplete"), 100);
            t.priority = n->num("Priority", 500);
            t.fixedCost = n->real("FixedCost") / 100;
            t.deadline = n->date("Deadline");
            t.actualStart = n->time("ActualStart");
            t.actualFinish = n->time("ActualFinish");
            if (t.percent < 100) t.actualFinish = kNoTime;
            const Minutes start = n->time("Start"), finish = n->time("Finish");
            t.manualStart = !t.manual ? kNoTime : n->time("ManualStart") != kNoTime ? n->time("ManualStart") : start;
            const int c = n->num("ConstraintType");
            if (c > 0 && c < 8) {
                t.constraint = kConstraints[c];
                t.constraintDate = n->date("ConstraintDate");
                if (c > 1 && !t.constraintDate.isValid()) t.constraint = Constraint::ASAP;
                if (c == 1) t.constraintDate = {};
            }
            t.duration = n->has("Duration") ? qRound64(minutesOf(n->str("Duration"))) : p.minutesPerDay;
            if (isElapsed(n->num("DurationFormat")) && !n->flag("Summary") && start != kNoTime && finish != kNoTime && t.duration > 0) {
                const WorkTime w = taskWorkTime(p, t);
                if (w.isValid()) t.duration = qMax<qint64>(1, w.between(start, finish));
                elapsed << t.name;
            }
            for (const Node *b : n->all("Baseline")) {
                if (b->num("Number") != 0) continue; // only the first of the eleven baselines
                const Minutes bs = b->time("Start"), bf = b->time("Finish");
                if (bs == kNoTime || bf == kNoTime) continue;
                t.baseline = {bs, bf, qRound64(minutesOf(b->str("Duration"))), minutesOf(b->str("Work")), b->real("Cost") / 100, {}};
            }
            ids.insert(uid, t.id);
            if (n->real("LevelingDelay") > 0) levelled.insert(t.id);
            fileStart.insert(t.id, start);
            fileFinish.insert(t.id, finish);
            p.tasks.append(t);
            kept << n;
        }
        bool approx = false, external = false;
        for (int i = 0; i < kept.size(); ++i)
            for (const Node *l : kept[i]->all("PredecessorLink")) {
                const QString pred = ids.value(l->num("PredecessorUID", -1));
                if (pred.isEmpty() || l->flag("CrossProject")) {
                    external = true;
                    continue;
                }
                const int type = l->num("Type", 1), format = l->num("LagFormat", 7);
                double lag = l->real("LinkLag") / 10; // tenths of a minute
                if (isPercent(format)) lag = l->real("LinkLag") / 100 * p.tasks[p.taskIndex(pred)].duration;
                else if (isElapsed(format)) lag = lag / (7 * 1440) * p.daysPerWeek * p.minutesPerDay;
                approx |= lag != 0 && (isPercent(format) || isElapsed(format));
                p.tasks[i].links.append({pred, type >= 0 && type < 4 ? kLinkTypes[type] : LinkType::FS, qRound64(lag)});
            }
        if (!left.isEmpty()) r.notes << tr("Left out because inactive or belonging to another project: %1").arg(shortList(left));
        if (external) r.notes << tr("Links to tasks that were not imported were removed");
        if (!elapsed.isEmpty()) r.notes << tr("Durations in elapsed (calendar) time were converted to working time: %1").arg(shortList(elapsed));
        if (approx) r.notes << tr("Link delays given as percentage or elapsed time were converted to working time");
    }

    static QString shortList(const QStringList &l)
    {
        const QString s = l.mid(0, 5).join(QStringLiteral(", "));
        return l.size() > 5 ? tr("%1 and %2 more").arg(s).arg(l.size() - 5) : s;
    }

    void assignments(const Node &root, const QHash<int, QString> &taskIds, const QHash<int, QString> &resourceIds)
    {
        QHash<QString, int> row;
        for (int i = 0; i < p.tasks.size(); ++i) row.insert(p.tasks[i].id, i);
        QSet<QString> logged;
        for (const Node *n : root.list("Assignments", "Assignment")) {
            const int i = row.value(taskIds.value(n->num("TaskUID", -1)), -1);
            if (i < 0) continue;
            Task &t = p.tasks[i];
            const QString id = resourceIds.value(n->num("ResourceUID", -1));
            const int ri = p.resourceIndex(id);
            const double work = minutesOf(n->str("Work")), actual = minutesOf(n->str("ActualWork"));
            if (ri >= 0) {
                Assignment a{id, n->real("Units", 1)};
                const ResourceType type = p.resources[ri].type;
                if (type == ResourceType::Cost) a.units = n->real("Cost") / 100;
                else if (type == ResourceType::Material && n->has("HasFixedRateUnits") && !n->flag("HasFixedRateUnits")) a.units = work / 60;
                else if (type == ResourceType::Work && work > 0 && t.duration > 0 && std::abs(work / t.duration - a.units) > 0.02 * a.units)
                    a.units = work / t.duration; // uneven assignments: keep the hours
                t.assignments.append(a);
                if (type != ResourceType::Work) continue;
            }
            if (actual <= 0) continue;
            QMap<QDate, double> perDay;
            double sum = 0;
            for (const Node *d : n->all("TimephasedData"))
                if (d->num("Type") == 2 && d->date("Start").isValid()) // actual work
                    if (const double v = minutesOf(d->str("Value")); v > 0) {
                        perDay[d->date("Start")] += v;
                        sum += v;
                    }
            if (std::abs(sum - actual) > 1) { // no usable daily figures: one entry
                Minutes at = n->time("ActualStart");
                if (at == kNoTime) at = t.actualStart != kNoTime ? t.actualStart : fileStart.value(t.id);
                perDay = {{at == kNoTime ? p.start : dateOf(at), actual}};
            }
            for (auto it = perDay.cbegin(); it != perDay.cend(); ++it)
                t.log.append({newId(), ri >= 0 ? id : QString(), it.key(), qRound64(*it), tr("Imported from Microsoft Project")});
        }
    }

    // Project lets tasks start before the project itself, and levelling moves tasks without leaving a constraint.
    void keepStarts()
    {
        QDate first = p.start;
        QVector<int> leaves;
        for (int i = 0; i < p.tasks.size(); ++i) {
            const Minutes t = fileStart.value(p.tasks[i].id);
            if (p.hasChildren(i) || t == kNoTime) continue;
            leaves << i;
            if (!first.isValid() || dateOf(t) < first) first = dateOf(t);
        }
        const bool moved = p.start.isValid() && first < p.start;
        QStringList pinned;
        for (int i : std::as_const(leaves)) {
            Task &t = p.tasks[i];
            const bool delayed = levelled.contains(t.id) || (moved && t.links.isEmpty());
            if (!delayed || t.manual || t.constraint != Constraint::ASAP || t.actualStart != kNoTime) continue;
            t.constraint = Constraint::SNET;
            t.constraintDate = dateOf(fileStart[t.id]);
            if (levelled.contains(t.id)) pinned << t.name;
        }
        if (moved) r.notes << tr("Some tasks start before the project start date %1, which was moved to %2").arg(formatDate(p.start), formatDate(first));
        p.start = first;
        if (!pinned.isEmpty()) r.notes << tr("Tasks delayed by resource levelling keep their date through a \"start no earlier than\" constraint: %1").arg(shortList(pinned));
    }

    // Our scheduler is not a clone of Microsoft's: tell which tasks end up on other days.
    void compareDates()
    {
        const Schedule s = computeSchedule(p);
        QStringList diff;
        int leaves = 0;
        for (int i = 0; i < p.tasks.size(); ++i) {
            const QString &id = p.tasks[i].id;
            if (s.tasks[i].summary || fileStart.value(id) == kNoTime || fileFinish.value(id) == kNoTime) continue;
            ++leaves;
            const WorkTime w = taskWorkTime(p, p.tasks[i]); // 8:00 may stand for the evening before
            const bool span = w.isValid() && s.tasks[i].duration > 0;
            const QDate a = dateOf(span ? w.nextWork(fileStart[id]) : fileStart[id]), b = dateOf(span ? w.prevWork(fileFinish[id]) : fileFinish[id]), c = dateOf(s.tasks[i].start), d = dateOf(s.tasks[i].finish);
            if (a != c || b != d)
                diff << tr("%1 (%2 – %3 instead of %4 – %5)").arg(p.tasks[i].name, formatDate(c), formatDate(d), formatDate(a), formatDate(b));
        }
        if (!diff.isEmpty())
            r.notes << tr("%1 of %2 tasks have other dates than in Microsoft Project, for example because of split tasks or the working hours of single resources: %3")
                           .arg(diff.size()).arg(leaves).arg(shortList(diff));
    }

    void run(const Node &root)
    {
        QString name = root.str("Title").trimmed();
        if (name.isEmpty()) {
            name = root.str("Name").trimmed();
            for (const char *ext : {".xml", ".mpp"})
                if (name.endsWith(QLatin1String(ext), Qt::CaseInsensitive)) name.chop(4);
        }
        p.name = name.isEmpty() ? tr("Imported project") : name;
        p.manager = root.str("Manager");
        p.start = root.date("StartDate");
        p.statusDate = root.date("StatusDate");
        if (root.has("CurrencySymbol")) p.currency = root.str("CurrencySymbol");
        p.minutesPerDay = qBound(1, root.num("MinutesPerDay", 480), 1440);
        p.daysPerWeek = qBound(1, qRound(double(root.num("MinutesPerWeek", 2400)) / p.minutesPerDay), 7);
        p.daysPerMonth = qBound(1, root.num("DaysPerMonth", 20), 31);
        if (root.has("ScheduleFromStart") && !root.flag("ScheduleFromStart"))
            r.notes << tr("The project was scheduled backwards from its finish date; here it is scheduled from its start date");
        QHash<int, QString> resourceIds, taskIds;
        calendars(root);
        resources(root, resourceIds);
        tasks(root, taskIds);
        assignments(root, taskIds, resourceIds);
        r.notes += p.normalize();
        keepStarts();
        compareDates();
        r.ok = true;
    }
};

} // namespace

ImportResult importXml(const QByteArray &data)
{
    Importer im;
    if (data.startsWith(kOle)) {
        im.r.error = tr("This is a binary Microsoft Project file (.mpp). Its format is not public, so it cannot be read directly.\n\n"
                        "Open it in Microsoft Project, choose File → Save As, select the type \"XML Format (*.xml)\" and open the XML file here. "
                        "Without Microsoft Project, the free program ProjectLibre can also open .mpp files and save them as XML.");
        return im.r;
    }
    QXmlStreamReader x(data);
    if (!x.readNextStartElement() || x.name() != QLatin1String("Project") || !data.left(4096).contains(kNamespace)) {
        im.r.error = tr("This is not a Microsoft Project XML file.");
        return im.r;
    }
    const Node root = readNode(x);
    if (x.hasError()) {
        im.r.error = tr("The Microsoft Project file is damaged: %1 (line %2)").arg(x.errorString()).arg(x.lineNumber());
        return im.r;
    }
    im.run(root);
    return im.r;
}

// ---------------------------------------------------------------- writing

namespace {

struct Exporter {
    const Project &p;
    const Schedule &s;
    QXmlStreamWriter x;

    void put(const char *n, const QString &v)
    {
        QString clean;
        for (const QChar c : v) if (c >= u' ' || c == u'\n' || c == u'\t') clean += c;
        x.writeTextElement(QLatin1String(n), clean);
    }
    void put(const char *n, qint64 v) { put(n, QString::number(v)); }
    void put(const char *n, int v) { put(n, qint64(v)); }
    void put(const char *n, bool v) { put(n, QString::fromLatin1(v ? "1" : "0")); }
    void putReal(const char *n, double v) { put(n, QString::number(v, 'g', 10)); }
    void putMoney(const char *n, double v) { put(n, qRound64(v * 100)); }
    void putTime(const char *n, Minutes t) { if (t != kNoTime) put(n, toIso(t) + QStringLiteral(":00")); }
    void putSpan(const char *n, double minutes)
    {
        const qint64 sec = qRound64(qMax(0.0, minutes) * 60);
        put(n, QStringLiteral("PT%1H%2M%3S").arg(sec / 3600).arg(sec / 60 % 60).arg(sec % 60));
    }
    void open(const char *n) { x.writeStartElement(QLatin1String(n)); }
    void close() { x.writeEndElement(); }

    void hours(const DayHours &h)
    {
        open("WorkingTimes");
        for (const Interval &i : h) {
            const auto t = [](int m) { m %= kDay; return QStringLiteral("%1:%2:00").arg(m / 60, 2, 10, QChar('0')).arg(m % 60, 2, 10, QChar('0')); };
            open("WorkingTime");
            put("FromTime", t(i.from));
            put("ToTime", t(i.to));
            close();
        }
        close();
    }

    void exceptions(const QVector<CalendarException> &list, const Calendar &c)
    {
        if (list.isEmpty()) return;
        const int lastYear = dateOf(s.total.finish).year() + 5;
        open("Exceptions");
        for (const CalendarException &e : list) {
            const QDate end = e.to.isValid() && e.to >= e.from ? e.to : e.from;
            const auto write = [&](const QDate &a, const QDate &b, int count, bool yearly) {
                open("Exception");
                put("EnteredByOccurrences", false);
                open("TimePeriod");
                put("FromDate", a.toString(Qt::ISODate) + QStringLiteral("T00:00:00"));
                put("ToDate", b.toString(Qt::ISODate) + QStringLiteral("T23:59:00"));
                close();
                put("Occurrences", count);
                put("Name", e.name);
                put("Type", yearly ? 2 : 1);
                if (yearly) {
                    put("Month", a.month() - 1);
                    put("MonthDay", a.day());
                }
                put("DayWorking", e.working);
                if (e.working) {
                    Calendar k = c;
                    k.exceptions = {e};
                    hours(k.hoursOn(a));
                }
                close();
            };
            if (!e.yearly) {
                write(e.from, end, int(e.from.daysTo(end)) + 1, false);
                continue;
            }
            for (QDate d = e.from; d <= end; d = d.addDays(1)) { // yearly exceptions of Project last one day
                const int n = qBound(2, lastYear - d.year() + 1, 100);
                write(d, d.addYears(n - 1), n, true);
            }
        }
        close();
    }

    int calendarUid(const QString &id) const
    {
        for (int i = 0; i < p.calendars.size(); ++i) if (p.calendars[i].id == id) return i + 1;
        return -1;
    }
    int resourceCalendarUid(int r) const { return int(p.calendars.size()) + r + 1; }

    void calendars()
    {
        open("Calendars");
        for (int i = 0; i < p.calendars.size(); ++i) {
            const Calendar &c = p.calendars[i];
            open("Calendar");
            put("UID", i + 1);
            put("Name", c.name);
            put("IsBaseCalendar", true);
            put("BaseCalendarUID", -1);
            open("WeekDays");
            for (int type = 1; type <= 7; ++type) { // Sunday first
                const DayHours h = c.week.value((type + 5) % 7);
                open("WeekDay");
                put("DayType", type);
                put("DayWorking", !h.isEmpty());
                if (!h.isEmpty()) hours(h);
                close();
            }
            close();
            exceptions(c.exceptions, c);
            close();
        }
        for (int r = 0; r < p.resources.size(); ++r) {
            if (p.resources[r].type != ResourceType::Work) continue;
            const Calendar *c = p.findCalendar(p.resources[r].calendar);
            if (!c) c = &p.baseCalendar();
            open("Calendar");
            put("UID", resourceCalendarUid(r));
            put("Name", p.resources[r].name);
            put("IsBaseCalendar", false);
            put("BaseCalendarUID", calendarUid(c->id));
            exceptions(p.resources[r].daysOff, *c);
            close();
        }
        close();
    }

    // What a resource does in a task, with work = actual + remaining as Project wants it.
    struct Use { int task, resource; double units, actual, remaining, actualCost, remainingCost; };
    struct Sum { double actual = 0, remaining = 0, actualCost = 0, remainingCost = 0; };
    QVector<Use> m_uses;
    QVector<Sum> m_sums; // per task, rolled up into the summary tasks

    void prepare()
    {
        m_sums.resize(p.tasks.size());
        for (int i = 0; i < p.tasks.size(); ++i) {
            const Task &t = p.tasks[i];
            if (s.tasks[i].summary) {
                m_sums[i].actualCost += t.fixedCost * s.tasks[i].percent / 100;
                m_sums[i].remainingCost += t.fixedCost * (100 - s.tasks[i].percent) / 100;
                continue;
            }
            const double done = t.percent / 100.0;
            m_sums[i].actualCost = t.fixedCost * done;
            m_sums[i].remainingCost = t.fixedCost * (1 - done);
            QVector<Assignment> list = t.assignments;
            for (const WorkLog &l : t.log) // hours of people who are not assigned
                if (std::none_of(list.begin(), list.end(), [&](const Assignment &a) { return a.resource == l.resource; })) list.append({l.resource, 0});
            for (const Assignment &a : std::as_const(list)) {
                const int row = p.resourceIndex(a.resource);
                const Resource none, &res = row < 0 ? none : p.resources[row];
                Use u{i, row, a.units > 0 ? a.units : 1, 0, 0, 0, 0};
                if (res.type == ResourceType::Cost) {
                    u.units = 1;
                    u.actualCost = a.units * done;
                    u.remainingCost = a.units * (1 - done);
                } else {
                    // Without a time sheet the hours follow from the progress. Quantities of material are written as hours.
                    const double planned = res.type == ResourceType::Material ? a.units * 60 : t.duration * a.units;
                    u.remaining = planned * (1 - done);
                    u.actual = planned - u.remaining;
                    if (res.type == ResourceType::Work && !t.log.isEmpty()) {
                        u.actual = 0;
                        for (const WorkLog &l : t.log) if (l.resource == a.resource) u.actual += l.minutes;
                        u.actual = qMax(0.0, u.actual);
                    }
                    const double perMinute = res.rate / 60;
                    u.actualCost = u.actual * perMinute + (u.actual > 0 ? res.costPerUse : 0);
                    u.remainingCost = u.remaining * perMinute + (u.actual > 0 || a.units <= 0 ? 0 : res.costPerUse);
                }
                if (res.type == ResourceType::Work) {
                    m_sums[i].actual += u.actual;
                    m_sums[i].remaining += u.remaining;
                }
                m_sums[i].actualCost += u.actualCost;
                m_sums[i].remainingCost += u.remainingCost;
                m_uses.append(u);
            }
        }
        for (int i = p.tasks.size() - 1; i >= 0; --i) // children come after their parents
            if (const int up = p.taskIndex(p.tasks[i].parent); up >= 0) {
                m_sums[up].actual += m_sums[i].actual;
                m_sums[up].remaining += m_sums[i].remaining;
                m_sums[up].actualCost += m_sums[i].actualCost;
                m_sums[up].remainingCost += m_sums[i].remainingCost;
            }
    }

    void tasks()
    {
        open("Tasks");
        for (int i = 0; i < p.tasks.size(); ++i) {
            const Task &t = p.tasks[i];
            const TaskCalc &c = s.tasks[i];
            const WorkTime w = taskWorkTime(p, t);
            const int percent = qRound(c.percent);
            open("Task");
            put("UID", i + 1);
            put("ID", i + 1);
            put("Name", t.name);
            put("Active", true);
            put("Manual", t.manual && !c.summary);
            put("Type", 1); // fixed duration
            put("IsNull", false);
            put("WBS", c.wbs);
            put("OutlineNumber", c.wbs.mid(p.wbsPrefix.size()));
            put("OutlineLevel", c.level + 1);
            put("Priority", t.priority);
            putTime("Start", c.start);
            putTime("Finish", c.finish);
            putSpan("Duration", c.duration);
            if (t.manual && !c.summary) {
                putTime("ManualStart", c.start);
                putTime("ManualFinish", c.finish);
                putSpan("ManualDuration", c.duration);
            }
            put("DurationFormat", 7); // days
            putSpan("Work", m_sums[i].actual + m_sums[i].remaining);
            put("EffortDriven", false);
            put("Estimated", false);
            put("Milestone", c.milestone && !c.summary);
            put("Summary", c.summary);
            putMoney("FixedCost", t.fixedCost);
            put("FixedCostAccrual", 3); // prorated, as here
            put("PercentComplete", percent);
            putMoney("Cost", m_sums[i].actualCost + m_sums[i].remainingCost);
            if (!c.summary) {
                if (percent > 0 || t.actualStart != kNoTime) putTime("ActualStart", c.start);
                if (percent == 100) putTime("ActualFinish", c.finish);
            }
            putSpan("ActualDuration", c.duration * percent / 100.0);
            putMoney("ActualCost", m_sums[i].actualCost);
            putSpan("ActualWork", m_sums[i].actual);
            putSpan("RemainingDuration", c.duration * (100 - percent) / 100.0);
            putMoney("RemainingCost", m_sums[i].remainingCost);
            putSpan("RemainingWork", m_sums[i].remaining);
            put("ConstraintType", c.summary ? 0 : codeOf(kConstraints, t.constraint));
            put("CalendarUID", c.summary ? -1 : calendarUid(t.calendar));
            if (!c.summary && t.constraint > Constraint::ALAP && t.constraintDate.isValid()) {
                const bool atEnd = t.constraint == Constraint::FNET || t.constraint == Constraint::FNLT || t.constraint == Constraint::MFO;
                putTime("ConstraintDate", atEnd ? w.dayEnd(t.constraintDate) : w.dayStart(t.constraintDate));
            }
            if (t.deadline.isValid()) putTime("Deadline", toMinutes(t.deadline, s.time.hours(t.deadline).isEmpty() ? 17 * 60 : s.time.hours(t.deadline).last().to % kDay));
            if (!t.notes.isEmpty()) put("Notes", t.notes);
            for (const Link &l : t.links) {
                const int pred = p.taskIndex(l.pred);
                if (pred < 0) continue;
                open("PredecessorLink");
                put("PredecessorUID", pred + 1);
                put("Type", codeOf(kLinkTypes, l.type));
                put("CrossProject", false);
                put("LinkLag", l.lag * 10);
                put("LagFormat", 7);
                close();
            }
            if (t.baseline.isSet()) {
                open("Baseline");
                put("Number", 0);
                putTime("Start", t.baseline.start);
                putTime("Finish", t.baseline.finish);
                putSpan("Duration", t.baseline.duration);
                put("DurationFormat", 7);
                putSpan("Work", t.baseline.work);
                putMoney("Cost", t.baseline.cost);
                close();
            }
            close();
        }
        close();
    }

    void resources()
    {
        open("Resources");
        for (int i = 0; i < p.resources.size(); ++i) {
            const Resource &r = p.resources[i];
            const bool work = r.type == ResourceType::Work;
            open("Resource");
            put("UID", i + 1);
            put("ID", i + 1);
            put("Name", r.name);
            put("Type", work ? 1 : 0); // costs are marked by IsCostResource
            put("IsNull", false);
            if (!r.initials.isEmpty()) put("Initials", r.initials);
            if (!r.group.isEmpty()) put("Group", r.group);
            if (!r.email.isEmpty()) put("EmailAddress", r.email);
            if (work) putReal("MaxUnits", r.maxUnits);
            put("AccrueAt", 3);
            if (r.type != ResourceType::Cost) {
                putReal("StandardRate", r.rate);
                put("StandardRateFormat", work ? 2 : 8); // per hour / per unit
                putMoney("CostPerUse", r.costPerUse);
            }
            if (work) put("CalendarUID", resourceCalendarUid(i));
            put("IsCostResource", r.type == ResourceType::Cost);
            close();
        }
        close();
    }

    void assignments()
    {
        open("Assignments");
        for (int i = 0; i < m_uses.size(); ++i) {
            const Use &u = m_uses[i];
            const TaskCalc &c = s.tasks[u.task];
            const ResourceType type = u.resource < 0 ? ResourceType::Work : p.resources[u.resource].type;
            open("Assignment");
            put("UID", i + 1);
            put("TaskUID", u.task + 1);
            put("ResourceUID", u.resource < 0 ? -65535 : u.resource + 1);
            putMoney("ActualCost", u.actualCost);
            if (p.tasks[u.task].percent == 100) putTime("ActualFinish", c.finish);
            if (u.actual > 0) putTime("ActualStart", c.start);
            putSpan("ActualWork", u.actual);
            putMoney("Cost", u.actualCost + u.remainingCost);
            putTime("Finish", c.finish);
            put("HasFixedRateUnits", true);
            put("FixedMaterial", type == ResourceType::Material);
            putMoney("RemainingCost", u.remainingCost);
            putSpan("RemainingWork", u.remaining);
            putTime("Start", c.start);
            putReal("Units", u.units);
            putSpan("Work", u.actual + u.remaining);
            close();
        }
        close();
    }

    void run()
    {
        x.setAutoFormatting(true);
        x.setAutoFormattingIndent(1);
        x.writeStartDocument(QStringLiteral("1.0"), true);
        open("Project");
        x.writeDefaultNamespace(QLatin1String(kNamespace));
        put("SaveVersion", 14);
        put("Name", p.name + QStringLiteral(".xml"));
        put("Title", p.name);
        if (!p.manager.isEmpty()) put("Manager", p.manager);
        put("ScheduleFromStart", true);
        putTime("StartDate", s.time.dayStart(p.start));
        putTime("FinishDate", s.total.finish);
        put("CurrencyDigits", 2);
        put("CurrencySymbol", p.currency);
        static const QHash<QString, QString> codes{{"€", "EUR"}, {"$", "USD"}, {"£", "GBP"}, {"¥", "JPY"}, {"CHF", "CHF"}, {"EUR", "EUR"}, {"USD", "USD"}, {"GBP", "GBP"}};
        put("CurrencyCode", codes.value(p.currency, QStringLiteral("EUR")));
        put("CurrencySymbolPosition", 3); // after the amount, with a space
        put("CalendarUID", calendarUid(p.baseCalendar().id));
        put("MinutesPerDay", p.minutesPerDay);
        put("MinutesPerWeek", p.minutesPerDay * p.daysPerWeek);
        put("DaysPerMonth", p.daysPerMonth);
        put("DefaultTaskType", 1);
        put("DurationFormat", 7);
        put("WorkFormat", 2);
        put("HonorConstraints", true);
        put("NewTasksEffortDriven", false);
        put("NewTasksEstimated", false);
        if (p.statusDate.isValid()) putTime("StatusDate", toMinutes(p.statusDate, 8 * 60));
        prepare();
        calendars();
        tasks();
        resources();
        assignments();
        x.writeEndDocument();
    }
};

} // namespace

QByteArray exportXml(const Project &p, const Schedule &s)
{
    QByteArray out;
    Exporter e{p, s, QXmlStreamWriter(&out), {}, {}};
    e.run();
    return out;
}

} // namespace pp::mspdi
