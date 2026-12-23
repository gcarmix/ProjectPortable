#include "worktime.h"
#include <QDateTime>
#include <QLocale>

namespace pp {

static const qint64 kEpoch = QDate(1970, 1, 1).toJulianDay();
static constexpr int kHorizonDays = 40000; // stops searches on calendars blocked by endless days off

static qint64 dayIndex(Minutes t) { return t >= 0 ? t / kDay : -((-t + kDay - 1) / kDay); }

Minutes toMinutes(const QDate &d, int m) { return (d.toJulianDay() - kEpoch) * kDay + m; }
QDate dateOf(Minutes t) { return QDate::fromJulianDay(kEpoch + dayIndex(t)); }
int minuteOfDay(Minutes t) { return int(t - dayIndex(t) * kDay); }

static QString g_dateFormat;

void setDateFormat(const QString &format) { g_dateFormat = format; }
QString dateFormat() { return g_dateFormat.isEmpty() ? QLocale().dateFormat(QLocale::ShortFormat) : g_dateFormat; }
QString formatDate(const QDate &d) { return QLocale().toString(d, dateFormat()); }

QString toIso(Minutes t)
{
    if (t == kNoTime) return {};
    const int m = minuteOfDay(t);
    return dateOf(t).toString(Qt::ISODate) + QStringLiteral("T%1:%2").arg(m / 60, 2, 10, QChar('0')).arg(m % 60, 2, 10, QChar('0'));
}

Minutes fromIso(const QString &s)
{
    const QDate d = QDate::fromString(s.left(10), Qt::ISODate);
    if (!d.isValid()) return kNoTime;
    const QTime t = QTime::fromString(s.mid(11, 5), QStringLiteral("HH:mm"));
    return toMinutes(d, t.isValid() ? t.hour() * 60 + t.minute() : 0);
}

bool CalendarException::covers(const QDate &d) const
{
    if (!from.isValid()) return false;
    const QDate end = to.isValid() && to >= from ? to : from;
    if (!yearly) return d >= from && d <= end;
    if (d < from) return false;
    // Look at the repetitions that began this year or last year (ranges may span New Year).
    const qint64 len = from.daysTo(end);
    for (int y = d.year() - 1; y <= d.year(); ++y) {
        const QDate s = from.addYears(y - from.year());
        if (d >= s && d <= s.addDays(len)) return true;
    }
    return false;
}

QVector<DayHours> Calendar::standardWeek()
{
    const DayHours day{{8 * 60, 12 * 60}, {13 * 60, 17 * 60}};
    return {day, day, day, day, day, {}, {}};
}

const CalendarException *Calendar::exceptionOn(const QDate &d) const
{
    for (auto it = exceptions.crbegin(); it != exceptions.crend(); ++it)
        if (it->covers(d)) return &*it;
    return nullptr;
}

DayHours Calendar::hoursOn(const QDate &d) const
{
    const DayHours normal = week.value(d.dayOfWeek() - 1);
    const CalendarException *e = exceptionOn(d);
    if (!e) return normal;
    if (!e->working) return {};
    if (!normal.isEmpty()) return normal;
    for (const DayHours &h : week)
        if (!h.isEmpty()) return h;
    return standardWeek().first();
}

static DayHours intersect(const DayHours &a, const DayHours &b)
{
    DayHours r;
    for (const Interval &x : a)
        for (const Interval &y : b) {
            const Interval i{qMax(x.from, y.from), qMin(x.to, y.to)};
            if (i.from < i.to) r.append(i);
        }
    return r;
}

WorkTime::WorkTime(QVector<Calendar> calendars, QVector<CalendarException> extra)
    : m_calendars(std::move(calendars)), m_extra(std::move(extra))
{
    for (int i = 0; i < 7 && !m_valid && !m_calendars.isEmpty(); ++i) {
        DayHours h = m_calendars.first().week.value(i);
        for (int c = 1; c < m_calendars.size(); ++c) h = intersect(h, m_calendars[c].week.value(i));
        m_valid = !h.isEmpty();
    }
}

const DayHours &WorkTime::hoursIdx(qint64 day) const
{
    auto it = m_cache.constFind(day);
    if (it != m_cache.constEnd()) return *it;
    const QDate d = QDate::fromJulianDay(kEpoch + day);
    DayHours h;
    if (!m_calendars.isEmpty()) {
        h = m_calendars.first().hoursOn(d);
        for (int c = 1; c < m_calendars.size() && !h.isEmpty(); ++c) h = intersect(h, m_calendars[c].hoursOn(d));
        for (const CalendarException &e : m_extra)
            if (!e.working && e.covers(d)) h.clear();
    }
    return *m_cache.insert(day, h);
}

const DayHours &WorkTime::hours(const QDate &d) const { return hoursIdx(d.toJulianDay() - kEpoch); }

int WorkTime::minutesOn(const QDate &d) const
{
    int m = 0;
    for (const Interval &i : hours(d)) m += i.to - i.from;
    return m;
}

Minutes WorkTime::nextWork(Minutes t) const
{
    if (!m_valid) return t;
    qint64 day = dayIndex(t);
    int m = minuteOfDay(t);
    for (int n = 0; n < kHorizonDays; ++n, ++day, m = 0)
        for (const Interval &i : hoursIdx(day))
            if (m < i.to) return day * kDay + qMax(m, i.from);
    return t;
}

Minutes WorkTime::prevWork(Minutes t) const
{
    if (!m_valid) return t;
    qint64 day = dayIndex(t);
    int m = minuteOfDay(t);
    for (int n = 0; n < kHorizonDays; ++n, --day, m = kDay) {
        const DayHours &h = hoursIdx(day);
        for (auto i = h.crbegin(); i != h.crend(); ++i)
            if (m > i->from) return day * kDay + qMin(m, i->to);
    }
    return t;
}

Minutes WorkTime::add(Minutes t, qint64 work) const
{
    if (work <= 0) return t;
    if (!m_valid) return t + work;
    qint64 day = dayIndex(t);
    int m = minuteOfDay(t);
    for (int n = 0; n < kHorizonDays; ++n, ++day, m = 0)
        for (const Interval &i : hoursIdx(day)) {
            if (m >= i.to) continue;
            const int s = qMax(m, i.from);
            if (work <= i.to - s) return day * kDay + s + work;
            work -= i.to - s;
        }
    return day * kDay;
}

Minutes WorkTime::subtract(Minutes t, qint64 work) const
{
    if (work <= 0) return t;
    if (!m_valid) return t - work;
    qint64 day = dayIndex(t);
    int m = minuteOfDay(t);
    for (int n = 0; n < kHorizonDays; ++n, --day, m = kDay) {
        const DayHours &h = hoursIdx(day);
        for (auto i = h.crbegin(); i != h.crend(); ++i) {
            if (m <= i->from) continue;
            const int e = qMin(m, i->to);
            if (work <= e - i->from) return day * kDay + e - work;
            work -= e - i->from;
        }
    }
    return day * kDay;
}

qint64 WorkTime::between(Minutes a, Minutes b) const
{
    if (a > b) return -between(b, a);
    if (!m_valid) return b - a;
    const qint64 d1 = dayIndex(a), d2 = qMin(dayIndex(b), d1 + kHorizonDays);
    qint64 sum = 0;
    for (qint64 d = d1; d <= d2; ++d) {
        const Minutes base = d * kDay;
        for (const Interval &i : hoursIdx(d)) sum += qMax<qint64>(0, qMin(b, base + i.to) - qMax(a, base + i.from));
    }
    return sum;
}

Minutes WorkTime::dayStart(const QDate &d) const { return nextWork(toMinutes(d)); }
Minutes WorkTime::dayEnd(const QDate &d) const { return prevWork(toMinutes(d, kDay)); }

} // namespace pp
