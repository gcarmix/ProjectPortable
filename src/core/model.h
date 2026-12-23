#pragma once
#include "worktime.h"
#include <QJsonObject>
#include <QStringList>

namespace pp {

constexpr int kFormatVersion = 1;

QString newId();

enum class LinkType { FS, SS, FF, SF };
enum class Constraint { ASAP, ALAP, SNET, SNLT, FNET, FNLT, MSO, MFO };
enum class ResourceType { Work, Material, Cost };

struct Link {
    QString pred;
    LinkType type = LinkType::FS;
    qint64 lag = 0; // working minutes, negative = lead
    bool operator==(const Link &) const = default;
};

struct Assignment {
    QString resource;
    double units = 1.0; // 1.0 = 100 % for work, quantity for material, amount for cost resources
    bool operator==(const Assignment &) const = default;
};

// One time sheet entry: work that was really spent on a task.
struct WorkLog {
    QString id, resource; // resource may be empty
    QDate date;
    qint64 minutes = 0;
    QString note;
    bool operator==(const WorkLog &) const = default;
};

struct Baseline {
    Minutes start = kNoTime, finish = kNoTime;
    qint64 duration = 0;
    double work = 0, cost = 0;
    QDate setOn; // when it was stored; unknown in files of version 1.0
    bool isSet() const { return start != kNoTime; }
    bool operator==(const Baseline &) const = default;
};

struct Task {
    QString id, parent, name, notes;
    qint64 duration = 480; // working minutes; 0 = milestone
    bool manual = false;
    Minutes manualStart = kNoTime;
    Constraint constraint = Constraint::ASAP;
    QDate constraintDate, deadline;
    QString calendar;
    int percent = 0;
    Minutes actualStart = kNoTime, actualFinish = kNoTime;
    double fixedCost = 0;
    int priority = 500;
    Baseline baseline;
    QVector<Link> links; // predecessors
    QVector<Assignment> assignments;
    QVector<WorkLog> log;
    bool operator==(const Task &) const = default;
};

struct Resource {
    QString id, name, initials, group, email;
    ResourceType type = ResourceType::Work;
    double maxUnits = 1.0;
    double rate = 0;       // per hour (work) or per unit (material)
    double costPerUse = 0;
    QString calendar;
    QVector<CalendarException> daysOff;
    bool operator==(const Resource &) const = default;
};

struct Project {
    QString name, manager, notes, currency = QStringLiteral("€"), wbsPrefix;
    QDate start = QDate::currentDate(), statusDate; // invalid status date = today
    QString calendar;
    double budget = 0;
    int minutesPerDay = 480, daysPerWeek = 5, daysPerMonth = 20;
    QVector<Calendar> calendars;
    QVector<Resource> resources;
    QVector<Task> tasks; // outline order: parents precede their children

    static Project createNew();

    int taskIndex(const QString &id) const;
    int resourceIndex(const QString &id) const;
    const Calendar *findCalendar(const QString &id) const;
    const Calendar &baseCalendar() const;
    bool hasChildren(int row) const { return row + 1 < tasks.size() && tasks[row + 1].parent == tasks[row].id; }
    int subtreeEnd(int row) const; // one past the last descendant
    bool isAncestor(const QString &ancestor, const QString &id) const;

    // Repairs anything that hand edits or concurrent merges may have broken
    // (orphans, parent loops, dangling references, circular links). Returns a description of the repairs.
    QStringList normalize();
    bool wouldCycle(const QString &pred, const QString &succ) const;

    QJsonObject toJson() const;
    static Project fromJson(const QJsonObject &o);

    // Text conversions used by the editable cells.
    QString formatDuration(qint64 minutes) const;
    static QString formatWork(double minutes);
    bool parseDuration(const QString &text, qint64 *minutes, QChar defaultUnit = 'd') const;
    QString formatLinks(const Task &t) const;
    bool parseLinks(const QString &text, QVector<Link> *links, QString *error) const;

    bool operator==(const Project &) const = default;
};

QString linkTypeName(LinkType t);
QString constraintName(Constraint c);

// Dependency graph with two nodes (entry, exit) for each task, so that links to summary tasks work.
// Returns task-entry (2*i) / task-exit (2*i+1) nodes in topological order; shorter than 2*n on cycles.
struct Graph {
    QVector<QVector<int>> next;
    QVector<int> order;
    explicit Graph(const Project &p);
    bool isAcyclic() const { return order.size() == next.size(); }
};

// Outline operations. All keep `tasks` in outline order.
namespace outline {
int insert(Project &p, int beforeRow, Task t); // new sibling of the task at beforeRow; append if out of range
void insertChild(Project &p, int parentRow, Task t);
void remove(Project &p, const QStringList &ids); // with descendants
bool indent(Project &p, const QStringList &ids);
bool outdent(Project &p, const QStringList &ids);
bool move(Project &p, const QStringList &ids, int direction);
bool reparent(Project &p, const QString &id, const QString &newParent);
}

} // namespace pp
