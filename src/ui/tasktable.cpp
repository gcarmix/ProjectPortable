#include "tasktable.h"
#include <QDateEdit>
#include <QDoubleSpinBox>
#include <QHeaderView>
#include <QKeyEvent>
#include <QPainter>
#include <QScrollBar>
#include <QSpinBox>
#include <QStyledItemDelegate>
#include <QTimer>

namespace pp::ui {

namespace {
class Delegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem &o, const QModelIndex &i) const override
    {
        return {QStyledItemDelegate::sizeHint(o, i).width(), kRowHeight};
    }

    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &o, const QModelIndex &i) const override
    {
        switch (i.column()) {
        case TaskModel::Start: case TaskModel::Finish: case TaskModel::Deadline: case TaskModel::ActualStart: case TaskModel::ActualFinish: {
            auto *e = new QDateEdit(parent);
            e->setCalendarPopup(true);
            e->setDisplayFormat(editDateFormat());
            return e;
        }
        case TaskModel::Percent: {
            auto *e = new QSpinBox(parent);
            e->setRange(0, 100);
            e->setSingleStep(5);
            e->setSuffix("%");
            return e;
        }
        case TaskModel::FixedCost: {
            auto *e = new QDoubleSpinBox(parent);
            e->setRange(-1e9, 1e9);
            return e;
        }
        default:
            return QStyledItemDelegate::createEditor(parent, o, i);
        }
    }

    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &i) const override
    {
        if (!i.data().isValid() || (i.column() != TaskModel::Percent && i.column() != TaskModel::StatusCol && i.column() != TaskModel::Indicator)) {
            QStyledItemDelegate::paint(p, option, i);
            return;
        }
        QStyleOptionViewItem o = option;
        initStyleOption(&o, i);
        const QString text = o.text;
        o.text.clear();
        o.widget->style()->drawControl(QStyle::CE_ItemViewItem, &o, p, o.widget);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        const QColor sc = statusColor(Status(i.data(TaskModel::StatusRole).toInt()));
        QRect r = o.rect.adjusted(6, 0, -6, 0);
        p->setFont(o.font);
        p->setPen(Qt::NoPen);
        if (i.column() == TaskModel::Percent) {
            const double pct = i.data(Qt::EditRole).toDouble() / 100;
            const int textW = o.fontMetrics.horizontalAdvance("100%") + 6;
            if (r.width() > textW + 20) {
                const QRectF bar(r.left(), r.center().y() - 2, r.width() - textW, 6);
                p->setBrush(QColor("#dcdcdc"));
                p->drawRoundedRect(bar, 3, 3);
                p->setBrush(sc);
                if (pct > 0) p->drawRoundedRect(QRectF(bar.topLeft(), QSizeF(qMax(6.0, bar.width() * pct), 6)), 3, 3);
            }
            p->setPen(col::ink);
            p->drawText(r, Qt::AlignRight | Qt::AlignVCenter, text);
        } else if (i.column() == TaskModel::Indicator) { // status dot plus a symbol for notes, constraints and warnings
            p->setBrush(sc);
            p->drawEllipse(QPointF(r.left() + 5, r.center().y() + 1), 4.5, 4.5);
            p->setPen(col::ink);
            p->drawText(r.adjusted(12, 0, 4, 0), Qt::AlignCenter, text);
        } else {
            p->setBrush(sc);
            p->drawEllipse(QPointF(r.left() + 5, r.center().y() + 1), 4.5, 4.5);
            p->setPen(col::ink);
            p->drawText(r.adjusted(16, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, text);
        }
        p->restore();
    }
};
} // namespace

TaskTable::TaskTable(TaskModel *model, const QVector<Col> &columns, QWidget *parent) : QTreeView(parent), m_model(model)
{
    setModel(model);
    setItemDelegate(new Delegate(this));
    setUniformRowHeights(true);
    setSelectionMode(ExtendedSelection);
    setSelectionBehavior(SelectRows);
    setEditTriggers(EditKeyPressed | AnyKeyPressed | SelectedClicked);
    setVerticalScrollMode(ScrollPerPixel);
    setHorizontalScrollMode(ScrollPerPixel);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    setIndentation(16);
    setExpandsOnDoubleClick(false);
    setAllColumnsShowFocus(false);
    setFrameShape(NoFrame);

    QHeaderView *h = header();
    h->setFixedHeight(kHeaderHeight);
    h->setDefaultAlignment(Qt::AlignCenter);
    h->setStretchLastSection(false);
    h->setMinimumSectionSize(24);
    for (int c = 0; c < TaskModel::ColumnCount; ++c) h->hideSection(c);
    for (int k = 0; k < columns.size(); ++k) {
        h->showSection(columns[k].column);
        h->moveSection(h->visualIndex(columns[k].column), k);
        h->resizeSection(columns[k].column, columns[k].width);
    }
    h->setSectionsMovable(true);
    setTreePosition(TaskModel::Name);
    expandAll();

    connect(model, &QAbstractItemModel::modelAboutToBeReset, this, &TaskTable::remember);
    connect(model, &QAbstractItemModel::modelReset, this, &TaskTable::restore);
    auto idAt = [this](const QModelIndex &i) {
        const int r = m_model->taskRow(i);
        return r < 0 ? QString() : m_model->document()->project().tasks[r].id;
    };
    connect(this, &QTreeView::expanded, this, [this, idAt](const QModelIndex &i) { m_collapsed.remove(idAt(i)); emit layoutChangedByUser(); });
    connect(this, &QTreeView::collapsed, this, [this, idAt](const QModelIndex &i) { m_collapsed.insert(idAt(i)); emit layoutChangedByUser(); });
    connect(selectionModel(), &QItemSelectionModel::selectionChanged, this, [this] { m_selection = selectedIds(); });
    connect(selectionModel(), &QItemSelectionModel::currentChanged, this, [this](const QModelIndex &i) {
        m_current = currentId();
        if (i.isValid()) m_currentColumn = i.column();
    });
}

QStringList TaskTable::selectedIds() const
{
    QVector<int> rows;
    for (const QModelIndex &i : selectionModel()->selectedRows(0))
        if (const int r = m_model->taskRow(i); r >= 0) rows << r;
    std::sort(rows.begin(), rows.end());
    QStringList ids;
    for (int r : rows) ids << m_model->document()->project().tasks[r].id;
    return ids;
}

QString TaskTable::currentId() const
{
    const int r = m_model->taskRow(currentIndex());
    return r < 0 || r >= m_model->document()->project().tasks.size() ? QString() : m_model->document()->project().tasks[r].id;
}

void TaskTable::setCurrentId(const QString &id)
{
    const QModelIndex i = m_model->indexOf(m_model->document()->project().taskIndex(id), TaskModel::Name);
    if (!i.isValid()) return;
    setCurrentIndex(i);
    scrollTo(i);
}

QVector<int> TaskTable::visibleTasks() const
{
    QVector<int> out;
    std::function<void(const QModelIndex &)> walk = [&](const QModelIndex &parent) {
        for (int k = 0, n = m_model->rowCount(parent); k < n; ++k) {
            const QModelIndex i = m_model->index(k, 0, parent);
            const int r = m_model->taskRow(i);
            if (r < 0) continue;
            out << r;
            if (isExpanded(i)) walk(i);
        }
    };
    walk({});
    return out;
}

void TaskTable::remember()
{
    // The document already holds the new project here, the model still answers with the old structure.
    m_scroll = verticalScrollBar()->value();
    m_toNewRow = m_model->isNewRow(currentIndex());
}

void TaskTable::restore()
{
    const QSet<QString> collapsed = m_collapsed;
    const QStringList selection = m_selection;
    const QString current = m_current;
    const int column = m_currentColumn;
    expandAll();
    const Project &p = m_model->document()->project();
    for (int r = 0; r < p.tasks.size(); ++r)
        if (collapsed.contains(p.tasks[r].id)) setExpanded(m_model->indexOf(r), false);
    if (m_toNewRow) {
        m_toNewRow = false;
        setCurrentIndex(m_model->newRowIndex());
        scrollToBottom();
    } else {
        QItemSelection sel;
        for (const QString &id : selection) {
            const int r = p.taskIndex(id);
            if (r >= 0) sel.select(m_model->indexOf(r, 0), m_model->indexOf(r, TaskModel::ColumnCount - 1));
        }
        const QModelIndex cur = m_model->indexOf(p.taskIndex(current), column);
        if (cur.isValid()) selectionModel()->setCurrentIndex(cur, QItemSelectionModel::NoUpdate);
        selectionModel()->select(sel, QItemSelectionModel::ClearAndSelect);
        verticalScrollBar()->setValue(m_scroll);
    }
    emit layoutChangedByUser();
}

void TaskTable::keyPressEvent(QKeyEvent *e)
{
    if ((e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) && state() != EditingState && !e->modifiers()) {
        const QModelIndex below = indexBelow(currentIndex());
        if (below.isValid()) setCurrentIndex(below.siblingAtColumn(currentIndex().column()));
        return;
    }
    QTreeView::keyPressEvent(e);
}

void TaskTable::mouseDoubleClickEvent(QMouseEvent *e)
{
    const QModelIndex i = indexAt(e->pos());
    const int r = m_model->taskRow(i);
    if (r >= 0) emit openTask(m_model->document()->project().tasks[r].id);
    else if (m_model->isNewRow(i)) edit(m_model->newRowIndex());
}

void TaskTable::drawRow(QPainter *p, const QStyleOptionViewItem &o, const QModelIndex &i) const
{
    QTreeView::drawRow(p, o, i);
    p->setPen(col::grid);
    p->drawLine(o.rect.bottomLeft(), o.rect.bottomRight());
    for (int c = 0; c < header()->count(); ++c)
        if (!header()->isSectionHidden(c)) {
            const int x = header()->sectionViewportPosition(c) + header()->sectionSize(c) - 1;
            p->drawLine(x, o.rect.top(), x, o.rect.bottom());
        }
}

} // namespace pp::ui
