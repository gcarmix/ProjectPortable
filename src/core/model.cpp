#include "model.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>
#include <QUuid>
#include <algorithm>
#include <functional>

namespace pp {

static QString tr(const char *s) { return QCoreApplication::translate("pp", s); }

QString newId() { return QUuid::createUuid().toString(QUuid::Id128).left(16); }

static const QStringList kLinks{"FS", "SS", "FF", "SF"};
static const QStringList kConstraints{"ASAP", "ALAP", "SNET", "SNLT", "FNET", "FNLT", "MSO", "MFO"};
static const QStringList kResTypes{"work", "material", "cost"};

QString linkTypeName(LinkType t) { return kLinks[int(t)]; }

QString constraintName(Constraint c)
{
    switch (c) {
    case Constraint::ASAP: return tr("As soon as possible");
    case Constraint::ALAP: return tr("As late as possible");
    case Constraint::SNET: return tr("Start no earlier than");
    case Constraint::SNLT: return tr("Start no later than");
    case Constraint::FNET: return tr("Finish no earlier than");
    case Constraint::FNLT: return tr("Finish no later than");
    case Constraint::MSO: return tr("Must start on");
    case Constraint::MFO: return tr("Must finish on");
    }
    return {};
}

Project Project::createNew()
{
    Project p;
    p.name = tr("New project");
    Calendar c;
    c.id = newId();
    c.name = tr("Standard");
    p.calendar = c.id;
    p.calendars.append(c);
    return p;
}

int Project::taskIndex(const QString &id) const
{
    for (int i = 0; i < tasks.size(); ++i)
        if (tasks[i].id == id) return i;
    return -1;
}

int Project::resourceIndex(const QString &id) const
{
    for (int i = 0; i < resources.size(); ++i)
        if (resources[i].id == id) return i;
    return -1;
}

const Calendar *Project::findCalendar(const QString &id) const
{
    for (const Calendar &c : calendars)
        if (c.id == id) return &c;
    return nullptr;
}

const Calendar &Project::baseCalendar() const
{
    static const Calendar fallback;
    if (const Calendar *c = findCalendar(calendar)) return *c;
    return calendars.isEmpty() ? fallback : calendars.first();
}

bool Project::isAncestor(const QString &ancestor, const QString &id) const
{
    int i = taskIndex(id);
    for (int guard = 0; i >= 0 && guard <= tasks.size(); ++guard) {
        const QString &par = tasks[i].parent;
        if (par.isEmpty()) return false;
        if (par == ancestor) return true;
        i = taskIndex(par);
    }
    return false;
}

int Project::subtreeEnd(int row) const
{
    QSet<QString> inside{tasks[row].id};
    int e = row + 1;
    while (e < tasks.size() && inside.contains(tasks[e].parent)) inside.insert(tasks[e++].id);
    return e;
}

// ---------------------------------------------------------------- graph

Graph::Graph(const Project &p)
{
    const int n = p.tasks.size();
    next.resize(2 * n);
    QHash<QString, int> idx;
    for (int i = 0; i < n; ++i) idx.insert(p.tasks[i].id, i);
    QVector<int> indeg(2 * n, 0);
    auto edge = [&](int a, int b) { next[a].append(b); ++indeg[b]; };
    for (int i = 0; i < n; ++i) {
        edge(2 * i, 2 * i + 1);
        const int par = idx.value(p.tasks[i].parent, -1);
        if (par >= 0) {
            edge(2 * par, 2 * i);
            edge(2 * i + 1, 2 * par + 1);
        }
        for (const Link &l : p.tasks[i].links) {
            const int pr = idx.value(l.pred, -1);
            if (pr >= 0) edge(2 * pr + 1, 2 * i);
        }
    }
    order.reserve(2 * n);
    for (int i = 0; i < 2 * n; ++i)
        if (!indeg[i]) order.append(i);
    for (int k = 0; k < order.size(); ++k)
        for (int b : std::as_const(next[order[k]]))
            if (!--indeg[b]) order.append(b);
}

bool Project::wouldCycle(const QString &pred, const QString &succ) const
{
    const int a = taskIndex(pred), b = taskIndex(succ);
    if (a < 0 || b < 0 || a == b) return true;
    const Graph g(*this);
    QVector<bool> seen(g.next.size(), false);
    QVector<int> stack{2 * b};
    while (!stack.isEmpty()) {
        const int n = stack.takeLast();
        if (n == 2 * a + 1) return true;
        if (seen[n]) continue;
        seen[n] = true;
        stack += g.next[n];
    }
    return false;
}

// ---------------------------------------------------------------- normalize

template<class T, class Key> static void dedupe(QVector<T> &v, Key key)
{
    QSet<QString> seen;
    v.removeIf([&](const T &x) {
        const QString k = key(x);
        if (k.isEmpty() || seen.contains(k)) return true;
        seen.insert(k);
        return false;
    });
}

QStringList Project::normalize()
{
    QStringList fixes;
    for (Task &t : tasks) if (t.id.isEmpty()) t.id = newId();
    for (Resource &r : resources) if (r.id.isEmpty()) r.id = newId();
    dedupe(tasks, [](const Task &t) { return t.id; });
    dedupe(resources, [](const Resource &r) { return r.id; });
    dedupe(calendars, [](const Calendar &c) { return c.id; });
    if (calendars.isEmpty()) {
        Calendar c;
        c.id = newId();
        c.name = tr("Standard");
        calendars.append(c);
    }
    if (!findCalendar(calendar)) calendar = calendars.first().id;
    if (!start.isValid()) start = QDate::currentDate();
    minutesPerDay = qBound(1, minutesPerDay, 1440);
    daysPerWeek = qBound(1, daysPerWeek, 7);
    daysPerMonth = qBound(1, daysPerMonth, 31);

    // Hierarchy: unknown parents and loops are attached to the top level, then outline order is rebuilt.
    QHash<QString, int> idx;
    for (int i = 0; i < tasks.size(); ++i) idx.insert(tasks[i].id, i);
    for (Task &t : tasks) {
        if (t.parent.isEmpty()) continue;
        if (!idx.contains(t.parent)) {
            fixes << tr("Task \"%1\" lost its summary task and was moved to the top level").arg(t.name);
            t.parent.clear();
            continue;
        }
        QSet<QString> path{t.id};
        for (QString a = t.parent; !a.isEmpty(); a = idx.contains(a) ? tasks[idx.value(a)].parent : QString()) {
            if (path.contains(a)) {
                fixes << tr("Task \"%1\" was nested inside itself and was moved to the top level").arg(t.name);
                t.parent.clear();
                break;
            }
            path.insert(a);
        }
    }
    QHash<QString, QVector<int>> children;
    for (int i = 0; i < tasks.size(); ++i) children[tasks[i].parent].append(i);
    QVector<Task> sorted;
    sorted.reserve(tasks.size());
    QVector<int> stack;
    auto pushChildren = [&](const QString &id) {
        const QVector<int> c = children.value(id);
        for (auto it = c.crbegin(); it != c.crend(); ++it) stack.append(*it);
    };
    pushChildren(QString());
    while (!stack.isEmpty()) {
        const int i = stack.takeLast();
        sorted.append(tasks[i]);
        pushChildren(tasks[i].id);
    }
    tasks = sorted;

    QSet<QString> resIds;
    for (Resource &r : resources) {
        resIds.insert(r.id);
        if (!findCalendar(r.calendar)) r.calendar.clear();
        r.maxUnits = qBound(0.0, r.maxUnits, 1000.0);
    }
    constexpr qint64 maxDur = 10000LL * 1440;
    for (Task &t : tasks) {
        t.percent = qBound(0, t.percent, 100);
        t.duration = qBound<qint64>(0, t.duration, maxDur);
        t.priority = qBound(0, t.priority, 1000);
        if (!findCalendar(t.calendar)) t.calendar.clear();
        if (t.actualStart != kNoTime && t.actualFinish != kNoTime && t.actualFinish < t.actualStart) t.actualFinish = t.actualStart;
        dedupe(t.assignments, [](const Assignment &a) { return a.resource; });
        t.assignments.removeIf([&](const Assignment &a) { return !resIds.contains(a.resource); });
        dedupe(t.links, [](const Link &l) { return l.pred; });
        t.links.removeIf([&](const Link &l) { return l.pred == t.id || !idx.contains(l.pred); });
        for (Link &l : t.links) l.lag = qBound(-maxDur, l.lag, maxDur);
        for (WorkLog &w : t.log) {
            if (w.id.isEmpty()) w.id = newId();
            if (!resIds.contains(w.resource)) w.resource.clear();
        }
    }

    // Circular links: follow the unresolved part of the graph until a cycle closes, cut a link on it, repeat.
    for (;;) {
        const Graph g(*this);
        if (g.isAcyclic()) break;
        QVector<int> color(g.next.size(), 0), path;
        std::function<bool(int)> dfs = [&](int n) {
            color[n] = 1;
            path.append(n);
            for (int m : g.next[n]) {
                if (color[m] == 1) {
                    path.append(m);
                    return true;
                }
                if (!color[m] && dfs(m)) return true;
            }
            color[n] = 2;
            path.removeLast();
            return false;
        };
        for (int i = 0; i < g.next.size(); ++i)
            if (!color[i] && dfs(i)) break;
        const int first = path.indexOf(path.last());
        bool cut = false;
        for (int k = path.size() - 1; k > first && !cut; --k) {
            const int a = path[k - 1], b = path[k];
            if (a % 2 == 0 || b % 2 == 1) continue; // only links go from an exit to an entry node
            Task &succ = tasks[b / 2];
            const QString pred = tasks[a / 2].id;
            cut = succ.links.removeIf([&](const Link &l) { return l.pred == pred; }) > 0;
            if (cut) fixes << tr("Removed the circular link from \"%1\" to \"%2\"").arg(tasks[a / 2].name, succ.name);
        }
        if (!cut) break;
    }
    return fixes;
}

// ---------------------------------------------------------------- JSON

static QString dateStr(const QDate &d) { return d.toString(Qt::ISODate); }
static QDate dateVal(const QJsonValue &v) { return QDate::fromString(v.toString(), Qt::ISODate); }
static void put(QJsonObject &o, const char *k, const QString &s) { if (!s.isEmpty()) o[QLatin1String(k)] = s; }
template<class E> static E enumVal(const QStringList &names, const QJsonValue &v) { return E(qMax<qsizetype>(0, names.indexOf(v.toString()))); }

static QJsonArray exceptionsJson(const QVector<CalendarException> &v)
{
    QJsonArray a;
    for (const CalendarException &e : v)
        a.append(QJsonObject{{"id", e.id}, {"name", e.name}, {"from", dateStr(e.from)},
                             {"to", dateStr(e.to.isValid() ? e.to : e.from)}, {"working", e.working}, {"yearly", e.yearly}});
    return a;
}

static QVector<CalendarException> exceptionsFrom(const QJsonValue &v)
{
    QVector<CalendarException> r;
    for (const QJsonValue &x : v.toArray()) {
        CalendarException e;
        e.id = x["id"].toString();
        if (e.id.isEmpty()) e.id = newId();
        e.name = x["name"].toString();
        e.from = dateVal(x["from"]);
        e.to = dateVal(x["to"]);
        e.working = x["working"].toBool();
        e.yearly = x["yearly"].toBool();
        if (e.from.isValid()) r.append(e);
    }
    return r;
}

static QString hm(int m) { return QStringLiteral("%1:%2").arg(m / 60, 2, 10, QChar('0')).arg(m % 60, 2, 10, QChar('0')); }
static int fromHm(const QString &s) { return qBound(0, s.section(':', 0, 0).toInt() * 60 + s.section(':', 1, 1).toInt(), 1440); }

QJsonObject Project::toJson() const
{
    QJsonObject info{{"name", name}, {"start", dateStr(start)}, {"currency", currency}, {"calendar", calendar},
                     {"budget", budget}, {"minutesPerDay", minutesPerDay}, {"daysPerWeek", daysPerWeek}, {"daysPerMonth", daysPerMonth}};
    put(info, "manager", manager);
    put(info, "notes", notes);
    put(info, "wbsPrefix", wbsPrefix);
    put(info, "statusDate", dateStr(statusDate));

    QJsonArray cals, res, ts;
    for (const Calendar &c : calendars) {
        QJsonArray week;
        for (int i = 0; i < 7; ++i) {
            QJsonArray day;
            for (const Interval &h : c.week.value(i)) day.append(hm(h.from) + '-' + hm(h.to));
            week.append(day);
        }
        cals.append(QJsonObject{{"id", c.id}, {"name", c.name}, {"week", week}, {"exceptions", exceptionsJson(c.exceptions)}});
    }
    for (const Resource &r : resources) {
        QJsonObject o{{"id", r.id}, {"name", r.name}, {"type", kResTypes[int(r.type)]}, {"maxUnits", r.maxUnits},
                      {"rate", r.rate}, {"costPerUse", r.costPerUse}};
        put(o, "initials", r.initials);
        put(o, "group", r.group);
        put(o, "email", r.email);
        put(o, "calendar", r.calendar);
        if (!r.daysOff.isEmpty()) o["daysOff"] = exceptionsJson(r.daysOff);
        res.append(o);
    }
    for (const Task &t : tasks) {
        QJsonObject o{{"id", t.id}, {"name", t.name}, {"duration", t.duration}, {"percent", t.percent}};
        put(o, "parent", t.parent);
        put(o, "notes", t.notes);
        if (t.manual) o["manual"] = true;
        put(o, "manualStart", toIso(t.manualStart));
        if (t.constraint != Constraint::ASAP) o["constraint"] = kConstraints[int(t.constraint)];
        put(o, "constraintDate", dateStr(t.constraintDate));
        put(o, "deadline", dateStr(t.deadline));
        put(o, "calendar", t.calendar);
        put(o, "actualStart", toIso(t.actualStart));
        put(o, "actualFinish", toIso(t.actualFinish));
        if (t.fixedCost != 0) o["fixedCost"] = t.fixedCost;
        if (t.priority != 500) o["priority"] = t.priority;
        if (t.baseline.isSet())
            o["baseline"] = QJsonObject{{"setOn", dateStr(t.baseline.setOn)}, {"start", toIso(t.baseline.start)}, {"finish", toIso(t.baseline.finish)},
                                        {"duration", t.baseline.duration}, {"work", t.baseline.work}, {"cost", t.baseline.cost}};
        QJsonArray links, asg, log;
        for (const Link &l : t.links) links.append(QJsonObject{{"id", l.pred}, {"type", kLinks[int(l.type)]}, {"lag", l.lag}});
        for (const Assignment &a : t.assignments) asg.append(QJsonObject{{"id", a.resource}, {"units", a.units}});
        for (const WorkLog &w : t.log) {
            QJsonObject e{{"id", w.id}, {"date", dateStr(w.date)}, {"minutes", w.minutes}};
            put(e, "resource", w.resource);
            put(e, "note", w.note);
            log.append(e);
        }
        if (!links.isEmpty()) o["predecessors"] = links;
        if (!asg.isEmpty()) o["assignments"] = asg;
        if (!log.isEmpty()) o["workLog"] = log;
        ts.append(o);
    }
    return QJsonObject{{"format", "ProjectPortable"}, {"formatVersion", kFormatVersion}, {"project", info},
                       {"calendars", cals}, {"resources", res}, {"tasks", ts}};
}

Project Project::fromJson(const QJsonObject &o)
{
    Project p;
    const QJsonObject i = o["project"].toObject();
    p.name = i["name"].toString();
    p.manager = i["manager"].toString();
    p.notes = i["notes"].toString();
    p.currency = i["currency"].toString(p.currency);
    p.wbsPrefix = i["wbsPrefix"].toString();
    p.start = dateVal(i["start"]);
    p.statusDate = dateVal(i["statusDate"]);
    p.calendar = i["calendar"].toString();
    p.budget = i["budget"].toDouble();
    p.minutesPerDay = i["minutesPerDay"].toInt(480);
    p.daysPerWeek = i["daysPerWeek"].toInt(5);
    p.daysPerMonth = i["daysPerMonth"].toInt(20);
    for (const QJsonValue &v : o["calendars"].toArray()) {
        Calendar c;
        c.id = v["id"].toString();
        c.name = v["name"].toString();
        const QJsonArray week = v["week"].toArray();
        if (week.size() == 7)
            for (int d = 0; d < 7; ++d) {
                c.week[d].clear();
                for (const QJsonValue &h : week[d].toArray()) {
                    const Interval iv{fromHm(h.toString().section('-', 0, 0)), fromHm(h.toString().section('-', 1, 1))};
                    if (iv.from < iv.to && (c.week[d].isEmpty() || c.week[d].last().to <= iv.from)) c.week[d].append(iv);
                }
            }
        c.exceptions = exceptionsFrom(v["exceptions"]);
        p.calendars.append(c);
    }
    for (const QJsonValue &v : o["resources"].toArray()) {
        Resource r;
        r.id = v["id"].toString();
        r.name = v["name"].toString();
        r.initials = v["initials"].toString();
        r.group = v["group"].toString();
        r.email = v["email"].toString();
        r.type = enumVal<ResourceType>(kResTypes, v["type"]);
        r.maxUnits = v["maxUnits"].toDouble(1);
        r.rate = v["rate"].toDouble();
        r.costPerUse = v["costPerUse"].toDouble();
        r.calendar = v["calendar"].toString();
        r.daysOff = exceptionsFrom(v["daysOff"]);
        p.resources.append(r);
    }
    for (const QJsonValue &v : o["tasks"].toArray()) {
        Task t;
        t.id = v["id"].toString();
        t.parent = v["parent"].toString();
        t.name = v["name"].toString();
        t.notes = v["notes"].toString();
        t.duration = v["duration"].toInteger(480);
        t.manual = v["manual"].toBool();
        t.manualStart = fromIso(v["manualStart"].toString());
        t.constraint = enumVal<Constraint>(kConstraints, v["constraint"]);
        t.constraintDate = dateVal(v["constraintDate"]);
        t.deadline = dateVal(v["deadline"]);
        t.calendar = v["calendar"].toString();
        t.percent = v["percent"].toInt();
        t.actualStart = fromIso(v["actualStart"].toString());
        t.actualFinish = fromIso(v["actualFinish"].toString());
        t.fixedCost = v["fixedCost"].toDouble();
        t.priority = v["priority"].toInt(500);
        const QJsonValue b = v["baseline"];
        t.baseline.start = fromIso(b["start"].toString());
        t.baseline.finish = fromIso(b["finish"].toString());
        t.baseline.duration = b["duration"].toInteger();
        t.baseline.work = b["work"].toDouble();
        t.baseline.cost = b["cost"].toDouble();
        t.baseline.setOn = dateVal(b["setOn"]);
        if (t.baseline.finish == kNoTime) t.baseline = {};
        for (const QJsonValue &l : v["predecessors"].toArray())
            t.links.append({l["id"].toString(), enumVal<LinkType>(kLinks, l["type"]), l["lag"].toInteger()});
        for (const QJsonValue &a : v["assignments"].toArray())
            t.assignments.append({a["id"].toString(), a["units"].toDouble(1)});
        for (const QJsonValue &w : v["workLog"].toArray())
            t.log.append({w["id"].toString(), w["resource"].toString(), dateVal(w["date"]), w["minutes"].toInteger(), w["note"].toString()});
        p.tasks.append(t);
    }
    return p;
}

// ---------------------------------------------------------------- text

static QString num(double v)
{
    QLocale loc;
    loc.setNumberOptions(QLocale::OmitGroupSeparator);
    QString s = loc.toString(v, 'f', 2);
    while (s.endsWith('0')) s.chop(1);
    if (s.endsWith(loc.decimalPoint())) s.chop(loc.decimalPoint().size());
    return s == QLatin1String("-0") ? QStringLiteral("0") : s;
}

QString Project::formatDuration(qint64 m) const
{
    const qint64 a = qAbs(m);
    if (a && a < 60) return tr("%1 min").arg(m);
    if (a && a < minutesPerDay / 4) return tr("%1 h").arg(num(m / 60.0));
    const double d = double(m) / minutesPerDay;
    return qFuzzyCompare(d, 1.0) ? tr("1 day") : tr("%1 days").arg(num(d));
}

QString Project::formatWork(double m) { return tr("%1 h").arg(num(m / 60.0)); }

bool Project::parseDuration(const QString &text, qint64 *minutes, QChar unit) const
{
    static const QRegularExpression re(QStringLiteral("^\\s*([+-]?\\d+(?:[.,]\\d+)?)\\s*([a-z]*)\\??\\s*$"), QRegularExpression::CaseInsensitiveOption);
    const auto m = re.match(text);
    if (!m.hasMatch()) return false;
    double v = m.captured(1).replace(',', '.').toDouble();
    QString u = m.captured(2).toLower();
    if (u.isEmpty()) u = unit;
    if (u.startsWith("mo")) v *= double(minutesPerDay) * daysPerMonth;
    else if (u.startsWith('m')) v *= 1;
    else if (u.startsWith('h')) v *= 60;
    else if (u.startsWith('d') || u.startsWith('g')) v *= minutesPerDay;
    else if (u.startsWith('w') || u.startsWith('s')) v *= double(minutesPerDay) * daysPerWeek;
    else return false;
    if (qAbs(v) > 10000.0 * 1440) return false;
    *minutes = qRound64(v);
    return true;
}

QString Project::formatLinks(const Task &t) const
{
    QStringList out;
    for (const Link &l : t.links) {
        const int i = taskIndex(l.pred);
        if (i < 0) continue;
        QString s = QString::number(i + 1);
        if (l.type != LinkType::FS || l.lag) s += linkTypeName(l.type);
        if (l.lag) s += (l.lag > 0 ? "+" : "") + formatDuration(l.lag);
        out << s;
    }
    return out.join("; ");
}

bool Project::parseLinks(const QString &text, QVector<Link> *links, QString *error) const
{
    static const QRegularExpression re(QStringLiteral("^(\\d+)\\s*(FS|SS|FF|SF)?\\s*([+-].+)?$"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression sep(QStringLiteral(";|,(?!\\d+\\s*(?:m|h|d|g|w|s\\b))"), QRegularExpression::CaseInsensitiveOption);
    links->clear();
    for (const QString &raw : text.split(sep, Qt::SkipEmptyParts)) {
        const QString part = raw.trimmed();
        if (part.isEmpty()) continue;
        const auto m = re.match(part);
        const int row = m.captured(1).toInt() - 1;
        Link l;
        if (!m.hasMatch() || (!m.captured(3).isEmpty() && !parseDuration(m.captured(3), &l.lag))) {
            *error = tr("\"%1\" is not a valid link. Use for example 3, 3FS+2d or 5SS.").arg(part);
            return false;
        }
        if (row < 0 || row >= tasks.size()) {
            *error = tr("There is no task number %1.").arg(m.captured(1));
            return false;
        }
        l.pred = tasks[row].id;
        l.type = LinkType(qMax<qsizetype>(0, kLinks.indexOf(m.captured(2).toUpper())));
        links->append(l);
    }
    return true;
}

// ---------------------------------------------------------------- outline

namespace outline {

int insert(Project &p, int row, Task t)
{
    if (t.id.isEmpty()) t.id = newId();
    if (row < 0 || row >= p.tasks.size()) {
        p.tasks.append(t);
        row = p.tasks.size() - 1;
    } else {
        t.parent = p.tasks[row].parent;
        p.tasks.insert(row, t);
    }
    return row;
}

void insertChild(Project &p, int parentRow, Task t)
{
    if (t.id.isEmpty()) t.id = newId();
    t.parent = p.tasks[parentRow].id;
    p.tasks.insert(p.subtreeEnd(parentRow), t);
}

void remove(Project &p, const QStringList &ids)
{
    QSet<QString> gone(ids.begin(), ids.end());
    for (const Task &t : std::as_const(p.tasks))
        if (gone.contains(t.parent)) gone.insert(t.id); // parents come first, one pass is enough
    p.tasks.removeIf([&](const Task &t) { return gone.contains(t.id); });
    for (Task &t : p.tasks) t.links.removeIf([&](const Link &l) { return gone.contains(l.pred); });
}

// Rows of the given tasks that are not below another selected task.
static QVector<int> topRows(const Project &p, const QStringList &ids)
{
    QVector<int> rows;
    for (const QString &id : ids) {
        const int r = p.taskIndex(id);
        if (r >= 0 && std::none_of(ids.begin(), ids.end(), [&](const QString &a) { return p.isAncestor(a, id); })) rows.append(r);
    }
    std::sort(rows.begin(), rows.end());
    return rows;
}

static int prevSibling(const Project &p, int row)
{
    for (int i = row - 1; i >= 0; --i) {
        if (p.tasks[i].id == p.tasks[row].parent) return -1;
        if (p.tasks[i].parent == p.tasks[row].parent) return i;
    }
    return -1;
}

bool indent(Project &p, const QStringList &ids)
{
    bool any = false;
    for (int r : topRows(p, ids)) {
        const int s = prevSibling(p, r);
        if (s < 0) continue;
        p.tasks[r].parent = p.tasks[s].id;
        any = true;
    }
    return any;
}

bool outdent(Project &p, const QStringList &ids)
{
    bool any = false;
    QVector<int> rows = topRows(p, ids);
    std::reverse(rows.begin(), rows.end());
    for (int r : rows) {
        const QString old = p.tasks[r].parent;
        if (old.isEmpty()) continue;
        // Following siblings become children, so the visual order does not change.
        for (int i = p.subtreeEnd(r); i < p.tasks.size(); ++i)
            if (p.tasks[i].parent == old && !ids.contains(p.tasks[i].id)) p.tasks[i].parent = p.tasks[r].id;
        p.tasks[r].parent = p.tasks[p.taskIndex(old)].parent;
        any = true;
    }
    if (any) p.normalize();
    return any;
}

bool move(Project &p, const QStringList &ids, int dir)
{
    QVector<int> rows = topRows(p, ids);
    QStringList order;
    for (int r : rows) order << p.tasks[r].id;
    if (dir > 0) std::reverse(order.begin(), order.end());
    bool any = false;
    for (const QString &id : order) {
        int r = p.taskIndex(id);
        int first; // start of the upper of the two blocks to be swapped
        if (dir < 0) {
            first = prevSibling(p, r);
            if (first < 0 || ids.contains(p.tasks[first].id)) continue;
        } else {
            first = r;
            r = p.subtreeEnd(r);
            if (r >= p.tasks.size() || p.tasks[r].parent != p.tasks[first].parent || ids.contains(p.tasks[r].id)) continue;
        }
        const int end = p.subtreeEnd(r);
        std::rotate(p.tasks.begin() + first, p.tasks.begin() + r, p.tasks.begin() + end);
        any = true;
    }
    return any;
}

bool reparent(Project &p, const QString &id, const QString &np)
{
    const int r = p.taskIndex(id);
    if (r < 0 || id == np || p.tasks[r].parent == np || p.isAncestor(id, np)) return false;
    Task t = p.tasks[r];
    t.parent = np;
    p.tasks.append(t); // last child after the outline is rebuilt
    p.tasks.removeAt(r);
    p.normalize();
    return true;
}

} // namespace outline
} // namespace pp
