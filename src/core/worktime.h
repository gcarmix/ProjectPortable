#pragma once
#include <QDate>
#include <QHash>
#include <QString>
#include <QVector>

namespace pp {

// All scheduling is done on a time zone free axis: minutes since 1970-01-01 00:00 local wall clock.
using Minutes = qint64;
constexpr Minutes kNoTime = std::numeric_limits<Minutes>::min();
constexpr int kDay = 1440;

Minutes toMinutes(const QDate &d, int minuteOfDay = 0);
QDate dateOf(Minutes t);
int minuteOfDay(Minutes t);
QString toIso(Minutes t);           // "yyyy-MM-ddTHH:mm", empty for kNoTime

// How dates are shown to the user (Qt format, e.g. "dd/MM/yyyy"); empty = as the system does.
// Files always contain ISO dates, so everybody can choose their own format.
void setDateFormat(const QString &format);
QString dateFormat();             // never empty
QString formatDate(const QDate &d);

Minutes fromIso(const QString &s);  // kNoTime when invalid

struct Interval {
    int from = 0, to = 0; // minutes of the day, half open
    bool operator==(const Interval &) const = default;
};
using DayHours = QVector<Interval>;

// A holiday / day off range or, when `working` is set, an extra working range.
struct CalendarException {
    QString id, name;
    QDate from, to;
    bool working = false;
    bool yearly = false; // repeats every year on the same day and month
    bool covers(const QDate &d) const;
    bool operator==(const CalendarException &) const = default;
};

struct Calendar {
    QString id, name;
    QVector<DayHours> week = standardWeek(); // index 0 = Monday
    QVector<CalendarException> exceptions;

    static QVector<DayHours> standardWeek();
    DayHours hoursOn(const QDate &d) const;
    const CalendarException *exceptionOn(const QDate &d) const;
    bool operator==(const Calendar &) const = default;
};

// Working time arithmetic over the intersection of one or more calendars and extra days off.
class WorkTime {
public:
    WorkTime() = default;
    WorkTime(QVector<Calendar> calendars, QVector<CalendarException> extra = {});

    bool isValid() const { return m_valid; } // false when there is no weekly working time at all
    const DayHours &hours(const QDate &d) const;
    int minutesOn(const QDate &d) const;

    Minutes nextWork(Minutes t) const;  // first instant >= t at which work can start
    Minutes prevWork(Minutes t) const;  // last instant <= t at which work can end
    Minutes add(Minutes t, qint64 work) const;       // finish of `work` minutes started at t
    Minutes subtract(Minutes t, qint64 work) const;  // start of `work` minutes ending at t
    Minutes shift(Minutes t, qint64 lag) const { return lag >= 0 ? add(t, lag) : subtract(t, -lag); }
    qint64 between(Minutes a, Minutes b) const;      // signed working minutes
    Minutes dayStart(const QDate &d) const;          // first working minute on or after d
    Minutes dayEnd(const QDate &d) const;            // last working minute on or before d

private:
    const DayHours &hoursIdx(qint64 day) const;
    QVector<Calendar> m_calendars;
    QVector<CalendarException> m_extra;
    bool m_valid = false;
    mutable QHash<qint64, DayHours> m_cache;
};

} // namespace pp
