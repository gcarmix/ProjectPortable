#include "ganttchart.h"
#include <QApplication>
#include <QHelpEvent>
#include <QMouseEvent>
#include <QPageLayout>
#include <QPainter>
#include <QPainterPath>
#include <QPdfWriter>
#include <QScrollBar>
#include <QToolTip>

namespace pp::ui {

// ---------------------------------------------------------------- time scale

namespace {
enum Unit { DayU, WeekU, MonthU, QuarterU, YearU };

QDate floorTo(Unit u, const QDate &d)
{
    switch (u) {
    case DayU: return d;
    case WeekU: return d.addDays(1 - d.dayOfWeek());
    case MonthU: return QDate(d.year(), d.month(), 1);
    case QuarterU: return QDate(d.year(), (d.month() - 1) / 3 * 3 + 1, 1);
    case YearU: return QDate(d.year(), 1, 1);
    }
    return d;
}
QDate nextOf(Unit u, const QDate &d)
{
    switch (u) {
    case DayU: return d.addDays(1);
    case WeekU: return d.addDays(7);
    case MonthU: return d.addMonths(1);
    case QuarterU: return d.addMonths(3);
    case YearU: return d.addYears(1);
    }
    return d;
}
QString unitLabel(Unit u, const QDate &d, double width)
{
    const QLocale l;
    switch (u) {
    case DayU: return width >= 40 ? l.toString(d, "ddd d") : width >= 17 ? QString::number(d.day()) : l.dayName(d.dayOfWeek(), QLocale::NarrowFormat);
    case WeekU: return width >= 90 ? l.toString(d, "d MMMM yyyy") : l.toString(d, "d");
    case MonthU: return width >= 90 ? l.toString(d, "MMMM yyyy") : width >= 28 ? l.toString(d, "MMM") : l.standaloneMonthName(d.month(), QLocale::NarrowFormat);
    case QuarterU: return (width >= 60 ? QObject::tr("Q%1 %2") : QObject::tr("Q%1")).arg((d.month() - 1) / 3 + 1).arg(d.year());
    case YearU: return QString::number(d.year());
    }
    return {};
}
} // namespace

void TimeScale::paintHeader(QPainter &p, const QRectF &area, double scroll) const
{
    p.save();
    p.setClipRect(area);
    p.fillRect(area, QColor("#f7f7f7"));
    const std::pair<Unit, Unit> tiers = ppd >= 11 ? std::pair{WeekU, DayU} : ppd >= 2.6 ? std::pair{MonthU, WeekU} : ppd >= 0.45 ? std::pair{YearU, MonthU} : std::pair{YearU, QuarterU};
    const double h = area.height() / 2;
    QFont f = p.font();
    f.setPixelSize(11);
    p.setFont(f);
    for (int t = 0; t < 2; ++t) {
        const Unit u = t ? tiers.second : tiers.first;
        const double y = area.top() + t * h;
        for (QDate d = floorTo(u, dateAt(scroll)); x(d) - scroll < area.width(); d = nextOf(u, d)) {
            const double x1 = area.left() + x(d) - scroll, x2 = area.left() + x(nextOf(u, d)) - scroll;
            p.setPen(col::axis);
            p.drawLine(QPointF(x1, y), QPointF(x1, y + h));
            p.setPen(col::ink);
            const QRectF r(x1, y, x2 - x1, h);
            // The label of a partly visible period stays readable at the left edge.
            const QRectF vis = t ? r : r.intersected(area);
            const QString s = unitLabel(u, d, x2 - x1);
            if (p.fontMetrics().horizontalAdvance(s) <= vis.width() + 1) p.drawText(vis, t ? int(Qt::AlignCenter) : int(Qt::AlignVCenter | Qt::AlignLeft) , (t ? "" : " ") + s);
        }
        p.setPen(col::axis);
        p.drawLine(QPointF(area.left(), y + h - 0.5), QPointF(area.right(), y + h - 0.5));
    }
    p.restore();
}

void TimeScale::paintNonWorking(QPainter &p, const QRectF &area, double scroll, const WorkTime &w) const
{
    if (ppd < 2.6) return;
    for (QDate d = dateAt(scroll); x(d) - scroll < area.width(); d = d.addDays(1))
        if (w.hours(d).isEmpty()) p.fillRect(QRectF(area.left() + x(d) - scroll, area.top(), ppd, area.height()), QColor("#f0f0f0"));
}

// ---------------------------------------------------------------- chart

GanttChart::GanttChart(TaskTable *table, QWidget *parent) : QAbstractScrollArea(parent), m_table(table)
{
    setFrameShape(NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    viewport()->setMouseTracking(true);
    connect(table->taskModel()->document(), &Document::changed, this, &GanttChart::refresh);
    connect(table, &TaskTable::layoutChangedByUser, this, &GanttChart::refresh);
    connect(table->selectionModel(), &QItemSelectionModel::selectionChanged, viewport(), qOverload<>(&QWidget::update));
    connect(table->verticalScrollBar(), &QScrollBar::rangeChanged, this, &GanttChart::updateScrollBars);
    connect(table->verticalScrollBar(), &QScrollBar::valueChanged, verticalScrollBar(), &QScrollBar::setValue);
    connect(verticalScrollBar(), &QScrollBar::valueChanged, table->verticalScrollBar(), &QScrollBar::setValue);
    refresh();
}

void GanttChart::setOptions(const GanttOptions &o)
{
    m_opt = o;
    viewport()->update();
}

void GanttChart::refresh()
{
    // Keep the visible date in place when the range of the project changes.
    const QDate left = m_scale.origin.isValid() ? m_scale.dateAt(horizontalScrollBar()->value()) : QDate();
    m_rows = m_table->visibleTasks();
    const QDate first = dateOf(qMin(schedule().total.start, toMinutes(project().start)));
    m_scale.origin = floorTo(WeekU, first).addDays(-7);
    m_days = int(m_scale.origin.daysTo(dateOf(schedule().total.finish))) + 45;
    updateScrollBars();
    if (left.isValid()) horizontalScrollBar()->setValue(int(m_scale.x(left)));
    if (m_mode != None) {
        m_mode = None; // the project changed below the mouse
        m_task = -1;
    }
    viewport()->update();
}

void GanttChart::updateScrollBars()
{
    horizontalScrollBar()->setRange(0, qMax(0, int(m_days * m_scale.ppd) - viewport()->width()));
    horizontalScrollBar()->setPageStep(viewport()->width());
    horizontalScrollBar()->setSingleStep(qMax(10, int(m_scale.ppd)));
    const QScrollBar *v = m_table->verticalScrollBar();
    verticalScrollBar()->setRange(v->minimum(), v->maximum());
    verticalScrollBar()->setPageStep(v->pageStep());
    verticalScrollBar()->setSingleStep(kRowHeight);
    verticalScrollBar()->setValue(v->value());
}

void GanttChart::resizeEvent(QResizeEvent *) { updateScrollBars(); }

void GanttChart::setZoom(double ppd)
{
    ppd = qBound(0.25, ppd, 80.0);
    if (qFuzzyCompare(ppd, m_scale.ppd)) return;
    const double center = (horizontalScrollBar()->value() + viewport()->width() / 2.0) / m_scale.ppd;
    m_scale.ppd = ppd;
    updateScrollBars();
    horizontalScrollBar()->setValue(int(center * ppd - viewport()->width() / 2.0));
    viewport()->update();
    emit zoomChanged(ppd);
}

void GanttChart::zoomToFit()
{
    const TaskCalc &t = schedule().total;
    const double days = dateOf(t.start).daysTo(dateOf(t.finish)) + 1;
    setZoom(viewport()->width() * 0.85 / qMax(5.0, days));
    scrollToDate(dateOf(t.start));
}

void GanttChart::scrollToDate(const QDate &d) { horizontalScrollBar()->setValue(int(m_scale.x(d) - viewport()->width() * 0.05)); }

double GanttChart::timeX(const TimeScale &s, Minutes t) const
{
    const QDate d = dateOf(t);
    const int m = minuteOfDay(t);
    const DayHours &h = schedule().time.hours(d);
    double f = m / 1440.0;
    if (!h.isEmpty()) {
        int before = 0, all = 0;
        for (const Interval &i : h) {
            before += qBound(0, m - i.from, i.to - i.from);
            all += i.to - i.from;
        }
        f = double(before) / all;
    }
    return s.x(d) + f * s.ppd;
}

QRectF GanttChart::barRect(const TimeScale &s, int i, double y) const
{
    const TaskCalc &c = schedule().tasks[i];
    const double x1 = timeX(s, c.start), x2 = timeX(s, c.finish);
    if (c.milestone && !c.summary) return QRectF(x1 - 7, y + kRowHeight / 2.0 - 7, 14, 14);
    return QRectF(x1, y + 5, qMax(2.0, x2 - x1), 12);
}

void GanttChart::paintRows(QPainter &p, const QRectF &area, const TimeScale &s, const QVector<int> &rows, double sx, double sy) const
{
    const Project &pr = project();
    const Schedule &sc = schedule();
    p.save();
    p.setClipRect(area);
    p.fillRect(area, Qt::white);
    s.paintNonWorking(p, area, sx, sc.time);
    p.translate(area.left() - sx, area.top() - sy);

    const int firstRow = qMax(0, int(sy / kRowHeight)), lastRow = qMin<int>(rows.size() - 1, int((sy + area.height()) / kRowHeight));
    p.setPen(QColor("#f0f0f0"));
    for (int k = firstRow; k <= lastRow; ++k) p.drawLine(QPointF(sx, (k + 1) * kRowHeight - 1), QPointF(sx + area.width(), (k + 1) * kRowHeight - 1));

    // Status date
    const double now = s.x(sc.statusDate);
    p.setPen(QPen(col::orange, 1.5, Qt::DashLine));
    p.drawLine(QPointF(now, sy), QPointF(now, sy + area.height()));

    p.setRenderHint(QPainter::Antialiasing);
    QHash<int, int> rowOf;
    for (int k = 0; k < rows.size(); ++k) rowOf.insert(rows[k], k);
    QHash<QString, int> idx;
    for (int i = 0; i < pr.tasks.size(); ++i) idx.insert(pr.tasks[i].id, i);

    // Links
    if (m_opt.links) {
        for (int k = 0; k < rows.size(); ++k) {
            for (const Link &l : pr.tasks[rows[k]].links) {
                const int a = idx.value(l.pred, -1), ka = rowOf.value(a, -1);
                if (ka < 0 || (ka < firstRow && k < firstRow) || (ka > lastRow && k > lastRow)) continue;
                const QRectF ra = barRect(s, a, ka * kRowHeight), rb = barRect(s, rows[k], k * kRowHeight);
                const bool crit = m_opt.critical && sc.tasks[a].critical && sc.tasks[rows[k]].critical;
                const bool fromEnd = l.type == LinkType::FS || l.type == LinkType::FF, toStart = l.type == LinkType::FS || l.type == LinkType::SS;
                const bool diamond = sc.tasks[a].milestone && !sc.tasks[a].summary;
                const double x1 = diamond ? ra.center().x() : fromEnd ? ra.right() : ra.left(), y1 = ra.center().y();
                const double y2 = rb.center().y(), dir = k > ka ? 1 : -1;
                double tipX = toStart ? rb.left() : rb.right(), tipY = y2;
                QPolygonF path{{x1, y1}}, tip;
                if (l.type == LinkType::FS && (sc.tasks[rows[k]].milestone ? rb.center().x() : rb.left()) >= x1 - 1) { // down into the top of the successor
                    tipX = sc.tasks[rows[k]].milestone ? rb.center().x() : qMax(x1, rb.left()) + 5;
                    if (tipX > rb.right() && !sc.tasks[rows[k]].milestone) tipX = rb.center().x();
                    tipY = dir > 0 ? rb.top() : rb.bottom();
                    path << QPointF(tipX, y1) << QPointF(tipX, tipY);
                    tip << QPointF(tipX, tipY) << QPointF(tipX - 3.5, tipY - 5 * dir) << QPointF(tipX + 3.5, tipY - 5 * dir);
                } else {
                    const double out = fromEnd ? 7 : -7, in = toStart ? -9 : 9;
                    if (fromEnd == toStart) { // S-shaped
                        const double mid = (ka + (dir > 0 ? 1 : 0)) * kRowHeight - 0.5;
                        path << QPointF(x1 + out, y1) << QPointF(x1 + out, mid) << QPointF(tipX + in, mid) << QPointF(tipX + in, y2) << QPointF(tipX, y2);
                    } else {
                        const double xm = fromEnd ? qMax(x1, tipX) + 9 : qMin(x1, tipX) - 9;
                        path << QPointF(xm, y1) << QPointF(xm, y2) << QPointF(tipX, y2);
                    }
                    const double a2 = toStart ? -5 : 5;
                    tip << QPointF(tipX, y2) << QPointF(tipX + a2, y2 - 3.5) << QPointF(tipX + a2, y2 + 3.5);
                }
                const QColor c = crit ? col::critical : QColor("#5a6b7c");
                p.setPen(QPen(c, 1.2));
                p.setBrush(Qt::NoBrush);
                p.drawPolyline(path);
                p.setPen(Qt::NoPen);
                p.setBrush(c);
                p.drawPolygon(tip);
            }
        }
    }

    QFont f = p.font();
    f.setPixelSize(11);
    p.setFont(f);
    for (int k = firstRow; k <= lastRow; ++k) {
        const int i = rows[k];
        const Task &t = pr.tasks[i];
        const TaskCalc &c = sc.tasks[i];
        const double y = k * kRowHeight;
        const QRectF r = barRect(s, i, y);
        const bool crit = m_opt.critical && c.critical;
        if (m_opt.baseline && t.baseline.isSet()) {
            const double b1 = timeX(s, t.baseline.start), b2 = timeX(s, t.baseline.finish);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor("#a6a6a6"));
            if (c.milestone && !c.summary) p.drawPolygon(QPolygonF({{b1, y + 16}, {b1 + 4, y + 20}, {b1, y + 24}, {b1 - 4, y + 20}}));
            else p.drawRect(QRectF(b1, y + 18.5, qMax(2.0, b2 - b1), 3.5));
        }
        p.setPen(Qt::NoPen);
        if (c.summary) {
            p.setBrush(QColor("#3c3c3c"));
            const double l = r.left(), e = r.right(), w = qMin(6.0, r.width() / 2);
            p.drawPolygon(QPolygonF({{l, y + 6}, {e, y + 6}, {e, y + 16}, {e - w, y + 11}, {l + w, y + 11}, {l, y + 16}}));
            if (c.percent > 0) {
                p.setBrush(col::blueLight);
                p.drawRect(QRectF(l + 1, y + 7.5, (r.width() - 2) * c.percent / 100, 2));
            }
        } else if (c.milestone) {
            p.setBrush(t.percent == 100 ? col::good : crit ? col::critical : QColor("#262626"));
            const QPointF m = r.center();
            p.drawPolygon(QPolygonF({{m.x(), m.y() - 7}, {m.x() + 7, m.y()}, {m.x(), m.y() + 7}, {m.x() - 7, m.y()}}));
        } else {
            p.setPen(QPen(crit ? col::critical : col::blue, 1));
            p.setBrush(crit ? col::criticalLight : col::blueLight);
            p.drawRoundedRect(r, 2, 2);
            if (t.percent > 0) {
                p.setPen(Qt::NoPen);
                p.setBrush(crit ? col::criticalDark : col::blueDark);
                p.drawRect(QRectF(r.left(), r.top() + 3.5, r.width() * t.percent / 100, 5));
            }
        }
        if (m_opt.names && !c.summary) {
            const QString text = c.milestone ? QLocale().toString(dateOf(c.start), "d MMM") : assignmentsText(pr, t);
            if (!text.isEmpty()) { // keep labels readable where links cross them
                const double w = p.fontMetrics().horizontalAdvance(text), dl = t.deadline.isValid() ? s.x(t.deadline.addDays(1)) : -1;
                double tx = r.right() + 8;
                if (dl > tx - 6 && dl < tx + w + 6) tx = dl + 8; // step over the deadline marker
                p.fillRect(QRectF(tx - 1, y + 5, w + 2, 14), QColor(255, 255, 255, 200));
                p.setPen(col::inkSoft);
                p.drawText(QPointF(tx, y + 15), text);
            }
        }
        if (t.deadline.isValid()) {
            const double x = s.x(t.deadline.addDays(1));
            p.setPen(Qt::NoPen);
            p.setBrush(c.finish > toMinutes(t.deadline, kDay) ? col::critical : col::good);
            p.drawPolygon(QPolygonF({{x - 4.5, y + 9}, {x + 4.5, y + 9}, {x, y + 16}}));
        }
    }
    p.restore();
}

void GanttChart::paintEvent(QPaintEvent *)
{
    QPainter p(viewport());
    const QRectF all = viewport()->rect(), head(0, 0, all.width(), kHeaderHeight), body(0, kHeaderHeight, all.width(), all.height() - kHeaderHeight);
    const double sx = horizontalScrollBar()->value(), sy = verticalScrollBar()->value();
    m_scale.paintHeader(p, head, sx);
    paintRows(p, body, m_scale, m_rows, sx, sy);

    p.setClipRect(body);
    const QStringList sel = m_table->selectedIds();
    for (int k = 0; k < m_rows.size(); ++k)
        if (sel.contains(project().tasks[m_rows[k]].id)) p.fillRect(QRectF(0, body.top() + k * kRowHeight - sy, all.width(), kRowHeight - 1), QColor(49, 117, 47, 22));

    if (m_mode == None || m_mode == Pending || m_task < 0) return;
    // Drag feedback
    p.setRenderHint(QPainter::Antialiasing);
    const int k = m_rows.indexOf(m_task);
    QRectF r = barRect(m_scale, m_task, k * kRowHeight).translated(-sx, body.top() - sy);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(col::brand, 2, Qt::DashLine));
    if (m_mode == Move) {
        p.drawRoundedRect(r.translated(m_delta * m_scale.ppd, 0), 2, 2);
    } else if (m_mode == Resize) {
        r.setRight(qMax(r.left() + 3, r.right() + m_delta * m_scale.ppd));
        p.drawRoundedRect(r, 2, 2);
    } else if (m_mode == Progress) {
        p.fillRect(QRectF(r.left(), r.top() + 3, r.width() * m_delta / 100, 6), col::brand);
    } else {
        p.setPen(QPen(col::brand, 2));
        p.drawLine(r.center(), QPointF(m_pos));
        p.drawEllipse(QPointF(m_pos), 4, 4);
        if (m_target >= 0) p.drawRoundedRect(barRect(m_scale, m_target, m_rows.indexOf(m_target) * kRowHeight).translated(-sx, body.top() - sy).adjusted(-3, -3, 3, 3), 3, 3);
    }
}

QPointF GanttChart::contentPos(const QPoint &pos) const
{
    return {double(pos.x() + horizontalScrollBar()->value()), double(pos.y() - kHeaderHeight + verticalScrollBar()->value())};
}

int GanttChart::taskAt(const QPoint &pos, Part *part) const
{
    *part = Nothing;
    if (pos.y() < kHeaderHeight) return -1;
    const QPointF c = contentPos(pos);
    const int k = int(c.y() / kRowHeight);
    if (k < 0 || k >= m_rows.size()) return -1;
    const int i = m_rows[k];
    const QRectF r = barRect(m_scale, i, k * kRowHeight);
    const TaskCalc &t = schedule().tasks[i];
    if (c.x() < r.left() - 4 || c.x() > r.right() + 6) return i;
    *part = Body;
    if (!t.summary && !t.milestone) {
        const double px = r.left() + r.width() * project().tasks[i].percent / 100;
        if (c.x() > r.right() - 5) *part = RightEdge;
        else if (r.width() > 20 && qAbs(c.x() - px) < 5) *part = ProgressEdge;
    }
    return i;
}

void GanttChart::mousePressEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton) return;
    Part part;
    const int i = taskAt(e->pos(), &part);
    if (i < 0) return;
    m_table->setCurrentId(project().tasks[i].id);
    m_task = i;
    m_press = m_pos = e->pos();
    m_target = -1;
    m_delta = 0;
    m_mode = part == Nothing ? None : part == RightEdge ? Resize : part == ProgressEdge ? Progress : Pending;
    if (m_mode == Progress) m_delta = project().tasks[i].percent;
}

void GanttChart::mouseMoveEvent(QMouseEvent *e)
{
    m_pos = e->pos();
    if (m_mode == None) {
        Part part;
        taskAt(m_pos, &part);
        viewport()->setCursor(part == RightEdge ? Qt::SizeHorCursor : part == ProgressEdge ? Qt::SplitHCursor : part == Body ? Qt::PointingHandCursor : Qt::ArrowCursor);
        return;
    }
    const QPoint d = m_pos - m_press;
    if (m_mode == Pending) {
        if (d.manhattanLength() < QApplication::startDragDistance()) return;
        m_mode = qAbs(d.y()) > qAbs(d.x()) || schedule().tasks[m_task].summary ? LinkTo : Move;
    }
    const TaskCalc &c = schedule().tasks[m_task];
    QString tip;
    if (m_mode == Move && qAbs(d.y()) > kRowHeight * 2 / 3) m_mode = LinkTo; // the pointer left the row: draw a link
    if (m_mode == Move) {
        m_delta = qRound(d.x() / m_scale.ppd);
        tip = tr("Start: %1").arg(dateText(dateOf(c.start).addDays(m_delta)));
    } else if (m_mode == Resize) {
        m_delta = qRound(d.x() / m_scale.ppd);
        tip = tr("Finish: %1").arg(dateText(dateOf(c.finish).addDays(m_delta)));
    } else if (m_mode == Progress) {
        const QRectF r = barRect(m_scale, m_task, 0);
        m_delta = qBound(0, qRound((contentPos(m_pos).x() - r.left()) / r.width() * 20) * 5, 100);
        tip = tr("Done: %1%").arg(m_delta);
    } else {
        Part part;
        m_target = taskAt(m_pos, &part);
        if (m_target == m_task || part == Nothing) m_target = -1;
        tip = m_target < 0 ? tr("Drop on another bar to link the tasks") : tr("Link \"%1\" to \"%2\"").arg(project().tasks[m_task].name, project().tasks[m_target].name);
    }
    QToolTip::showText(e->globalPosition().toPoint() + QPoint(12, 12), tip, viewport());
    viewport()->update();
}

void GanttChart::mouseReleaseEvent(QMouseEvent *)
{
    const Mode mode = m_mode;
    const int task = m_task, target = m_target, delta = m_delta;
    m_mode = None;
    m_task = -1;
    viewport()->update();
    if (mode == None || mode == Pending || task < 0) return;
    Document *doc = m_table->taskModel()->document();
    const Schedule s = doc->schedule();
    if (mode == Move && delta) {
        doc->edit(tr("Move task"), [&](Project &p) { setStartDate(p, task, dateOf(s.tasks[task].start).addDays(delta)); });
    } else if (mode == Resize && delta) {
        bool ok = true;
        doc->edit(tr("Change duration"), [&](Project &p) { ok = setFinishDate(p, s, task, dateOf(s.tasks[task].finish).addDays(delta)); });
        if (!ok) emit message(tr("The finish date must not be earlier than the start date."));
    } else if (mode == Progress) {
        doc->edit(tr("Update progress"), [&](Project &p) { setPercent(p, s, task, delta); });
    } else if (mode == LinkTo && target >= 0) {
        const QString a = project().tasks[task].id, b = project().tasks[target].id;
        if (project().wouldCycle(a, b)) emit message(tr("These tasks cannot be linked: it would create a circular dependency."));
        else doc->edit(tr("Link tasks"), [&](Project &p) { p.tasks[target].links.append({a}); });
    }
}

void GanttChart::mouseDoubleClickEvent(QMouseEvent *e)
{
    Part part;
    const int i = taskAt(e->pos(), &part);
    m_mode = None;
    if (i >= 0) emit openTask(project().tasks[i].id);
}

void GanttChart::wheelEvent(QWheelEvent *e)
{
    if (e->modifiers() & Qt::ControlModifier) {
        setZoom(m_scale.ppd * std::pow(1.2, e->angleDelta().y() / 120.0));
        e->accept();
    } else if (e->modifiers() & Qt::ShiftModifier) {
        const int d = e->angleDelta().y() ? e->angleDelta().y() : e->angleDelta().x();
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - d);
    } else {
        QAbstractScrollArea::wheelEvent(e);
    }
}

bool GanttChart::viewportEvent(QEvent *e)
{
    if (e->type() == QEvent::ToolTip) {
        auto *h = static_cast<QHelpEvent *>(e);
        Part part;
        const int i = taskAt(h->pos(), &part);
        if (i < 0 || part == Nothing) {
            QToolTip::hideText();
            return true;
        }
        const Task &t = project().tasks[i];
        const TaskCalc &c = schedule().tasks[i];
        QString s = QStringLiteral("<b>%1 %2</b><br>").arg(c.wbs, t.name.toHtmlEscaped())
                  + tr("%1 → %2 (%3)<br>Done %4%, expected %5% – %6<br>Work: planned %7, effective %8")
                        .arg(dateText(c.start), dateText(c.finish), project().formatDuration(c.duration)).arg(qRound(c.percent)).arg(qRound(c.expectedPercent))
                        .arg(statusText(c), Project::formatWork(c.work), Project::formatWork(c.actualWork));
        for (const QString &r : c.reasons) s += QStringLiteral("<br>") + r.toHtmlEscaped();
        if (!c.warnings.isEmpty()) s += QStringLiteral("<br>⚠ ") + warningsText(c).toHtmlEscaped();
        QToolTip::showText(h->globalPos(), s, viewport());
        return true;
    }
    return QAbstractScrollArea::viewportEvent(e);
}

bool GanttChart::exportPdf(const QString &file)
{
    QPdfWriter pdf(file);
    pdf.setPageLayout(QPageLayout(QPageSize(QPageSize::A3), QPageLayout::Landscape, QMarginsF(10, 10, 10, 10), QPageLayout::Millimeter));
    pdf.setTitle(project().name);
    pdf.setCreator(QStringLiteral("ProjectPortable"));
    pdf.setResolution(96);
    QPainter p;
    if (!p.begin(&pdf)) return false;
    const double W = pdf.width(), H = pdf.height(), title = 34, tableW = 520;
    const Schedule &sc = schedule();
    TimeScale s;
    s.origin = dateOf(sc.total.start).addDays(-1);
    s.ppd = qMin(40.0, (W - tableW - 90) / double(s.origin.daysTo(dateOf(sc.total.finish)) + 2));
    const int perPage = int((H - title - kHeaderHeight) / kRowHeight), pages = qMax(1, int((m_rows.size() + perPage - 1) / perPage));
    const struct { QString name; double w; } cols[] = {{"#", 30}, {tr("Task name"), 200}, {tr("Duration"), 60}, {tr("Start"), 115}, {tr("Finish"), 115}};
    QFont f(font());
    for (int page = 0; page < pages; ++page) {
        if (page) pdf.newPage();
        f.setPixelSize(16);
        f.setBold(true);
        p.setFont(f);
        p.setPen(col::ink);
        p.drawText(QRectF(0, 0, W, title), Qt::AlignLeft | Qt::AlignTop, project().name);
        f.setPixelSize(11);
        f.setBold(false);
        p.setFont(f);
        p.drawText(QRectF(0, 0, W, title), Qt::AlignRight | Qt::AlignTop, tr("%1 – page %2 of %3").arg(dateText(QDate::currentDate())).arg(page + 1).arg(pages));
        double x = 0;
        p.fillRect(QRectF(0, title, tableW, kHeaderHeight), QColor("#f7f7f7"));
        for (const auto &c : cols) {
            p.drawText(QRectF(x, title, c.w, kHeaderHeight), Qt::AlignCenter, c.name);
            x += c.w;
        }
        const QVector<int> rows = m_rows.mid(page * perPage, perPage);
        for (int k = 0; k < rows.size(); ++k) {
            const Task &t = project().tasks[rows[k]];
            const TaskCalc &c = sc.tasks[rows[k]];
            const QString text[] = {QString::number(rows[k] + 1), t.name, project().formatDuration(c.duration), dateText(c.start), dateText(c.finish)};
            const double y = title + kHeaderHeight + k * kRowHeight;
            x = 0;
            f.setBold(c.summary);
            p.setFont(f);
            for (int n = 0; n < 5; ++n) {
                const double in = n == 1 ? 4 + c.level * 12 : 2;
                p.setPen(col::ink);
                p.drawText(QRectF(x + in, y, cols[n].w - in - 4, kRowHeight), int(Qt::AlignVCenter) | int(n == 1 ? Qt::AlignLeft : Qt::AlignRight),
                           p.fontMetrics().elidedText(text[n], Qt::ElideRight, int(cols[n].w - in - 4)));
                x += cols[n].w;
            }
            p.setPen(col::grid);
            p.drawLine(QPointF(0, y + kRowHeight - 1), QPointF(tableW, y + kRowHeight - 1));
        }
        f.setBold(false);
        p.setFont(f);
        s.paintHeader(p, QRectF(tableW, title, W - tableW, kHeaderHeight), 0);
        paintRows(p, QRectF(tableW, title + kHeaderHeight, W - tableW, qMax<qsizetype>(1, rows.size()) * kRowHeight), s, rows, 0, 0);
    }
    return p.end();
}

} // namespace pp::ui
