#include "excelexport.h"
#include "common.h"
#include <QCoreApplication>
#include <QRegularExpression>

namespace pp::ui {

using xlsx::Cell;
using xlsx::Sheet;
using xlsx::Style;

static QString tr(const char *s) { return QCoreApplication::translate("pp", s); }

// The date format chosen in the program, translated to Excel's notation.
static QString excelDateFormat()
{
    static const QRegularExpression simple(QStringLiteral("^[dMy/.\\- ]+$"));
    QString f = dateFormat();
    if (!simple.match(f).hasMatch()) f = QStringLiteral("dd/MM/yyyy");
    f = f.toLower();
    QString out;
    for (const QChar c : std::as_const(f)) out += c.isLetter() ? QString(c) : '\\' + QString(c);
    return out;
}

static QVariant day(Minutes t) { return t == kNoTime ? QVariant() : QVariant(dateOf(t)); }
static QVariant day(const QDate &d) { return d.isValid() ? QVariant(d) : QVariant(); }

xlsx::Workbook excelWorkbook(const Project &p, const Schedule &s)
{
    QString currency = p.currency;
    currency.remove('"');
    const QString money = QStringLiteral("#,##0.00") + (currency.isEmpty() ? QString() : QStringLiteral("\" %1\"").arg(currency));
    const QString date = excelDateFormat(), number /* general: 24 and 22.75, not 24. */, percent = QStringLiteral("0%");
    const auto hours = [](double m) { return QVariant(qRound(m / 60 * 100) / 100.0); };
    const auto days = [&](double m) { return QVariant(qRound(m / p.minutesPerDay * 100) / 100.0); };
    const auto cents = [](double v) { return QVariant(std::round(v * 100) / 100); };

    // Declares header, width and format of the columns, then rows only list values.
    struct Col { QString title; double width; QString format; };
    const auto sheet = [](const QString &name, const QVector<Col> &cols) {
        Sheet x;
        x.name = name;
        QVector<Cell> head;
        for (const Col &c : cols) {
            Style st;
            st.header = true;
            head.append({c.title, st});
            x.widths.append(c.width);
        }
        x.rows.append(head);
        x.outline.append(0);
        return x;
    };
    const auto row = [](const QVector<Col> &cols, const QVector<QVariant> &values, bool bold) {
        Q_ASSERT(cols.size() == values.size());
        QVector<Cell> r;
        for (int i = 0; i < cols.size(); ++i) {
            Style st;
            st.format = cols[i].format;
            st.bold = bold;
            if (values[i].typeId() == QMetaType::QString) st.indent = 1; // some air after a number
            r.append({values[i], st});
        }
        return r;
    };

    xlsx::Workbook book;

    const QVector<Col> tc{
        {tr("No."), 6, {}}, {tr("WBS"), 9, {}}, {tr("Task name"), 38, {}}, {tr("Status"), 17, {}}, {tr("% done"), 9, percent}, {tr("Duration (days)"), 11, number},
        {tr("Start"), 13, date}, {tr("Finish"), 13, date}, {tr("Predecessors"), 14, {}}, {tr("Resources"), 30, {}}, {tr("Milestone"), 11, {}}, {tr("Critical"), 10, {}},
        {tr("Slack (days)"), 10, number}, {tr("Deadline"), 13, date}, {tr("Effective start"), 13, date}, {tr("Effective finish"), 13, date}, {tr("Effective time (days)"), 12, number},
        {tr("Planned work (h)"), 11, number}, {tr("Effective work (h)"), 11, number}, {tr("Remaining work (h)"), 11, number},
        {tr("Baseline start"), 13, date}, {tr("Baseline finish"), 13, date}, {tr("Delay on baseline (days)"), 18, number}, {tr("Baseline work (h)"), 11, number},
        {tr("Fixed cost"), 14, money}, {tr("Planned cost"), 14, money}, {tr("Effective cost"), 14, money}, {tr("Remaining cost"), 14, money}, {tr("Baseline cost"), 14, money},
        {tr("Notes"), 45, {}}};
    Sheet tasks = sheet(tr("Tasks"), tc);
    tasks.frozenColumns = 3;
    for (int i = 0; i < p.tasks.size(); ++i) {
        const Task &t = p.tasks[i];
        const TaskCalc &c = s.tasks[i];
        const bool b = t.baseline.isSet();
        const auto yes = [](bool v) { return v ? QVariant(tr("Yes")) : QVariant(); };
        QVector<Cell> r = row(tc, {
            i + 1, c.wbs, t.name, statusText(c), c.percent / 100, days(c.duration), day(c.start), day(c.finish), p.formatLinks(t), assignmentsText(p, t),
            yes(c.milestone && !c.summary), yes(c.critical), days(c.slack), day(t.deadline), day(t.actualStart), day(t.actualFinish), days(c.actualDuration),
            hours(c.work), hours(c.actualWork), hours(c.remainingWork),
            b ? day(t.baseline.start) : QVariant(), b ? day(t.baseline.finish) : QVariant(), b ? days(s.time.between(t.baseline.finish, c.finish)) : QVariant(), b ? hours(c.baselineWork) : QVariant(),
            cents(t.fixedCost), cents(c.cost), cents(c.actualCost), cents(c.remainingCost), b ? cents(c.baselineCost) : QVariant(), t.notes}, c.summary);
        r[2].style.indent = c.level + 1;
        if (c.status == Status::Late) r[3].style.color = QStringLiteral("C02B2C");
        else if (c.status == Status::Slipping || c.status == Status::DoneLate) r[3].style.color = QStringLiteral("9A5B00");
        else if (c.status == Status::Done) r[3].style.color = QStringLiteral("006C10");
        r.last().style.wrap = true;
        tasks.rows.append(r);
        tasks.outline.append(c.level);
    }
    book.sheets.append(tasks);

    const QVector<Col> rc{
        {tr("Resource name"), 28, {}}, {tr("Type"), 11, {}}, {tr("Group"), 16, {}}, {tr("E-mail"), 26, {}}, {tr("Max units"), 10, percent}, {tr("Rate"), 14, money}, {tr("Cost per use"), 14, money},
        {tr("Planned work (h)"), 11, number}, {tr("Effective work (h)"), 11, number}, {tr("Remaining work (h)"), 11, number}, {tr("Planned cost"), 14, money}, {tr("Effective cost"), 14, money},
        {tr("Peak load"), 10, percent}, {tr("Overallocated days"), 14, {}}};
    Sheet res = sheet(tr("Resources"), rc);
    for (int i = 0; i < p.resources.size(); ++i) {
        const Resource &r = p.resources[i];
        const ResourceCalc &c = s.resources[i];
        const bool w = r.type == ResourceType::Work;
        const auto work = [&](const QVariant &v) { return w ? v : QVariant(); };
        res.rows.append(row(rc, {r.name, w ? tr("Work") : r.type == ResourceType::Material ? tr("Material") : tr("Cost"), r.group, r.email, work(r.maxUnits),
                                 r.type == ResourceType::Cost ? QVariant() : cents(r.rate), r.type == ResourceType::Cost ? QVariant() : cents(r.costPerUse),
                                 work(hours(c.work)), work(hours(c.actualWork)), work(hours(c.remainingWork)), cents(c.cost), cents(c.actualCost), work(c.peak), work(c.overloadedDays)}, false));
    }
    book.sheets.append(res);

    const QVector<Col> lc{{tr("Date"), 13, date}, {tr("WBS"), 9, {}}, {tr("Task name"), 38, {}}, {tr("Resource name"), 28, {}}, {tr("Hours"), 10, number}, {tr("Note"), 50, {}}};
    Sheet log = sheet(tr("Work log"), lc);
    for (int i = 0; i < p.tasks.size(); ++i)
        for (const WorkLog &l : p.tasks[i].log) {
            const int r = p.resourceIndex(l.resource);
            log.rows.append(row(lc, {day(l.date), s.tasks[i].wbs, p.tasks[i].name, r < 0 ? QVariant() : QVariant(p.resources[r].name), hours(l.minutes), l.note}, false));
        }
    book.sheets.append(log);

    Sheet info;
    info.name = tr("Project");
    info.table = false;
    info.widths = {28, 40};
    const TaskCalc &t = s.total;
    const auto line = [&](const QString &name, const QVariant &v, const QString &format = {}) {
        Style bold, st;
        bold.bold = true;
        st.format = format;
        st.wrap = v.typeId() == QMetaType::QString;
        st.indent = 1; // everything left aligned
        info.rows.append({Cell{name, bold}, Cell{v, st}});
    };
    line(tr("Project"), p.name);
    line(tr("Manager"), p.manager);
    line(tr("Start"), day(t.start), date);
    line(tr("Finish"), day(t.finish), date);
    line(tr("Status date"), day(s.statusDate), date);
    line(tr("Status"), statusText(t));
    line(tr("% done"), t.percent / 100, percent);
    line(tr("Expected %"), t.expectedPercent / 100, percent);
    line(tr("Baseline set on"), day(s.baselineDate), date);
    line(tr("Planned work (h)"), hours(t.work), number);
    line(tr("Effective work (h)"), hours(t.actualWork), number);
    line(tr("Remaining work (h)"), hours(t.remainingWork), number);
    if (p.budget > 0) line(tr("Budget"), cents(p.budget), money);
    line(tr("Planned cost"), cents(t.cost), money);
    line(tr("Effective cost"), cents(t.actualCost), money);
    line(tr("Forecast cost at completion"), cents(t.forecastCost()), money);
    line(tr("Planned value"), cents(t.pv), money);
    line(tr("Earned value"), cents(t.ev), money);
    if (!p.notes.isEmpty()) line(tr("Notes"), p.notes);
    book.sheets.append(info);
    return book;
}

} // namespace pp::ui
