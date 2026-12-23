#pragma once
#include "model.h"
#include <QMap>

namespace pp {

enum class Status { NotStarted, OnTime, Late, Slipping, Done, DoneLate };

struct TaskCalc {
    Minutes start = 0, finish = 0, lateFinish = 0;
    qint64 duration = 0;       // scheduled working minutes
    qint64 actualDuration = 0; // working minutes since the actual start
    qint64 slack = 0;
    bool critical = false, summary = false, milestone = false;
    int level = 0;
    QString wbs;
    double percent = 0;         // rolled up for summary tasks
    double expectedPercent = 0; // where the task should be at the status date
    double work = 0, actualWork = 0, remainingWork = 0, baselineWork = 0; // minutes
    double cost = 0, actualCost = 0, remainingCost = 0, baselineCost = 0;
    double pv = 0, ev = 0; // earned value analysis; the actual cost is actualCost
    Status status = Status::NotStarted;
    QStringList warnings;
    QStringList reasons;       // why the status is what it is
    bool overDeadline = false; // Slipping: because of the deadline, otherwise because of the baseline

    double forecastWork() const { return actualWork + remainingWork; }
    double forecastCost() const { return actualCost + remainingCost; }
};

QString statusText(const TaskCalc &c);

struct DayLoad {
    double planned = 0, actual = 0; // minutes
};

struct ResourceCalc {
    double work = 0, actualWork = 0, remainingWork = 0;
    double cost = 0, actualCost = 0;
    double peak = 0;           // highest daily load / capacity ratio
    int overloadedDays = 0;
    QMap<QDate, DayLoad> days; // work resources only
    WorkTime time;
    double capacity(const QDate &d, double maxUnits) const { return time.minutesOn(d) * maxUnits; }
};

struct Schedule {
    QVector<TaskCalc> tasks;         // same order as Project::tasks
    QVector<ResourceCalc> resources; // same order as Project::resources
    TaskCalc total;                  // whole project
    WorkTime time;                   // project calendar
    QDate statusDate;
    int withBaseline = 0, withoutBaseline = 0; // tasks, not counting summaries
    QDate baselineDate;                        // when the baseline was last set, if known
};

WorkTime taskWorkTime(const Project &p, const Task &t);
Schedule computeSchedule(const Project &p, const QDate &today = QDate::currentDate());

// Stores the current schedule as the plan of record, for the whole project or only for the given tasks and
// their subtasks. In the second case the summary tasks above them are updated from their subtasks.
void setBaseline(Project &p, const Schedule &s, const QDate &today = QDate::currentDate());
void setBaseline(Project &p, const Schedule &s, const QStringList &ids, const QDate &today = QDate::currentDate());

// Progress updates keep the real dates consistent, on summary tasks they apply to all subtasks.
void setPercent(Project &p, const Schedule &s, int row, int percent);
void setActualStart(Project &p, int row, Minutes t);
void setActualFinish(Project &p, const Schedule &s, int row, Minutes t);
// Moves a task to another day: real start, manual start or a "start no earlier than" constraint.
void setStartDate(Project &p, int row, const QDate &d);
bool setFinishDate(Project &p, const Schedule &s, int row, const QDate &d); // changes the duration

} // namespace pp
