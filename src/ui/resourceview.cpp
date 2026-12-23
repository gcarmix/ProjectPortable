#include "resourceview.h"
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QHeaderView>
#include <QHelpEvent>
#include <QLabel>
#include <QPainter>
#include <QScrollBar>
#include <QSplitter>
#include <QStyledItemDelegate>
#include <QTableView>
#include <QToolTip>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QWheelEvent>

namespace pp::ui {

// ---------------------------------------------------------------- model

ResourceModel::ResourceModel(Document *doc, QObject *parent) : QAbstractTableModel(parent), m_doc(doc), m_rows(doc->project().resources.size())
{
    connect(doc, &Document::changed, this, [this] {
        const int n = m_doc->project().resources.size();
        if (n == m_rows) {
            emit dataChanged(index(0, 0), index(n, ColumnCount - 1));
        } else {
            beginResetModel();
            m_rows = n;
            endResetModel();
        }
    });
}

static QString typeName(ResourceType t)
{
    return t == ResourceType::Work ? ResourceModel::tr("Work") : t == ResourceType::Material ? ResourceModel::tr("Material") : ResourceModel::tr("Cost");
}

QVariant ResourceModel::headerData(int s, Qt::Orientation o, int role) const
{
    if (role != Qt::DisplayRole) return {};
    if (o == Qt::Vertical) return s < m_rows ? QVariant(s + 1) : QVariant(QStringLiteral("*"));
    static const char *h[] = {"Resource name", "Type", "Initials", "Group", "Max units", "Rate", "Cost/use", "Calendar", "Planned work", "Effective work", "Remaining work", "Planned cost", "Effective cost", "Peak load"};
    return tr(h[s]);
}

Qt::ItemFlags ResourceModel::flags(const QModelIndex &i) const
{
    const Qt::ItemFlags f = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
    if (i.row() >= m_rows) return i.column() == Name ? f | Qt::ItemIsEditable : f;
    if (i.column() == MaxUnits && m_doc->project().resources.value(i.row()).type != ResourceType::Work) return f;
    return i.column() <= CalendarCol ? f | Qt::ItemIsEditable : f;
}

QVariant ResourceModel::data(const QModelIndex &i, int role) const
{
    const Project &p = m_doc->project();
    if (i.row() >= m_rows || i.row() >= p.resources.size()) {
        if (i.column() != Name) return {};
        return role == Qt::DisplayRole ? QVariant(tr("Type a new resource here…")) : role == Qt::ForegroundRole ? QVariant(QColor("#9a9a9a")) : QVariant();
    }
    const Resource &r = p.resources[i.row()];
    const ResourceCalc &c = m_doc->schedule().resources[i.row()];
    const bool work = r.type == ResourceType::Work;
    if (role == Qt::TextAlignmentRole) return int((i.column() >= MaxUnits && i.column() != CalendarCol ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter);
    if (role == Qt::ForegroundRole && c.overloadedDays && (i.column() == Name || i.column() == Peak)) return col::critical;
    if (role == Qt::ToolTipRole && c.overloadedDays && (i.column() == Name || i.column() == Peak)) return tr("Overallocated on %n day(s)", nullptr, c.overloadedDays);
    if (role == Qt::EditRole) {
        switch (i.column()) {
        case Type: return int(r.type);
        case MaxUnits: return r.maxUnits * 100;
        case Rate: return r.rate;
        case PerUse: return r.costPerUse;
        case CalendarCol: return r.calendar;
        default: role = Qt::DisplayRole;
        }
    }
    if (role != Qt::DisplayRole) return {};
    switch (i.column()) {
    case Name: return r.name;
    case Type: return typeName(r.type);
    case Initials: return r.initials;
    case Group: return r.group;
    case MaxUnits: return work ? QStringLiteral("%1%").arg(qRound(r.maxUnits * 100)) : QString();
    case Rate: return r.type == ResourceType::Cost ? QString() : moneyText(p, r.rate) + (work ? tr("/h") : QString());
    case PerUse: return r.type == ResourceType::Cost ? QString() : moneyText(p, r.costPerUse);
    case CalendarCol: {
        if (!work) return {};
        const Calendar *cal = p.findCalendar(r.calendar);
        return (cal ? cal->name : tr("Project calendar")) + (r.daysOff.isEmpty() ? QString() : tr(" + days off"));
    }
    case PlannedWork: return work ? Project::formatWork(c.work) : QString();
    case ActualWork: return work ? Project::formatWork(c.actualWork) : QString();
    case RemainingWork: return work ? Project::formatWork(c.remainingWork) : QString();
    case Cost: return moneyText(p, c.cost);
    case ActualCost: return moneyText(p, c.actualCost);
    case Peak: return !work ? QString() : (c.overloadedDays ? QStringLiteral("⚠ ") : QString()) + QStringLiteral("%1%").arg(qRound(c.peak * 100));
    }
    return {};
}

bool ResourceModel::setData(const QModelIndex &i, const QVariant &v, int role)
{
    if (role != Qt::EditRole || v == data(i, Qt::EditRole)) return false;
    const QString text = v.toString().trimmed();
    if (i.row() >= m_rows) {
        if (text.isEmpty()) return false;
        return m_doc->edit(tr("New resource"), [&](Project &p) {
            Resource r;
            r.id = newId();
            r.name = text;
            r.initials = text.left(1).toUpper();
            p.resources.append(r);
        });
    }
    return m_doc->edit(tr("Change resource"), [&](Project &p) {
        Resource &r = p.resources[i.row()];
        switch (i.column()) {
        case Name: if (!text.isEmpty()) r.name = text; break;
        case Type: r.type = ResourceType(v.toInt()); break;
        case Initials: r.initials = text; break;
        case Group: r.group = text; break;
        case MaxUnits: r.maxUnits = v.toDouble() / 100; break;
        case Rate: r.rate = v.toDouble(); break;
        case PerUse: r.costPerUse = v.toDouble(); break;
        case CalendarCol: r.calendar = text; break;
        }
    });
}

namespace {
class ResourceDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &o, const QModelIndex &i) const override
    {
        const auto *m = static_cast<const ResourceModel *>(i.model());
        if (i.row() < m->document()->project().resources.size()) {
            if (i.column() == ResourceModel::Type || i.column() == ResourceModel::CalendarCol) {
                auto *c = new QComboBox(parent);
                if (i.column() == ResourceModel::Type) {
                    for (ResourceType t : {ResourceType::Work, ResourceType::Material, ResourceType::Cost}) c->addItem(typeName(t), int(t));
                } else {
                    c->addItem(ResourceModel::tr("Project calendar"), QString());
                    for (const Calendar &k : m->document()->project().calendars) c->addItem(k.name, k.id);
                }
                return c;
            }
            if (i.column() == ResourceModel::MaxUnits || i.column() == ResourceModel::Rate || i.column() == ResourceModel::PerUse) {
                auto *s = new QDoubleSpinBox(parent);
                s->setRange(0, i.column() == ResourceModel::MaxUnits ? 100000 : 1e9);
                if (i.column() == ResourceModel::MaxUnits) {
                    s->setSuffix("%");
                    s->setDecimals(0);
                    s->setSingleStep(10);
                }
                return s;
            }
        }
        return QStyledItemDelegate::createEditor(parent, o, i);
    }
    void setEditorData(QWidget *e, const QModelIndex &i) const override
    {
        if (auto *c = qobject_cast<QComboBox *>(e)) c->setCurrentIndex(qMax(0, c->findData(i.data(Qt::EditRole))));
        else QStyledItemDelegate::setEditorData(e, i);
    }
    void setModelData(QWidget *e, QAbstractItemModel *m, const QModelIndex &i) const override
    {
        if (auto *c = qobject_cast<QComboBox *>(e)) m->setData(i, c->currentData());
        else QStyledItemDelegate::setModelData(e, m, i);
    }
};
} // namespace

// ---------------------------------------------------------------- load chart

static constexpr int kAxis = 52, kLegend = 26;

LoadChart::LoadChart(Document *doc, QWidget *parent) : QAbstractScrollArea(parent), m_doc(doc)
{
    setFrameShape(NoFrame);
    setMinimumHeight(170);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scale.ppd = 26;
    connect(doc, &Document::changed, this, &LoadChart::updateRange);
    updateRange();
}

void LoadChart::setResource(const QString &id)
{
    m_id = id;
    updateRange();
    // Start where the resource has something to do.
    const int r = m_doc->project().resourceIndex(id);
    if (r >= 0 && !m_doc->schedule().resources[r].days.isEmpty())
        horizontalScrollBar()->setValue(int(m_scale.x(m_doc->schedule().resources[r].days.firstKey()) - 2 * m_scale.ppd));
}

void LoadChart::setZoom(double ppd)
{
    const QDate left = m_scale.dateAt(horizontalScrollBar()->value());
    m_scale.ppd = qBound(1.5, ppd, 60.0);
    updateRange();
    horizontalScrollBar()->setValue(int(m_scale.x(left)));
}

void LoadChart::updateRange()
{
    const Schedule &s = m_doc->schedule();
    QDate a = dateOf(s.total.start), b = dateOf(s.total.finish);
    for (const ResourceCalc &r : s.resources)
        if (!r.days.isEmpty()) {
            a = qMin(a, r.days.firstKey());
            b = qMax(b, r.days.lastKey());
        }
    m_scale.origin = a.addDays(1 - a.dayOfWeek() - 7);
    m_days = int(m_scale.origin.daysTo(b)) + 21;
    const int w = viewport()->width() - kAxis;
    horizontalScrollBar()->setRange(0, qMax(0, int(m_days * m_scale.ppd) - w));
    horizontalScrollBar()->setPageStep(w);
    horizontalScrollBar()->setSingleStep(30);
    viewport()->update();
}

QVector<LoadChart::Bucket> LoadChart::buckets() const
{
    QVector<Bucket> out;
    const int r = m_doc->project().resourceIndex(m_id);
    if (r < 0 || m_doc->project().resources[r].type != ResourceType::Work) return out;
    const ResourceCalc &c = m_doc->schedule().resources[r];
    const int step = m_scale.ppd >= 11 ? 1 : 7;
    QDate d = m_scale.dateAt(horizontalScrollBar()->value());
    if (step == 7) d = d.addDays(1 - d.dayOfWeek());
    for (; m_scale.x(d) - horizontalScrollBar()->value() < viewport()->width() - kAxis; d = d.addDays(step)) {
        Bucket b{d, step, 0, 0, 0};
        for (int k = 0; k < step; ++k) {
            const DayLoad l = c.days.value(d.addDays(k));
            b.planned += l.planned / 60;
            b.actual += l.actual / 60;
            b.capacity += c.capacity(d.addDays(k), m_doc->project().resources[r].maxUnits) / 60;
        }
        out.append(b);
    }
    return out;
}

void LoadChart::paintEvent(QPaintEvent *)
{
    QPainter p(viewport());
    const QRectF all = viewport()->rect();
    p.fillRect(all, Qt::white);
    QFont f = font();
    f.setPixelSize(11);
    p.setFont(f);
    const int ri = m_doc->project().resourceIndex(m_id);
    if (ri < 0 || m_doc->project().resources[ri].type != ResourceType::Work) {
        p.setPen(col::inkSoft);
        p.drawText(all, Qt::AlignCenter, ri < 0 ? tr("Select a resource to see its load") : tr("Only work resources have a load"));
        return;
    }
    // Legend
    double lx = kAxis;
    const auto key = [&](const QColor &c, const QString &t, bool lineKey = false) {
        if (lineKey) {
            p.setPen(QPen(c, 2));
            p.drawLine(QPointF(lx, 13), QPointF(lx + 14, 13));
        } else {
            p.fillRect(QRectF(lx + 2, 8, 10, 10), c);
        }
        p.setPen(col::inkSoft);
        p.drawText(QPointF(lx + 18, 17), t);
        lx += 18 + p.fontMetrics().horizontalAdvance(t) + 18;
    };
    key(col::blue, tr("Planned load"));
    key(col::critical, tr("Over capacity"));
    key(col::orange, tr("Effective work (logged)"));
    key(col::ink, tr("Capacity"), true);
    key(QColor(Qt::transparent), m_scale.ppd >= 11 ? tr("hours per day") : tr("hours per week"));

    const double sx = horizontalScrollBar()->value();
    m_scale.paintHeader(p, QRectF(kAxis, kLegend, all.width() - kAxis, 36), sx);
    const QRectF plot(kAxis, kLegend + 36, all.width() - kAxis, all.height() - kLegend - 36 - 4);
    const QVector<Bucket> bs = buckets();
    double top = m_scale.ppd >= 11 ? 8 : 40;
    const ResourceCalc &rc = m_doc->schedule().resources[ri];
    // The scale depends on the whole project so that it does not jump while scrolling.
    if (m_scale.ppd >= 11) {
        for (const DayLoad &l : rc.days) top = qMax(top, qMax(l.planned, l.actual) / 60);
    } else {
        QMap<QDate, DayLoad> weeks;
        for (auto it = rc.days.cbegin(); it != rc.days.cend(); ++it) {
            DayLoad &w = weeks[it.key().addDays(1 - it.key().dayOfWeek())];
            w.planned += it->planned;
            w.actual += it->actual;
        }
        for (const DayLoad &l : std::as_const(weeks)) top = qMax(top, qMax(l.planned, l.actual) / 60);
    }
    for (const Bucket &b : bs) top = qMax(top, b.capacity);
    static const double steps[] = {1, 2, 4, 5, 10, 20, 40, 50, 100, 200, 400, 500, 1000};
    double step = 1;
    for (double s : steps) {
        step = s;
        if (top * 1.1 / s <= 5) break;
    }
    top = std::ceil(top * 1.05 / step) * step;
    const auto y = [&](double v) { return plot.bottom() - v / top * (plot.height() - 8); };
    for (double v = 0; v <= top + 0.001; v += step) {
        p.setPen(v == 0 ? col::axis : col::grid);
        p.drawLine(QPointF(plot.left(), y(v)), QPointF(plot.right(), y(v)));
        p.setPen(col::inkSoft);
        p.drawText(QRectF(0, y(v) - 8, kAxis - 6, 16), Qt::AlignRight | Qt::AlignVCenter, tr("%1 h").arg(v));
    }
    p.setClipRect(plot);
    p.setRenderHint(QPainter::Antialiasing);
    const auto column = [&](double x, double w, double from, double to, const QColor &c) {
        if (to > from) p.fillRect(QRectF(x, y(to), w, y(from) - y(to)), c);
    };
    for (const Bucket &b : bs) {
        const double x = plot.left() + m_scale.x(b.from) - sx, w = b.days * m_scale.ppd, bw = qMin(24.0, (w - 6) / 2);
        const double mid = x + w / 2;
        column(mid - bw - 1, bw, 0, qMin(b.planned, b.capacity), col::blue);
        column(mid - bw - 1, bw, b.capacity, b.planned, col::critical);
        column(mid + 1, bw, 0, b.actual, col::orange);
        p.setPen(QPen(col::ink, 1.6));
        if (b.capacity > 0) p.drawLine(QPointF(x, y(b.capacity)), QPointF(x + w, y(b.capacity)));
    }
}

void LoadChart::wheelEvent(QWheelEvent *e)
{
    if (e->modifiers() & Qt::ControlModifier) setZoom(m_scale.ppd * std::pow(1.2, e->angleDelta().y() / 120.0));
    else horizontalScrollBar()->setValue(horizontalScrollBar()->value() - (e->angleDelta().y() ? e->angleDelta().y() : e->angleDelta().x()));
    e->accept();
}

bool LoadChart::viewportEvent(QEvent *e)
{
    if (e->type() == QEvent::ToolTip) {
        auto *h = static_cast<QHelpEvent *>(e);
        const double px = h->pos().x() - kAxis + horizontalScrollBar()->value();
        for (const Bucket &b : buckets())
            if (h->pos().x() > kAxis && px >= m_scale.x(b.from) && px < m_scale.x(b.from.addDays(b.days))) {
                QString s = (b.days == 1 ? dateText(b.from) : tr("Week of %1").arg(dateText(b.from)))
                          + tr("\nPlanned: %1\nEffective: %2\nCapacity: %3").arg(Project::formatWork(b.planned * 60), Project::formatWork(b.actual * 60), Project::formatWork(b.capacity * 60));
                if (b.capacity > 0) s += tr("\nLoad: %1%").arg(qRound(100 * b.planned / b.capacity));
                QToolTip::showText(h->globalPos(), s, viewport());
                return true;
            }
        QToolTip::hideText();
        return true;
    }
    return QAbstractScrollArea::viewportEvent(e);
}

// ---------------------------------------------------------------- view

ResourceView::ResourceView(Document *doc, QWidget *parent) : QWidget(parent), m_doc(doc)
{
    m_model = new ResourceModel(doc, this);
    m_table = new QTableView;
    m_table->setModel(m_model);
    m_table->setItemDelegate(new ResourceDelegate(this));
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setFrameShape(QFrame::NoFrame);
    m_table->setEditTriggers(QAbstractItemView::EditKeyPressed | QAbstractItemView::AnyKeyPressed | QAbstractItemView::SelectedClicked);
    m_table->verticalHeader()->setDefaultSectionSize(kRowHeight);
    m_table->horizontalHeader()->setFixedHeight(32);
    const int widths[] = {190, 80, 60, 100, 80, 95, 85, 160, 95, 95, 105, 105, 105, 85};
    for (int c = 0; c < ResourceModel::ColumnCount; ++c) m_table->setColumnWidth(c, widths[c]);

    m_title = new QLabel;
    m_title->setStyleSheet("font-weight:bold; padding:6px 10px; background:#f7f7f7; border-top:1px solid #d0d0d0; border-bottom:1px solid #e0e0e0;");
    m_chart = new LoadChart(doc);
    m_tasks = new QTreeWidget;
    m_tasks->setFrameShape(QFrame::NoFrame);
    m_tasks->setRootIsDecorated(false);
    m_tasks->setHeaderLabels({tr("Assigned task"), tr("Units"), tr("Planned work"), tr("Effective work"), tr("Start"), tr("Finish"), tr("Status")});
    m_tasks->setColumnWidth(0, 210);
    for (int c = 1; c < 7; ++c) m_tasks->setColumnWidth(c, 92);

    auto *lower = new QSplitter(Qt::Horizontal);
    lower->addWidget(m_chart);
    lower->addWidget(m_tasks);
    lower->setSizes({700, 480});
    auto *bottom = new QWidget;
    auto *bl = new QVBoxLayout(bottom);
    bl->setContentsMargins(0, 0, 0, 0);
    bl->setSpacing(0);
    bl->addWidget(m_title);
    bl->addWidget(lower, 1);
    auto *split = new QSplitter(Qt::Vertical);
    split->addWidget(m_table);
    split->addWidget(bottom);
    split->setSizes({320, 330});
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(split);

    connect(m_table->selectionModel(), &QItemSelectionModel::currentRowChanged, this, [this](const QModelIndex &i) {
        const auto &r = m_doc->project().resources;
        m_current = i.isValid() && i.row() < r.size() ? r[i.row()].id : QString();
        m_chart->setResource(m_current);
        updateDetails();
    });
    connect(m_table, &QTableView::doubleClicked, this, [this](const QModelIndex &i) {
        if (i.row() < m_doc->project().resources.size()) emit openResource(m_doc->project().resources[i.row()].id);
        else m_table->edit(m_model->index(i.row(), 0));
    });
    connect(m_tasks, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *i) { emit openTask(i->data(0, Qt::UserRole).toString()); });
    connect(doc, &Document::changed, this, [this] {
        const int r = m_doc->project().resourceIndex(m_current);
        if (r >= 0 && m_table->currentIndex().row() != r) m_table->setCurrentIndex(m_model->index(r, 0));
        else if (r < 0 && !m_table->currentIndex().isValid()) m_table->setCurrentIndex(m_model->index(m_model->rowCount() - 1, 0)); // ready for the next name
        updateDetails();
    });
    if (!doc->project().resources.isEmpty()) m_table->setCurrentIndex(m_model->index(0, 0));
    updateDetails();
}

void ResourceView::updateDetails()
{
    const Project &p = m_doc->project();
    const Schedule &s = m_doc->schedule();
    m_tasks->clear();
    const int r = p.resourceIndex(m_current);
    if (r < 0) {
        m_title->setText(tr("Resource load"));
        m_chart->setResource({});
        return;
    }
    const ResourceCalc &c = s.resources[r];
    QString t = tr("Load of %1").arg(p.resources[r].name);
    if (p.resources[r].type == ResourceType::Work) {
        t += tr(" – peak %1%").arg(qRound(c.peak * 100));
        if (c.overloadedDays) t += tr(", ⚠ overallocated on %n day(s)", nullptr, c.overloadedDays);
    }
    m_title->setText(t);
    for (int i = 0; i < p.tasks.size(); ++i)
        for (const Assignment &a : p.tasks[i].assignments) {
            if (a.resource != m_current || s.tasks[i].summary) continue;
            const TaskCalc &k = s.tasks[i];
            double actual = 0;
            for (const WorkLog &w : p.tasks[i].log) if (w.resource == m_current) actual += w.minutes;
            const bool work = p.resources[r].type == ResourceType::Work;
            auto *it = new QTreeWidgetItem(m_tasks, {p.tasks[i].name, unitsText(p.resources[r], a.units), work ? Project::formatWork(p.tasks[i].duration * a.units) : QString(),
                                                     work ? Project::formatWork(actual) : QString(), dateText(k.start), dateText(k.finish), statusText(k)});
            it->setData(0, Qt::UserRole, p.tasks[i].id);
        }
}

QStringList ResourceView::selectedIds() const
{
    QStringList l;
    for (const QModelIndex &i : m_table->selectionModel()->selectedRows())
        if (i.row() < m_doc->project().resources.size()) l << m_doc->project().resources[i.row()].id;
    return l;
}

void ResourceView::setCurrentId(const QString &id)
{
    const int r = m_doc->project().resourceIndex(id);
    if (r >= 0) m_table->setCurrentIndex(m_model->index(r, 0));
}

bool ResourceView::isEditing() const
{
    const QWidget *f = m_table->viewport()->focusWidget();
    return f && f != m_table->viewport() && m_table->viewport()->isAncestorOf(f) && f->hasFocus();
}

} // namespace pp::ui
