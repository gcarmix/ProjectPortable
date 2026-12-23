#include "dialogs.h"
#include <QCalendarWidget>
#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QTabWidget>
#include <QTableView>
#include <QTableWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace pp::ui {

static QDateEdit *dateEdit(const QDate &d = {})
{
    auto *e = new QDateEdit;
    e->setCalendarPopup(true);
    e->setDisplayFormat("ddd " + editDateFormat());
    if (d.isValid()) e->setDate(d);
    return e;
}

static QDialogButtonBox *okCancel(QDialog *d)
{
    auto *b = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QObject::connect(b, &QDialogButtonBox::accepted, d, &QDialog::accept);
    QObject::connect(b, &QDialogButtonBox::rejected, d, &QDialog::reject);
    return b;
}

static QTableWidget *table(const QStringList &headers, const QVector<int> &widths)
{
    auto *t = new QTableWidget(0, headers.size());
    t->setHorizontalHeaderLabels(headers);
    t->verticalHeader()->hide();
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->horizontalHeader()->setStretchLastSection(true);
    t->setEditTriggers(QAbstractItemView::AllEditTriggers);
    for (int i = 0; i < widths.size(); ++i) t->setColumnWidth(i, widths[i]);
    return t;
}

static void removeSelectedRows(QTableWidget *t)
{
    QList<int> rows;
    for (const QModelIndex &i : t->selectionModel()->selectedIndexes()) if (!rows.contains(i.row())) rows << i.row();
    std::sort(rows.rbegin(), rows.rend());
    for (int r : rows) t->removeRow(r);
}

static QHBoxLayout *rowButtons(std::initializer_list<QWidget *> w)
{
    auto *l = new QHBoxLayout;
    for (QWidget *x : w) l->addWidget(x);
    l->addStretch();
    return l;
}

// ---------------------------------------------------------------- OptionalDate

OptionalDate::OptionalDate(QWidget *parent) : QWidget(parent), m_check(new QCheckBox), m_edit(dateEdit())
{
    auto *l = new QHBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(m_check);
    l->addWidget(m_edit, 1);
    m_edit->setEnabled(false);
    connect(m_check, &QCheckBox::toggled, m_edit, &QWidget::setEnabled);
    connect(m_check, &QCheckBox::clicked, this, &OptionalDate::edited);
    connect(m_edit, &QDateEdit::userDateChanged, this, &OptionalDate::edited);
}

void OptionalDate::setDate(const QDate &d, const QDate &proposal)
{
    const QSignalBlocker b(this);
    m_check->setChecked(d.isValid());
    m_edit->setDate(d.isValid() ? d : proposal);
}

QDate OptionalDate::date() const { return m_check->isChecked() ? m_edit->date() : QDate(); }

// ---------------------------------------------------------------- ExceptionsEditor

class ExceptionsEditor::Month : public QCalendarWidget {
public:
    Calendar cal;
    Month()
    {
        setVerticalHeaderFormat(ISOWeekNumbers);
        setGridVisible(true);
        setMinimumSize(380, 250);
    }
    void refresh() { updateCells(); }
protected:
    void paintCell(QPainter *p, const QRect &r, QDate d) const override
    {
        const CalendarException *e = cal.exceptionOn(d);
        const bool work = !cal.hoursOn(d).isEmpty();
        QColor bg = Qt::white, fg = col::ink;
        if (e) bg = e->working ? QColor("#cfe9cf") : QColor("#f8caca");
        else if (!work) bg = QColor("#ececec");
        if (d.month() != monthShown()) fg = QColor("#a8a8a8");
        p->fillRect(r, bg);
        p->setPen(fg);
        p->drawText(r, Qt::AlignCenter, QString::number(d.day()));
        if (d == QDate::currentDate()) {
            p->setPen(QPen(col::orange, 1.5));
            p->drawEllipse(r.center(), 11, 11);
        }
        if (d == selectedDate()) {
            p->setPen(QPen(col::brand, 2));
            p->setBrush(Qt::NoBrush);
            p->drawRect(r.adjusted(1, 1, -2, -2));
        }
    }
};

ExceptionsEditor::ExceptionsEditor(bool allowWorking, QWidget *parent) : QWidget(parent), m_allowWorking(allowWorking), m_month(new Month)
{
    m_table = table({tr("Name"), tr("From"), tr("To"), tr("Kind"), tr("Every year")}, {140, 135, 135, 90, 70});
    auto *off = new QPushButton(icon("dayoff"), tr("Add day off"));
    auto *work = new QPushButton(tr("Add working day"));
    auto *reset = new QPushButton(tr("Reset day"));
    auto *del = new QPushButton(tr("Remove row"));
    off->setToolTip(tr("Marks the selected day as holiday or day off. Extend it to a period with the From and To columns."));
    work->setVisible(allowWorking);
    m_table->setColumnHidden(3, !allowWorking);
    auto *legend = new QLabel(QStringLiteral("<span style='background:#f8caca'>&nbsp;&nbsp;&nbsp;&nbsp;</span> %1 &nbsp; <span style='background:#ececec'>&nbsp;&nbsp;&nbsp;&nbsp;</span> %2%3")
                                  .arg(tr("Day off"), tr("Non-working weekday"), allowWorking ? QStringLiteral(" &nbsp; <span style='background:#cfe9cf'>&nbsp;&nbsp;&nbsp;&nbsp;</span> ") + tr("Extra working day") : QString()));
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(m_month, 1);
    l->addWidget(legend);
    l->addLayout(rowButtons({off, work, reset, del}));
    l->addWidget(m_table, 1);
    connect(off, &QPushButton::clicked, this, [this] { add(false); });
    connect(work, &QPushButton::clicked, this, [this] { add(true); });
    connect(reset, &QPushButton::clicked, this, [this] { resetDay(m_month->selectedDate()); });
    connect(m_month, &QCalendarWidget::activated, this, [this](const QDate &d) { // double click toggles
        if (m_month->cal.exceptionOn(d)) resetDay(d);
        else if (!m_month->cal.hoursOn(d).isEmpty()) add(false);
        else if (m_allowWorking) add(true);
    });
    connect(del, &QPushButton::clicked, this, [this] {
        const int r = m_table->currentRow();
        if (r < 0 || r >= m_exceptions.size()) return;
        m_exceptions.removeAt(r);
        rebuild();
        emit changed();
    });
    connect(m_table, &QTableWidget::cellChanged, this, [this](int r, int c) {
        if (m_loading || r >= m_exceptions.size()) return;
        if (c == 0) m_exceptions[r].name = m_table->item(r, 0)->text();
        if (c == 4) m_exceptions[r].yearly = m_table->item(r, 4)->checkState() == Qt::Checked;
        m_month->cal.exceptions = m_exceptions;
        m_month->refresh();
        emit changed();
    });
}

void ExceptionsEditor::setData(const Calendar &base, const QVector<CalendarException> &e)
{
    m_base = base;
    m_exceptions = e;
    rebuild();
}

void ExceptionsEditor::add(bool working)
{
    const QDate d = m_month->selectedDate();
    bool ok;
    const QString name = QInputDialog::getText(this, working ? tr("Working day") : tr("Day off"), tr("Name for %1:").arg(dateText(d)), QLineEdit::Normal,
                                               working ? tr("Extra working day") : tr("Holiday"), &ok);
    if (!ok) return;
    m_exceptions.append({newId(), name, d, d, working, false});
    rebuild();
    m_table->selectRow(m_exceptions.size() - 1);
    emit changed();
}

void ExceptionsEditor::resetDay(const QDate &d)
{
    // Single days are removed, longer periods are cut around the day.
    QVector<CalendarException> out;
    for (const CalendarException &e : std::as_const(m_exceptions)) {
        const QDate end = e.to.isValid() ? e.to : e.from;
        if (!e.covers(d)) { out << e; continue; }
        if (e.yearly || e.from == end) continue;
        if (e.from < d) { out << e; out.last().to = d.addDays(-1); }
        if (d < end) { out << e; out.last().id = newId(); out.last().from = d.addDays(1); }
    }
    m_exceptions = out;
    rebuild();
    emit changed();
}

void ExceptionsEditor::rebuild()
{
    m_loading = true;
    m_month->cal = m_base;
    // Resource days off come on top of the calendar, calendars show their own list.
    m_month->cal.exceptions = m_allowWorking ? m_exceptions : m_base.exceptions + m_exceptions;
    m_month->refresh();
    m_table->setRowCount(0);
    m_table->setRowCount(m_exceptions.size());
    for (int r = 0; r < m_exceptions.size(); ++r) {
        const CalendarException &e = m_exceptions[r];
        m_table->setItem(r, 0, new QTableWidgetItem(e.name));
        auto *from = dateEdit(e.from), *to = dateEdit(e.to.isValid() ? e.to : e.from);
        to->setMinimumDate(e.from);
        const QString id = e.id;
        const auto apply = [this, id, from, to] {
            to->setMinimumDate(from->date());
            for (CalendarException &x : m_exceptions)
                if (x.id == id) {
                    x.from = from->date();
                    x.to = to->date();
                }
            m_month->cal.exceptions = m_allowWorking ? m_exceptions : m_base.exceptions + m_exceptions;
            m_month->refresh();
            emit changed();
        };
        connect(from, &QDateEdit::dateChanged, this, apply);
        connect(to, &QDateEdit::dateChanged, this, apply);
        m_table->setCellWidget(r, 1, from);
        m_table->setCellWidget(r, 2, to);
        auto *kind = new QTableWidgetItem(e.working ? tr("Working") : tr("Day off"));
        kind->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        m_table->setItem(r, 3, kind);
        auto *yearly = new QTableWidgetItem;
        yearly->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        yearly->setCheckState(e.yearly ? Qt::Checked : Qt::Unchecked);
        m_table->setItem(r, 4, yearly);
    }
    m_loading = false;
}

// ---------------------------------------------------------------- CalendarDialog

static QString hoursText(const DayHours &h)
{
    QStringList l;
    for (const Interval &i : h) l << QStringLiteral("%1:%2-%3:%4").arg(i.from / 60, 2, 10, QChar('0')).arg(i.from % 60, 2, 10, QChar('0')).arg(i.to / 60, 2, 10, QChar('0')).arg(i.to % 60, 2, 10, QChar('0'));
    return l.join(", ");
}

static bool parseHours(const QString &text, DayHours *out)
{
    static const QRegularExpression re("^(\\d{1,2})(?:[:.](\\d{2}))?\\s*-\\s*(\\d{1,2})(?:[:.](\\d{2}))?$");
    out->clear();
    for (const QString &part : text.split(QRegularExpression("[,;]"), Qt::SkipEmptyParts)) {
        if (part.trimmed().isEmpty()) continue;
        const auto m = re.match(part.trimmed());
        if (!m.hasMatch() || m.captured(2).toInt() > 59 || m.captured(4).toInt() > 59) return false;
        const Interval i{m.captured(1).toInt() * 60 + m.captured(2).toInt(), m.captured(3).toInt() * 60 + m.captured(4).toInt()};
        if (i.from >= i.to || i.to > 1440 || (!out->isEmpty() && out->last().to > i.from)) return false;
        out->append(i);
    }
    return true;
}

CalendarDialog::CalendarDialog(Document *doc, QWidget *parent) : QDialog(parent), m_doc(doc), m_calendars(doc->project().calendars), m_default(doc->project().calendar)
{
    setWindowTitle(tr("Change working time"));
    resize(860, 680);
    m_list = new QListWidget;
    auto *add = new QPushButton(tr("New (copy)")), *ren = new QPushButton(tr("Rename")), *del = new QPushButton(tr("Delete")), *def = new QPushButton(tr("Use for project"));
    auto *left = new QVBoxLayout;
    left->addWidget(new QLabel(tr("Calendars")));
    left->addWidget(m_list, 1);
    for (QPushButton *b : {def, add, ren, del}) left->addWidget(b);

    auto *weekPage = new QWidget;
    auto *form = new QFormLayout(weekPage);
    form->addRow(new QLabel(tr("Working hours for each weekday, for example 08:00-12:00, 13:00-17:00.\nLeave a day empty when nobody works.")));
    for (int d = 1; d <= 7; ++d) {
        auto *e = new QLineEdit;
        e->setPlaceholderText(tr("non-working day"));
        m_week << e;
        form->addRow(QLocale().dayName(d), e);
    }
    m_exceptions = new ExceptionsEditor(true);
    auto *tabs = new QTabWidget;
    auto *exPage = new QWidget;
    (new QVBoxLayout(exPage))->addWidget(m_exceptions);
    tabs->addTab(exPage, tr("Holidays and days off"));
    tabs->addTab(weekPage, tr("Work week"));

    auto *h = new QHBoxLayout;
    h->addLayout(left);
    h->addWidget(tabs, 1);
    auto *v = new QVBoxLayout(this);
    v->addLayout(h, 1);
    v->addWidget(okCancel(this));
    m_list->setMaximumWidth(200);

    connect(m_list, &QListWidget::currentRowChanged, this, &CalendarDialog::select);
    connect(def, &QPushButton::clicked, this, [this] {
        if (m_row < 0) return;
        m_default = m_calendars[m_row].id;
        rebuildList(m_row);
    });
    connect(add, &QPushButton::clicked, this, [this] {
        if (m_row < 0) return;
        store();
        Calendar c = m_calendars[m_row];
        bool ok;
        c.name = QInputDialog::getText(this, tr("New calendar"), tr("Name:"), QLineEdit::Normal, tr("Copy of %1").arg(c.name), &ok);
        if (!ok || c.name.trimmed().isEmpty()) return;
        c.id = newId();
        for (CalendarException &e : c.exceptions) e.id = newId();
        m_calendars.append(c);
        rebuildList(m_calendars.size() - 1);
    });
    connect(ren, &QPushButton::clicked, this, [this] {
        if (m_row < 0) return;
        bool ok;
        const QString n = QInputDialog::getText(this, tr("Rename calendar"), tr("Name:"), QLineEdit::Normal, m_calendars[m_row].name, &ok).trimmed();
        if (!ok || n.isEmpty()) return;
        m_calendars[m_row].name = n;
        rebuildList(m_row);
    });
    connect(del, &QPushButton::clicked, this, [this] {
        if (m_row < 0) return;
        if (m_calendars[m_row].id == m_default) {
            QMessageBox::information(this, windowTitle(), tr("The project calendar cannot be deleted. Choose another project calendar first."));
            return;
        }
        m_calendars.removeAt(m_row);
        rebuildList(0);
    });
    rebuildList(qMax<qsizetype>(0, std::find_if(m_calendars.begin(), m_calendars.end(), [&](const Calendar &c) { return c.id == m_default; }) - m_calendars.begin()));
}

void CalendarDialog::rebuildList(int current)
{
    if (sender() && m_row >= 0 && m_row < m_calendars.size() && m_row == current) store();
    m_row = -1;
    const QSignalBlocker b(m_list);
    m_list->clear();
    for (const Calendar &c : std::as_const(m_calendars)) m_list->addItem(c.id == m_default ? tr("%1 (project)").arg(c.name) : c.name);
    m_list->setCurrentRow(current);
    select(current);
}

void CalendarDialog::store()
{
    if (m_row < 0 || m_row >= m_calendars.size()) return;
    m_calendars[m_row].exceptions = m_exceptions->exceptions();
    for (int d = 0; d < 7; ++d) {
        DayHours h;
        if (parseHours(m_week[d]->text(), &h)) m_calendars[m_row].week[d] = h;
    }
}

void CalendarDialog::select(int row)
{
    store();
    m_row = row;
    if (row < 0 || row >= m_calendars.size()) return;
    const Calendar c = m_calendars[row];
    for (int d = 0; d < 7; ++d) m_week[d]->setText(hoursText(c.week[d]));
    m_exceptions->setData(c, c.exceptions);
}

void CalendarDialog::accept()
{
    bool any = false;
    for (int d = 0; d < 7; ++d) {
        DayHours h;
        if (!parseHours(m_week[d]->text(), &h)) {
            QMessageBox::warning(this, windowTitle(), tr("The working hours of %1 are not valid. Use for example 08:00-12:00, 13:00-17:00.").arg(QLocale().dayName(d + 1)));
            return;
        }
        any |= !h.isEmpty();
    }
    if (!any) {
        QMessageBox::warning(this, windowTitle(), tr("A calendar needs at least one working day."));
        return;
    }
    store();
    m_doc->edit(tr("Change calendars"), [&](Project &p) {
        p.calendars = m_calendars;
        p.calendar = m_default;
    });
    QDialog::accept();
}

// ---------------------------------------------------------------- TaskDialog

TaskDialog::TaskDialog(Document *doc, const QString &id, Page page, QWidget *parent) : QDialog(parent), m_doc(doc)
{
    const Project &p = doc->project();
    const int row = p.taskIndex(id);
    m_task = p.tasks[row];
    const TaskCalc &c = doc->schedule().tasks[row];
    m_summary = c.summary;
    setWindowTitle(tr("Task information – %1").arg(m_task.name));
    resize(700, 520);
    auto *tabs = new QTabWidget;

    // General
    auto *general = new QWidget;
    auto *gl = new QVBoxLayout(general);
    m_name = new QLineEdit(m_task.name);
    m_duration = new QLineEdit(p.formatDuration(m_summary ? c.duration : m_task.duration));
    m_percent = new QSpinBox;
    m_percent->setRange(0, 100);
    m_percent->setSuffix("%");
    m_percent->setValue(qRound(c.percent));
    m_start = dateEdit(dateOf(c.start));
    m_finish = dateEdit(dateOf(c.finish));
    m_manual = new QCheckBox(tr("Manually scheduled (keep the start date, ignore predecessors)"));
    m_manual->setChecked(m_task.manual);
    m_milestone = new QCheckBox(tr("Milestone (zero duration)"));
    m_milestone->setChecked(m_task.duration == 0);
    m_actualStart = new OptionalDate;
    m_actualStart->setDate(m_task.actualStart == kNoTime ? QDate() : dateOf(m_task.actualStart), dateOf(c.start));
    m_actualFinish = new OptionalDate;
    m_actualFinish->setDate(m_task.actualFinish == kNoTime ? QDate() : dateOf(m_task.actualFinish), dateOf(c.finish));
    auto *top = new QFormLayout;
    top->addRow(tr("Name"), m_name);
    gl->addLayout(top);
    auto *planned = new QGroupBox(tr("Planned")), *effective = new QGroupBox(tr("Effective"));
    auto *pf = new QFormLayout(planned), *ef = new QFormLayout(effective);
    pf->addRow(tr("Duration"), m_duration);
    pf->addRow(tr("Start"), m_start);
    pf->addRow(tr("Finish"), m_finish);
    pf->addRow(tr("Work"), new QLabel(Project::formatWork(c.work)));
    pf->addRow(tr("Baseline"), new QLabel(m_task.baseline.isSet() ? dateText(m_task.baseline.start) + " → " + dateText(m_task.baseline.finish) : tr("not set")));
    ef->addRow(tr("Done"), m_percent);
    ef->addRow(tr("Start"), m_actualStart);
    ef->addRow(tr("Finish"), m_actualFinish);
    ef->addRow(tr("Work"), new QLabel(tr("%1 (see Work log)").arg(Project::formatWork(c.actualWork))));
    ef->addRow(tr("Time used"), new QLabel(p.formatDuration(c.actualDuration)));
    auto *two = new QHBoxLayout;
    two->addWidget(planned);
    two->addWidget(effective);
    gl->addLayout(two);
    gl->addWidget(m_milestone);
    gl->addWidget(m_manual);
    QString st = QStringLiteral("<b style='color:%1'>●</b> %2 – ").arg(statusColor(c.status).name(), statusText(c))
               + tr("%1% done, %2% expected at %3").arg(qRound(c.percent)).arg(qRound(c.expectedPercent)).arg(dateText(doc->schedule().statusDate));
    for (const QString &r : c.reasons) st += "<br>" + r.toHtmlEscaped();
    if (!c.warnings.isEmpty()) st += "<br>⚠ " + c.warnings.join("<br>⚠ ").toHtmlEscaped().replace("&lt;br&gt;", "<br>");
    auto *status = new QLabel(st);
    status->setWordWrap(true);
    gl->addWidget(status);
    gl->addStretch();
    if (m_summary)
        for (QWidget *w : std::initializer_list<QWidget *>{m_duration, m_start, m_finish, m_actualStart, m_actualFinish, m_manual, m_milestone}) w->setEnabled(false);
    connect(m_milestone, &QCheckBox::clicked, this, [this](bool on) { m_duration->setText(m_doc->project().formatDuration(on ? 0 : m_doc->project().minutesPerDay)); });
    connect(m_duration, &QLineEdit::textEdited, this, [this](const QString &t) {
        qint64 m;
        if (m_doc->project().parseDuration(t, &m)) m_milestone->setChecked(m == 0);
    });
    tabs->addTab(general, tr("General"));

    // Predecessors
    auto *preds = new QWidget;
    auto *pl = new QVBoxLayout(preds);
    m_links = table({tr("Predecessor"), tr("Type"), tr("Lag (negative = lead)")}, {330, 160});
    auto *addL = new QPushButton(tr("Add")), *delL = new QPushButton(tr("Remove"));
    pl->addWidget(m_links);
    pl->addLayout(rowButtons({addL, delL}));
    for (const Link &l : std::as_const(m_task.links)) addLinkRow(l);
    connect(addL, &QPushButton::clicked, this, [this] { addLinkRow({}); });
    connect(delL, &QPushButton::clicked, this, [this] { removeSelectedRows(m_links); });
    tabs->addTab(preds, tr("Predecessors"));

    // Resources
    auto *res = new QWidget;
    auto *rl = new QVBoxLayout(res);
    m_assign = table({tr("Resource"), tr("Units (% / quantity / amount)")}, {330});
    auto *addR = new QPushButton(tr("Add")), *delR = new QPushButton(tr("Remove"));
    rl->addWidget(m_assign);
    rl->addLayout(rowButtons({addR, delR}));
    for (const Assignment &a : std::as_const(m_task.assignments)) addAssignmentRow(a);
    addR->setEnabled(!p.resources.isEmpty() && !m_summary);
    if (m_summary) rl->addWidget(new QLabel(tr("Assign resources to the subtasks, not to the summary task.")));
    else if (p.resources.isEmpty()) rl->addWidget(new QLabel(tr("Create resources in the Resources view first, or type their names in the Resources column of the Gantt view.")));
    connect(addR, &QPushButton::clicked, this, [this] { addAssignmentRow({}); });
    connect(delR, &QPushButton::clicked, this, [this] { removeSelectedRows(m_assign); });
    tabs->addTab(res, tr("Resources"));

    // Work log
    auto *log = new QWidget;
    auto *ll = new QVBoxLayout(log);
    m_log = table({tr("Date"), tr("Resource"), tr("Hours"), tr("Note")}, {140, 180, 90});
    auto *addW = new QPushButton(tr("Add entry")), *delW = new QPushButton(tr("Remove"));
    m_logTotal = new QLabel;
    ll->addWidget(new QLabel(tr("Effective work: the hours really spent on this task.")));
    ll->addWidget(m_log);
    ll->addLayout(rowButtons({addW, delW, m_logTotal}));
    for (const WorkLog &w : std::as_const(m_task.log)) addLogRow(w);
    updateLogTotal();
    connect(addW, &QPushButton::clicked, this, [this] {
        WorkLog w{newId(), {}, QDate::currentDate(), 60, {}};
        for (const Assignment &a : std::as_const(m_task.assignments)) {
            const int r = m_doc->project().resourceIndex(a.resource);
            if (r >= 0 && m_doc->project().resources[r].type == ResourceType::Work) { w.resource = a.resource; break; }
        }
        addLogRow(w);
        m_log->scrollToBottom();
        updateLogTotal();
    });
    connect(delW, &QPushButton::clicked, this, [this] { removeSelectedRows(m_log); updateLogTotal(); });
    tabs->addTab(log, tr("Work log"));

    // Advanced
    auto *adv = new QWidget;
    auto *af = new QFormLayout(adv);
    m_constraint = new QComboBox;
    for (int k = 0; k <= int(Constraint::MFO); ++k) m_constraint->addItem(constraintName(Constraint(k)), k);
    m_constraint->setCurrentIndex(int(m_task.constraint));
    m_constraintDate = dateEdit(m_task.constraintDate.isValid() ? m_task.constraintDate : dateOf(c.start));
    const auto needsDate = [this] { m_constraintDate->setEnabled(!m_summary && m_constraint->currentIndex() > int(Constraint::ALAP)); };
    connect(m_constraint, &QComboBox::currentIndexChanged, this, needsDate);
    needsDate();
    m_constraint->setEnabled(!m_summary);
    m_deadline = new OptionalDate;
    m_deadline->setDate(m_task.deadline, dateOf(c.finish));
    m_calendar = new QComboBox;
    m_calendar->addItem(tr("Project calendar"), QString());
    for (const Calendar &k : p.calendars) m_calendar->addItem(k.name, k.id);
    m_calendar->setCurrentIndex(qMax(0, m_calendar->findData(m_task.calendar)));
    m_calendar->setEnabled(!m_summary);
    m_fixedCost = new QDoubleSpinBox;
    m_fixedCost->setRange(-1e9, 1e9);
    m_fixedCost->setSuffix(' ' + p.currency);
    m_fixedCost->setValue(m_task.fixedCost);
    m_priority = new QSpinBox;
    m_priority->setRange(0, 1000);
    m_priority->setValue(m_task.priority);
    af->addRow(tr("Constraint"), m_constraint);
    af->addRow(tr("Constraint date"), m_constraintDate);
    af->addRow(tr("Deadline"), m_deadline);
    af->addRow(tr("Calendar"), m_calendar);
    af->addRow(tr("Fixed cost"), m_fixedCost);
    af->addRow(tr("Priority"), m_priority);
    af->addRow(tr("Slack"), new QLabel(p.formatDuration(c.slack) + (c.critical ? tr(" – critical") : QString())));
    tabs->addTab(adv, tr("Advanced"));

    m_notes = new QPlainTextEdit(m_task.notes);
    tabs->addTab(m_notes, tr("Notes"));

    auto *v = new QVBoxLayout(this);
    v->addWidget(tabs);
    v->addWidget(okCancel(this));
    tabs->setCurrentIndex(page);
}

void TaskDialog::addLinkRow(const Link &l)
{
    const Project &p = m_doc->project();
    const int r = m_links->rowCount();
    m_links->insertRow(r);
    auto *t = new QComboBox;
    for (int i = 0; i < p.tasks.size(); ++i)
        if (p.tasks[i].id != m_task.id && !p.isAncestor(m_task.id, p.tasks[i].id) && !p.isAncestor(p.tasks[i].id, m_task.id))
            t->addItem(QStringLiteral("%1 – %2").arg(i + 1).arg(p.tasks[i].name), p.tasks[i].id);
    t->setCurrentIndex(t->findData(l.pred));
    t->setPlaceholderText(tr("Choose a task"));
    auto *k = new QComboBox;
    k->addItems({tr("Finish-to-Start (FS)"), tr("Start-to-Start (SS)"), tr("Finish-to-Finish (FF)"), tr("Start-to-Finish (SF)")});
    k->setCurrentIndex(int(l.type));
    m_links->setCellWidget(r, 0, t);
    m_links->setCellWidget(r, 1, k);
    m_links->setItem(r, 2, new QTableWidgetItem(p.formatDuration(l.lag)));
}

void TaskDialog::addAssignmentRow(const Assignment &a)
{
    const Project &p = m_doc->project();
    const int row = m_assign->rowCount();
    m_assign->insertRow(row);
    auto *n = new QComboBox;
    for (const Resource &r : p.resources) n->addItem(r.name, r.id);
    n->setCurrentIndex(n->findData(a.resource));
    n->setPlaceholderText(tr("Choose a resource"));
    auto *u = new QDoubleSpinBox;
    u->setRange(0, 1e9);
    const auto adapt = [this, n, u] {
        const int r = m_doc->project().resourceIndex(n->currentData().toString());
        const ResourceType t = r < 0 ? ResourceType::Work : m_doc->project().resources[r].type;
        u->setSuffix(t == ResourceType::Work ? QStringLiteral("%") : t == ResourceType::Cost ? ' ' + m_doc->project().currency : QString());
    };
    const int r = p.resourceIndex(a.resource);
    u->setValue(r >= 0 && p.resources[r].type != ResourceType::Work ? a.units : a.units * 100);
    connect(n, &QComboBox::currentIndexChanged, this, adapt);
    adapt();
    m_assign->setCellWidget(row, 0, n);
    m_assign->setCellWidget(row, 1, u);
}

void TaskDialog::addLogRow(const WorkLog &w)
{
    const int row = m_log->rowCount();
    m_log->insertRow(row);
    auto *d = dateEdit(w.date.isValid() ? w.date : QDate::currentDate());
    d->setProperty("logId", w.id);
    auto *n = new QComboBox;
    n->addItem(tr("(nobody)"), QString());
    for (const Resource &r : m_doc->project().resources)
        if (r.type == ResourceType::Work) n->addItem(r.name, r.id);
    n->setCurrentIndex(qMax(0, n->findData(w.resource)));
    auto *h = new QDoubleSpinBox;
    h->setRange(-10000, 10000);
    h->setSingleStep(0.5);
    h->setSuffix(tr(" h"));
    h->setValue(w.minutes / 60.0);
    connect(h, &QDoubleSpinBox::valueChanged, this, &TaskDialog::updateLogTotal);
    m_log->setCellWidget(row, 0, d);
    m_log->setCellWidget(row, 1, n);
    m_log->setCellWidget(row, 2, h);
    m_log->setItem(row, 3, new QTableWidgetItem(w.note));
}

void TaskDialog::updateLogTotal()
{
    double t = 0;
    for (int r = 0; r < m_log->rowCount(); ++r)
        if (auto *h = qobject_cast<QDoubleSpinBox *>(m_log->cellWidget(r, 2))) t += h->value();
    m_logTotal->setText(tr("Total: %1").arg(Project::formatWork(t * 60)));
}

void TaskDialog::accept()
{
    const Project &cur = m_doc->project();
    const int row = cur.taskIndex(m_task.id);
    if (row < 0) return QDialog::reject();
    const Schedule s = m_doc->schedule();
    const auto fail = [&](const QString &m) { QMessageBox::warning(this, tr("Task information"), m); };

    qint64 duration = 0;
    if (!cur.parseDuration(m_duration->text(), &duration) || duration < 0) return fail(tr("The duration is not valid. Use for example 3d, 4h or 2w."));
    Project trial = cur;
    trial.tasks[row].links.clear();
    for (int r = 0; r < m_links->rowCount(); ++r) {
        Link l;
        l.pred = static_cast<QComboBox *>(m_links->cellWidget(r, 0))->currentData().toString();
        l.type = LinkType(static_cast<QComboBox *>(m_links->cellWidget(r, 1))->currentIndex());
        if (l.pred.isEmpty()) continue;
        const QString lag = m_links->item(r, 2)->text().trimmed();
        if (!lag.isEmpty() && !cur.parseDuration(lag, &l.lag)) return fail(tr("\"%1\" is not a valid lag. Use for example 2d or -4h.").arg(lag));
        if (trial.wouldCycle(l.pred, m_task.id)) return fail(tr("\"%1\" cannot be a predecessor: it would create a circular dependency.").arg(cur.tasks[cur.taskIndex(l.pred)].name));
        trial.tasks[row].links.append(l);
    }
    QVector<Assignment> assign;
    for (int r = 0; r < m_assign->rowCount(); ++r) {
        Assignment a;
        a.resource = static_cast<QComboBox *>(m_assign->cellWidget(r, 0))->currentData().toString();
        const int ri = cur.resourceIndex(a.resource);
        if (ri < 0) continue;
        a.units = static_cast<QDoubleSpinBox *>(m_assign->cellWidget(r, 1))->value() / (cur.resources[ri].type == ResourceType::Work ? 100 : 1);
        assign.append(a);
    }
    QVector<WorkLog> log;
    for (int r = 0; r < m_log->rowCount(); ++r) {
        auto *d = static_cast<QDateEdit *>(m_log->cellWidget(r, 0));
        log.append({d->property("logId").toString(), static_cast<QComboBox *>(m_log->cellWidget(r, 1))->currentData().toString(), d->date(),
                    qRound64(static_cast<QDoubleSpinBox *>(m_log->cellWidget(r, 2))->value() * 60), m_log->item(r, 3)->text()});
    }

    const TaskCalc &c = s.tasks[row];
    const bool startMoved = m_start->date() != dateOf(c.start), finishMoved = m_finish->date() != dateOf(c.finish);
    if (!m_summary && finishMoved && m_finish->date() < m_start->date()) return fail(tr("The finish date must not be earlier than the start date."));

    m_doc->edit(tr("Edit task"), [&](Project &p) {
        Task &t = p.tasks[row];
        if (!m_name->text().trimmed().isEmpty()) t.name = m_name->text().trimmed();
        t.links = trial.tasks[row].links;
        t.assignments = assign;
        t.log = log;
        t.notes = m_notes->toPlainText();
        t.fixedCost = m_fixedCost->value();
        t.priority = m_priority->value();
        t.deadline = m_deadline->date();
        if (m_percent->value() != qRound(c.percent)) setPercent(p, s, row, m_percent->value());
        if (m_summary) return;
        t.calendar = m_calendar->currentData().toString();
        t.constraint = Constraint(m_constraint->currentIndex());
        t.constraintDate = m_constraintDate->isEnabled() ? m_constraintDate->date() : QDate();
        if (m_manual->isChecked() && !t.manual) t.manualStart = c.start;
        t.manual = m_manual->isChecked();
        const bool durationChanged = m_duration->text() != p.formatDuration(m_task.duration);
        if (durationChanged) {
            t.duration = duration;
            if (duration == 0 && t.percent < 100) t.percent = 0;
        }
        if (startMoved) setStartDate(p, row, m_start->date());
        const WorkTime w = taskWorkTime(p, t);
        const QDate as = m_actualStart->date(), af = m_actualFinish->date();
        if (as != (m_task.actualStart == kNoTime ? QDate() : dateOf(m_task.actualStart))) setActualStart(p, row, as.isValid() ? w.dayStart(as) : kNoTime);
        if (af != (m_task.actualFinish == kNoTime ? QDate() : dateOf(m_task.actualFinish))) setActualFinish(p, s, row, af.isValid() ? w.dayEnd(af) : kNoTime);
        if (finishMoved && !durationChanged) setFinishDate(p, computeSchedule(p), row, m_finish->date());
    });
    QDialog::accept();
}

// ---------------------------------------------------------------- BaselineDialog

BaselineDialog::BaselineDialog(Document *doc, const QStringList &selection, QWidget *parent) : QDialog(parent), m_doc(doc), m_selection(selection)
{
    const Project &p = doc->project();
    const Schedule &s = doc->schedule();
    setWindowTitle(tr("Set baseline"));
    resize(640, 480);
    auto *intro = new QLabel(tr("The baseline is a copy of the plan as approved: dates, work and costs. From then on every task is compared with it, "
                                "and a task that will finish later than its copy is shown as <b>Behind baseline</b>.<br><br>"
                                "Set it when the plan is ready, before work starts. If you change the plan on purpose afterwards, set it again."));
    intro->setWordWrap(true);

    auto *list = new QTreeWidget;
    list->setRootIsDecorated(false);
    list->setSelectionMode(QAbstractItemView::NoSelection);
    list->setHeaderLabels({tr("Task"), tr("Baseline finish"), tr("Finish now"), tr("Difference")});
    list->setColumnWidth(0, 230);
    for (int c = 1; c < 4; ++c) list->setColumnWidth(c, 120);
    for (int i = 0; i < p.tasks.size(); ++i) {
        if (s.tasks[i].summary) continue;
        const Task &t = p.tasks[i];
        const Minutes now = s.tasks[i].finish;
        if (!t.baseline.isSet()) m_missing << t.id;
        else if (t.baseline.finish == now) continue;
        const qint64 d = t.baseline.isSet() ? s.time.between(t.baseline.finish, now) : 0;
        auto *it = new QTreeWidgetItem(list, {t.name, t.baseline.isSet() ? dateText(t.baseline.finish) : tr("none"), dateText(now),
                                              !t.baseline.isSet() ? tr("new") : (d > 0 ? "+" : "") + p.formatDuration(d)});
        if (d > 0) it->setForeground(3, col::critical);
    }

    QString state;
    if (!s.withBaseline) state = tr("This project has no baseline yet.");
    else {
        state = s.baselineDate.isValid() ? tr("Current baseline: set on %1.").arg(formatDate(s.baselineDate)) : tr("This project already has a baseline.");
        state += ' ' + (list->topLevelItemCount() ? tr("These tasks differ from it:") : tr("The plan has not changed since then."));
    }
    auto *stateLabel = new QLabel(state);
    stateLabel->setStyleSheet("font-weight:bold");
    list->setVisible(s.withBaseline && list->topLevelItemCount());

    m_all = new QRadioButton(s.withBaseline ? tr("Whole project (replaces the current baseline)") : tr("Whole project"));
    m_new = new QRadioButton(tr("Only tasks without a baseline (%1)").arg(m_missing.size()));
    m_selected = new QRadioButton(tr("Only the selected tasks and their subtasks (%1)").arg(selection.size()));
    m_new->setVisible(s.withBaseline);
    m_new->setEnabled(!m_missing.isEmpty());
    m_selected->setEnabled(!selection.isEmpty());
    m_all->setChecked(true);
    auto *group = new QGroupBox(tr("Copy the current plan of"));
    auto *g = new QVBoxLayout(group);
    for (QRadioButton *b : {m_all, m_new, m_selected}) g->addWidget(b);

    auto *buttons = okCancel(this);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Set baseline"));
    auto *v = new QVBoxLayout(this);
    v->addWidget(intro);
    v->addSpacing(6);
    v->addWidget(stateLabel);
    v->addWidget(list, 1);
    v->addWidget(group);
    if (!list->isVisibleTo(this)) v->addStretch(1);
    v->addWidget(buttons);
}

void BaselineDialog::accept()
{
    const Schedule s = m_doc->schedule();
    m_doc->edit(tr("Set baseline"), [&](Project &p) {
        if (m_all->isChecked()) setBaseline(p, s);
        else setBaseline(p, s, m_new->isChecked() ? m_missing : m_selection);
    });
    QDialog::accept();
}

// ---------------------------------------------------------------- ProjectDialog

ProjectDialog::ProjectDialog(Document *doc, QWidget *parent) : QDialog(parent), m_doc(doc)
{
    const Project &p = doc->project();
    const TaskCalc &t = doc->schedule().total;
    setWindowTitle(tr("Project information"));
    resize(520, 560);
    m_name = new QLineEdit(p.name);
    m_manager = new QLineEdit(p.manager);
    m_currency = new QLineEdit(p.currency);
    m_prefix = new QLineEdit(p.wbsPrefix);
    m_start = dateEdit(p.start);
    m_status = new OptionalDate;
    m_status->setDate(p.statusDate, QDate::currentDate());
    m_status->setToolTip(tr("Date used to decide whether tasks are on time. When not set, today is used."));
    m_calendar = new QComboBox;
    for (const Calendar &c : p.calendars) m_calendar->addItem(c.name, c.id);
    m_calendar->setCurrentIndex(m_calendar->findData(p.calendar));
    const auto number = [](double v, double min, double max, int decimals) {
        auto *s = new QDoubleSpinBox;
        s->setRange(min, max);
        s->setDecimals(decimals);
        s->setValue(v);
        return s;
    };
    m_budget = number(p.budget, 0, 1e12, 2);
    m_hours = number(p.minutesPerDay / 60.0, 0.25, 24, 2);
    m_days = number(p.daysPerWeek, 1, 7, 0);
    m_month = number(p.daysPerMonth, 1, 31, 0);
    m_notes = new QPlainTextEdit(p.notes);
    auto *f = new QFormLayout(this);
    f->addRow(tr("Name"), m_name);
    f->addRow(tr("Manager"), m_manager);
    f->addRow(tr("Start date"), m_start);
    f->addRow(tr("Finish date"), new QLabel(dateText(t.finish)));
    f->addRow(tr("Status date"), m_status);
    f->addRow(tr("Calendar"), m_calendar);
    f->addRow(tr("Budget"), m_budget);
    f->addRow(tr("Currency symbol"), m_currency);
    f->addRow(tr("WBS code prefix"), m_prefix);
    f->addRow(tr("Hours per day"), m_hours);
    f->addRow(tr("Days per week"), m_days);
    f->addRow(tr("Days per month"), m_month);
    f->addRow(tr("Notes"), m_notes);
    f->addRow(okCancel(this));
}

void ProjectDialog::accept()
{
    m_doc->edit(tr("Project information"), [&](Project &p) {
        p.name = m_name->text().trimmed();
        p.manager = m_manager->text().trimmed();
        p.currency = m_currency->text().trimmed();
        p.wbsPrefix = m_prefix->text().trimmed();
        p.start = m_start->date();
        p.statusDate = m_status->date();
        p.calendar = m_calendar->currentData().toString();
        p.budget = m_budget->value();
        p.minutesPerDay = qRound(m_hours->value() * 60);
        p.daysPerWeek = int(m_days->value());
        p.daysPerMonth = int(m_month->value());
        p.notes = m_notes->toPlainText();
    });
    QDialog::accept();
}

// ---------------------------------------------------------------- ResourceDialog

ResourceDialog::ResourceDialog(Document *doc, const QString &id, QWidget *parent) : QDialog(parent), m_doc(doc), m_id(id)
{
    const Project &p = doc->project();
    const Resource &r = p.resources[p.resourceIndex(id)];
    setWindowTitle(tr("Resource information – %1").arg(r.name));
    resize(620, 640);
    m_name = new QLineEdit(r.name);
    m_initials = new QLineEdit(r.initials);
    m_group = new QLineEdit(r.group);
    m_email = new QLineEdit(r.email);
    m_type = new QComboBox;
    m_type->addItems({tr("Work (people, machines)"), tr("Material"), tr("Cost")});
    m_type->setCurrentIndex(int(r.type));
    m_units = new QDoubleSpinBox;
    m_units->setRange(0, 100000);
    m_units->setDecimals(0);
    m_units->setSuffix("%");
    m_units->setValue(r.maxUnits * 100);
    m_rate = new QDoubleSpinBox;
    m_rate->setRange(0, 1e9);
    m_rate->setValue(r.rate);
    m_perUse = new QDoubleSpinBox;
    m_perUse->setRange(0, 1e9);
    m_perUse->setValue(r.costPerUse);
    m_calendar = new QComboBox;
    m_calendar->addItem(tr("Project calendar"), QString());
    for (const Calendar &c : p.calendars) m_calendar->addItem(c.name, c.id);
    m_calendar->setCurrentIndex(qMax(0, m_calendar->findData(r.calendar)));
    m_daysOff = new ExceptionsEditor(false);
    const auto showCalendar = [this](const QVector<CalendarException> &e) {
        const Calendar *c = m_doc->project().findCalendar(m_calendar->currentData().toString());
        m_daysOff->setData(c ? *c : m_doc->project().baseCalendar(), e);
    };
    showCalendar(r.daysOff);
    connect(m_calendar, &QComboBox::currentIndexChanged, this, [this, showCalendar] { showCalendar(m_daysOff->exceptions()); });

    auto *general = new QWidget;
    auto *f = new QFormLayout(general);
    f->addRow(tr("Name"), m_name);
    f->addRow(tr("Type"), m_type);
    f->addRow(tr("Initials"), m_initials);
    f->addRow(tr("Group"), m_group);
    f->addRow(tr("E-mail"), m_email);
    f->addRow(tr("Maximum units"), m_units);
    f->addRow(tr("Rate (per hour / per unit)"), m_rate);
    f->addRow(tr("Cost per use"), m_perUse);
    f->addRow(tr("Calendar"), m_calendar);
    auto *off = new QWidget;
    (new QVBoxLayout(off))->addWidget(m_daysOff);
    auto *tabs = new QTabWidget;
    tabs->addTab(general, tr("General"));
    tabs->addTab(off, tr("Days off"));
    auto *v = new QVBoxLayout(this);
    v->addWidget(tabs);
    v->addWidget(okCancel(this));
    connect(m_type, &QComboBox::currentIndexChanged, this, &ResourceDialog::typeChanged);
    typeChanged();
}

void ResourceDialog::typeChanged()
{
    const auto t = ResourceType(m_type->currentIndex());
    m_units->setEnabled(t == ResourceType::Work);
    m_calendar->setEnabled(t == ResourceType::Work);
    m_daysOff->setEnabled(t == ResourceType::Work);
    m_rate->setEnabled(t != ResourceType::Cost);
    m_perUse->setEnabled(t != ResourceType::Cost);
}

void ResourceDialog::accept()
{
    m_doc->edit(tr("Edit resource"), [&](Project &p) {
        const int i = p.resourceIndex(m_id);
        if (i < 0) return;
        Resource &r = p.resources[i];
        if (!m_name->text().trimmed().isEmpty()) r.name = m_name->text().trimmed();
        r.initials = m_initials->text().trimmed();
        r.group = m_group->text().trimmed();
        r.email = m_email->text().trimmed();
        r.type = ResourceType(m_type->currentIndex());
        r.maxUnits = m_units->value() / 100;
        r.rate = m_rate->value();
        r.costPerUse = m_perUse->value();
        r.calendar = m_calendar->currentData().toString();
        r.daysOff = m_daysOff->exceptions();
    });
    QDialog::accept();
}

} // namespace pp::ui
