#include "taskmodel.h"
#include <QFont>
#include <QLocale>

namespace pp::ui {

TaskModel::TaskModel(Document *doc, QObject *parent) : QAbstractItemModel(parent), m_doc(doc)
{
    rebuild();
    connect(doc, &Document::changed, this, &TaskModel::sync);
}

void TaskModel::sync()
{
    const auto &tasks = m_doc->project().tasks;
    bool same = tasks.size() == m_ids.size();
    for (int i = 0; same && i < tasks.size(); ++i) same = tasks[i].id == m_ids[i] && tasks[i].parent == m_parents[i];
    if (same) {
        // One range for each parent: dataChanged needs siblings.
        for (int p = 0; p < m_children.size(); ++p)
            if (!m_children[p].isEmpty()) emit dataChanged(indexOf(m_children[p].first(), 0), indexOf(m_children[p].last(), ColumnCount - 1));
        return;
    }
    beginResetModel();
    rebuild();
    endResetModel();
}

void TaskModel::rebuild()
{
    const auto &tasks = m_doc->project().tasks;
    const int n = tasks.size();
    m_ids.clear();
    m_parents.clear();
    m_children = QVector<QVector<int>>(n + 1);
    m_parentRow.fill(-1, n);
    m_rowInParent.fill(0, n);
    QHash<QString, int> idx;
    for (int i = 0; i < n; ++i) {
        m_ids << tasks[i].id;
        m_parents << tasks[i].parent;
        idx.insert(tasks[i].id, i);
        const int p = idx.value(tasks[i].parent, -1);
        m_parentRow[i] = p;
        auto &c = m_children[p < 0 ? n : p];
        m_rowInParent[i] = c.size();
        c.append(i);
    }
}

QModelIndex TaskModel::indexOf(int r, int column) const
{
    if (r < 0 || r >= m_ids.size()) return {};
    return createIndex(m_rowInParent[r], column, quintptr(r));
}

QModelIndex TaskModel::index(int row, int column, const QModelIndex &parent) const
{
    if (row < 0 || column < 0 || column >= ColumnCount) return {};
    const int p = parent.isValid() ? taskRow(parent) : int(m_ids.size());
    if (p < 0) return {};
    const auto &c = m_children[p];
    if (row < c.size()) return createIndex(row, column, quintptr(c[row]));
    if (!parent.isValid() && row == c.size()) return createIndex(row, column, kNew);
    return {};
}

QModelIndex TaskModel::parent(const QModelIndex &i) const
{
    const int r = taskRow(i);
    return r < 0 || r >= m_parentRow.size() || m_parentRow[r] < 0 ? QModelIndex() : indexOf(m_parentRow[r]);
}

int TaskModel::rowCount(const QModelIndex &parent) const
{
    if (!parent.isValid()) return m_children.last().size() + 1;
    if (parent.column() > 0) return 0;
    const int r = taskRow(parent);
    return r < 0 ? 0 : m_children[r].size();
}

QVariant TaskModel::headerData(int c, Qt::Orientation o, int role) const
{
    if (o != Qt::Horizontal || (role != Qt::DisplayRole && role != Qt::ToolTipRole)) return {};
    static const struct { const char *name, *tip; } h[ColumnCount] = {
        {"#", "Task number, used in the Predecessors column"}, {"i", "Status, warnings, constraints and notes"}, {"WBS", "Work breakdown structure code"},
        {"Task name", ""}, {"Duration", "Working time: 3d, 4h, 2w. 0 makes a milestone"}, {"Start", ""}, {"Finish", ""},
        {"Predecessors", "Task numbers, e.g. 3; 5SS; 7FS+2d"}, {"Resources", "e.g. Anna; Bob[50%]"}, {"% done", "Completion status"},
        {"Status", "Compares progress with the plan at the status date"}, {"Expected %", "Progress the plan requires at the status date"},
        {"Baseline start", "Start date in the approved plan"}, {"Baseline finish", "Finish date in the approved plan"}, {"Finish variance", "Delay (or advance, when negative) of the finish compared with the baseline"},
        {"Slack", "How much the task can slip without delaying the project"}, {"Deadline", ""},
        {"Planned time", "Planned duration"}, {"Effective time", "Working time elapsed since the real start"},
        {"Effective start", "When the task really started"}, {"Effective finish", "When the task really finished"},
        {"Planned work", "Hours needed according to the current plan"}, {"Baseline work", ""}, {"Effective work", "Hours really spent (work log). Typing a new total adds a correction dated today"},
        {"Remaining work", ""}, {"Work variance", "Effective + remaining work minus planned work"},
        {"Fixed cost", ""}, {"Planned cost", "Resources + fixed cost"}, {"Baseline cost", ""}, {"Effective cost", "Work log, materials used and fixed cost so far"},
        {"Remaining cost", ""}, {"Cost variance", "Effective + remaining cost minus planned cost"},
        {"Planned value", "Value of the work scheduled up to the status date"}, {"Earned value", "Value of the work completed"},
        {"CPI", "Cost performance: earned value / effective cost. Below 1 is over budget"}, {"SPI", "Schedule performance: earned value / planned value. Below 1 is late"}};
    const char *s = role == Qt::DisplayRole ? h[c].name : *h[c].tip ? h[c].tip : h[c].name;
    return tr(s);
}

Qt::ItemFlags TaskModel::flags(const QModelIndex &i) const
{
    Qt::ItemFlags f = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
    if (isNewRow(i)) return i.column() == Name ? f | Qt::ItemIsEditable : f;
    const int r = taskRow(i);
    if (r < 0) return {};
    const bool leaf = m_children[r].isEmpty();
    switch (i.column()) {
    case Name: case Predecessors: case Deadline: case Percent: case FixedCost:
        return f | Qt::ItemIsEditable;
    case Duration: case Start: case Finish: case Resources: case ActualStart: case ActualFinish: case PlannedWork: case ActualWork: case PlannedDuration:
        return leaf ? f | Qt::ItemIsEditable : f;
    default:
        return f;
    }
}

static QString ratio(double a, double b) { return b > 0 ? QLocale().toString(a / b, 'f', 2) : QString(); }

QVariant TaskModel::data(const QModelIndex &i, int role) const
{
    const int column = i.column();
    if (isNewRow(i)) {
        if (column != Name) return {};
        if (role == Qt::DisplayRole) return tr("Type a new task here…");
        if (role == Qt::ForegroundRole) return QColor("#9a9a9a");
        return role == Qt::EditRole ? QVariant(QString()) : QVariant();
    }
    const int r = taskRow(i);
    const Project &p = m_doc->project();
    const Schedule &s = m_doc->schedule();
    if (r < 0 || r >= p.tasks.size()) return {};
    const Task &t = p.tasks[r];
    const TaskCalc &c = s.tasks[r];
    const bool base = t.baseline.isSet();

    if (role == StatusRole) return int(c.status);
    if (role == Qt::FontRole) {
        if (!c.summary) return {};
        QFont f;
        f.setBold(true);
        return f;
    }
    if (role == Qt::TextAlignmentRole) {
        switch (column) {
        case Name: case Resources: case Predecessors: case StatusCol: case Wbs: return int(Qt::AlignLeft | Qt::AlignVCenter);
        case Number: case Indicator: return int(Qt::AlignCenter);
        default: return int(Qt::AlignRight | Qt::AlignVCenter);
        }
    }
    if (role == Qt::ForegroundRole) {
        if (column == Number) return col::inkSoft;
        const bool bad = (column == WorkVariance && c.forecastWork() > c.work + 0.5) || (column == CostVariance && c.forecastCost() > c.cost + 0.005)
                      || (column == FinishVariance && base && c.finish > t.baseline.finish) || (column == Slack && c.slack < 0)
                      || (column == Cpi && c.actualCost > c.ev + 0.005) || (column == Spi && c.pv > c.ev + 0.005);
        return bad ? QVariant(col::critical) : QVariant();
    }
    if (role == Qt::ToolTipRole) {
        if (column == Indicator) {
            QStringList l{statusText(c)};
            l += c.reasons + c.warnings;
            if (t.manual) l << tr("Manually scheduled");
            if (t.constraint != Constraint::ASAP) l << constraintName(t.constraint) + ' ' + dateText(t.constraintDate);
            if (!t.notes.isEmpty()) l << t.notes;
            return l.join('\n');
        }
        if (column == StatusCol)
            return (QStringList{statusText(c)} + c.reasons + QStringList{tr("Done: %1%, expected at %2: %3%").arg(qRound(c.percent)).arg(dateText(s.statusDate)).arg(qRound(c.expectedPercent))}).join('\n');
        if (column == Name) return t.name;
        return {};
    }
    if (role == Qt::EditRole) {
        switch (column) {
        case Name: return t.name;
        case Percent: return qRound(c.percent);
        case Start: return dateOf(c.start);
        case Finish: return dateOf(c.finish);
        case Deadline: return t.deadline.isValid() ? t.deadline : dateOf(c.finish);
        case ActualStart: return dateOf(t.actualStart != kNoTime ? t.actualStart : c.start);
        case ActualFinish: return dateOf(t.actualFinish != kNoTime ? t.actualFinish : c.finish);
        case FixedCost: return t.fixedCost;
        case Duration: case PlannedDuration: return p.formatDuration(t.duration);
        default: break;
        }
        role = Qt::DisplayRole;
    }
    if (role != Qt::DisplayRole) return {};

    switch (column) {
    case Number: return r + 1;
    case Indicator: return !c.warnings.isEmpty() ? QStringLiteral("⚠") : t.constraintDate.isValid() && t.constraint != Constraint::ASAP ? QStringLiteral("▦")
                         : t.manual ? QStringLiteral("✎") : !t.notes.isEmpty() ? QStringLiteral("≡") : QString();
    case Wbs: return c.wbs;
    case Name: return t.name;
    case Duration: return p.formatDuration(c.duration);
    case PlannedDuration: return p.formatDuration(c.summary ? (base ? t.baseline.duration : c.duration) : t.duration);
    case Start: return dateText(c.start);
    case Finish: return dateText(c.finish);
    case Predecessors: return p.formatLinks(t);
    case Resources: return assignmentsText(p, t);
    case Percent: return QStringLiteral("%1%").arg(qRound(c.percent));
    case StatusCol: return statusText(c);
    case Expected: return QStringLiteral("%1%").arg(qRound(c.expectedPercent));
    case BaselineStart: return base ? dateText(t.baseline.start) : QString();
    case BaselineFinish: return base ? dateText(t.baseline.finish) : s.withBaseline ? tr("not in baseline") : QString();
    case FinishVariance: return base ? p.formatDuration(s.time.between(t.baseline.finish, c.finish)) : QString();
    case Slack: return p.formatDuration(c.slack);
    case Deadline: return dateText(t.deadline);
    case ActualDuration: return c.actualDuration || t.actualStart != kNoTime ? p.formatDuration(c.actualDuration) : QString();
    case ActualStart: return dateText(t.actualStart);
    case ActualFinish: return dateText(t.actualFinish);
    case PlannedWork: return Project::formatWork(c.work);
    case BaselineWork: return base ? Project::formatWork(c.baselineWork) : QString();
    case ActualWork: return Project::formatWork(c.actualWork);
    case RemainingWork: return Project::formatWork(c.remainingWork);
    case WorkVariance: return Project::formatWork(c.forecastWork() - c.work);
    case FixedCost: return moneyText(p, t.fixedCost);
    case Cost: return moneyText(p, c.cost);
    case BaselineCost: return base ? moneyText(p, c.baselineCost) : QString();
    case ActualCost: return moneyText(p, c.actualCost);
    case RemainingCost: return moneyText(p, c.remainingCost);
    case CostVariance: return moneyText(p, c.forecastCost() - c.cost);
    case Pv: return moneyText(p, c.pv);
    case Ev: return moneyText(p, c.ev);
    case Cpi: return ratio(c.ev, c.actualCost);
    case Spi: return ratio(c.ev, c.pv);
    default: return {};
    }
}

bool TaskModel::setData(const QModelIndex &i, const QVariant &v, int role)
{
    if (role != Qt::EditRole) return false;
    const QString text = v.toString().trimmed();
    if (isNewRow(i)) {
        if (text.isEmpty()) return false;
        return m_doc->edit(tr("New task"), [&](Project &p) {
            Task t;
            t.name = text;
            // Continue at the outline level of the last task, like the row above
            if (!p.tasks.isEmpty()) t.parent = p.tasks.last().parent;
            outline::insert(p, -1, t);
        });
    }
    const int r = taskRow(i);
    const Project &cur = m_doc->project();
    if (r < 0 || r >= cur.tasks.size() || v == data(i, Qt::EditRole)) return false;
    const Schedule s = m_doc->schedule();
    const auto fail = [&](const QString &m) { emit error(m); return false; };
    const auto edit = [&](const QString &what, const std::function<void(Project &)> &f) { return m_doc->edit(what, f); };
    const WorkTime w = taskWorkTime(cur, cur.tasks[r]);

    switch (i.column()) {
    case Name:
        return edit(tr("Rename task"), [&](Project &p) { p.tasks[r].name = text; });
    case Duration: case PlannedDuration: {
        qint64 m;
        if (!cur.parseDuration(text, &m) || m < 0) return fail(tr("\"%1\" is not a valid duration. Use for example 3d, 4h or 2w.").arg(text));
        return edit(tr("Change duration"), [&](Project &p) {
            p.tasks[r].duration = m;
            p.tasks[r].actualFinish = kNoTime;
            if (p.tasks[r].percent == 100) p.tasks[r].actualFinish = taskWorkTime(p, p.tasks[r]).add(s.tasks[r].start, m);
        });
    }
    case Start:
        return edit(tr("Change start"), [&](Project &p) { setStartDate(p, r, v.toDate()); });
    case Finish: {
        bool ok = true;
        const bool changed = edit(tr("Change finish"), [&](Project &p) { ok = setFinishDate(p, s, r, v.toDate()); });
        return ok ? changed : fail(tr("The finish date must not be earlier than the start date."));
    }
    case Deadline:
        return edit(tr("Change deadline"), [&](Project &p) { p.tasks[r].deadline = v.toDate(); });
    case ActualStart:
        return edit(tr("Change effective start"), [&](Project &p) { setActualStart(p, r, w.dayStart(v.toDate())); });
    case ActualFinish:
        return edit(tr("Change effective finish"), [&](Project &p) { setActualFinish(p, s, r, w.dayEnd(v.toDate())); });
    case Percent:
        return edit(tr("Update progress"), [&](Project &p) { setPercent(p, s, r, v.toInt()); });
    case FixedCost:
        return edit(tr("Change fixed cost"), [&](Project &p) { p.tasks[r].fixedCost = v.toDouble(); });
    case Predecessors: {
        QVector<Link> links;
        QString err;
        if (!cur.parseLinks(text, &links, &err)) return fail(err);
        Project trial = cur;
        trial.tasks[r].links.clear();
        for (const Link &l : links) {
            if (trial.wouldCycle(l.pred, trial.tasks[r].id))
                return fail(tr("Task %1 cannot be a predecessor here: it would create a circular dependency.").arg(cur.taskIndex(l.pred) + 1));
            trial.tasks[r].links.append(l);
        }
        return edit(tr("Change predecessors"), [&](Project &p) { p.tasks[r].links = links; });
    }
    case Resources: {
        QVector<Assignment> a;
        QString err;
        Project trial = cur;
        if (!parseAssignments(trial, text, &a, &err)) return fail(err);
        return edit(tr("Assign resources"), [&](Project &p) {
            p.resources = trial.resources;
            p.tasks[r].assignments = a;
        });
    }
    case PlannedWork: {
        qint64 m;
        if (!cur.parseDuration(text, &m, 'h') || m < 0) return fail(tr("\"%1\" is not a valid amount of work. Use for example 12h.").arg(text));
        double units = 0;
        for (const Assignment &a : cur.tasks[r].assignments) {
            const int ri = cur.resourceIndex(a.resource);
            if (ri >= 0 && cur.resources[ri].type == ResourceType::Work) units += a.units;
        }
        return edit(tr("Change planned work"), [&](Project &p) { p.tasks[r].duration = qRound64(m / (units > 0 ? units : 1)); });
    }
    case ActualWork: {
        qint64 m;
        if (!cur.parseDuration(text, &m, 'h') || m < 0) return fail(tr("\"%1\" is not a valid amount of work. Use for example 12h.").arg(text));
        const qint64 delta = m - qRound64(s.tasks[r].actualWork);
        if (!delta) return false;
        QStringList workers;
        for (const Assignment &a : cur.tasks[r].assignments) {
            const int ri = cur.resourceIndex(a.resource);
            if (ri >= 0 && cur.resources[ri].type == ResourceType::Work) workers << a.resource;
        }
        if (workers.size() > 1) return fail(tr("Several people work on this task. Open the task (double click) and use the Work log page to enter hours for each of them."));
        return edit(tr("Log work"), [&](Project &p) {
            p.tasks[r].log.append({newId(), workers.value(0), QDate::currentDate(), delta, QString()});
            if (p.tasks[r].actualStart == kNoTime) p.tasks[r].actualStart = s.tasks[r].start;
        });
    }
    default:
        return false;
    }
}

} // namespace pp::ui
