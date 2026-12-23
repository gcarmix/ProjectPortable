#include "wbsview.h"
#include <QApplication>
#include <QContextMenuEvent>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QScrollBar>

namespace pp::ui {

static constexpr double BW = 180, BH = 52, HGAP = 28, VGAP = 14, INDENT = 24, MARGIN = 24;

WbsView::WbsView(Document *doc, QWidget *parent) : QAbstractScrollArea(parent), m_doc(doc)
{
    setFrameShape(NoFrame);
    setFocusPolicy(Qt::StrongFocus);
    m_editor = new QLineEdit(viewport());
    m_editor->hide();
    m_editor->installEventFilter(this);
    connect(m_editor, &QLineEdit::editingFinished, this, [this] {
        if (m_editor->isHidden()) return;
        const QString id = m_edited, text = m_editor->text().trimmed();
        m_editor->hide();
        const int r = m_doc->project().taskIndex(id);
        if (r >= 0 && !text.isEmpty()) m_doc->edit(tr("Rename task"), [&](Project &p) { p.tasks[r].name = text; });
    });
    connect(doc, &Document::changed, this, &WbsView::layoutBoxes);
    layoutBoxes();
}

bool WbsView::eventFilter(QObject *o, QEvent *e)
{
    if (o == m_editor && e->type() == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent *>(e)->key();
        if (key == Qt::Key_Escape) m_editor->setText({}); // an empty name is ignored
        if (key == Qt::Key_Escape || key == Qt::Key_Return || key == Qt::Key_Enter) {
            setFocus(); // commits; the key must not reach the view, where it means "new task"
            return true;
        }
    }
    return QAbstractScrollArea::eventFilter(o, e);
}

bool WbsView::isEditing() const { return m_editor->isVisible() || m_dragging; }

void WbsView::layoutBoxes()
{
    // Top level tasks side by side, everything below them as an indented list: compact and readable.
    const auto &tasks = m_doc->project().tasks;
    const auto &calc = m_doc->schedule().tasks;
    m_boxes.fill({}, tasks.size());
    double x = MARGIN, y = 0, right = MARGIN + BW, bottom = MARGIN + BH;
    const double top = MARGIN + BH + 44;
    for (int i = 0; i < tasks.size(); ++i) {
        const int level = calc[i].level;
        if (level == 0) {
            if (i) x = right + HGAP;
            y = top;
            right = x + BW;
        }
        m_boxes[i] = QRectF(x + level * INDENT, y, BW, BH);
        right = qMax(right, m_boxes[i].right());
        y += BH + VGAP;
        bottom = qMax(bottom, y);
    }
    m_size = QSizeF(right + MARGIN, bottom + MARGIN);
    m_root = QRectF((right + MARGIN - BW - 40) / 2, MARGIN, BW + 40, BH);
    if (m_doc->project().taskIndex(m_current) < 0) m_current.clear();
    m_drag = m_target = -2;
    m_dragging = false;
    updateScrollBars();
    viewport()->update();
}

void WbsView::updateScrollBars()
{
    const QSizeF s = m_size * m_zoom;
    horizontalScrollBar()->setRange(0, qMax(0, int(s.width()) - viewport()->width()));
    horizontalScrollBar()->setPageStep(viewport()->width());
    horizontalScrollBar()->setSingleStep(30);
    verticalScrollBar()->setRange(0, qMax(0, int(s.height()) - viewport()->height()));
    verticalScrollBar()->setPageStep(viewport()->height());
    verticalScrollBar()->setSingleStep(30);
}

void WbsView::scrollContentsBy(int, int)
{
    m_editor->clearFocus(); // commits
    viewport()->update();
}

void WbsView::setZoom(double z)
{
    m_zoom = qBound(0.3, z, 2.5);
    updateScrollBars();
    viewport()->update();
}

QPointF WbsView::toScene(const QPoint &p) const { return (QPointF(p) + QPointF(horizontalScrollBar()->value(), verticalScrollBar()->value())) / m_zoom; }
QRectF WbsView::toView(const QRectF &r) const
{
    return QRectF(r.topLeft() * m_zoom - QPointF(horizontalScrollBar()->value(), verticalScrollBar()->value()), r.size() * m_zoom);
}

int WbsView::hit(const QPoint &pos) const
{
    const QPointF s = toScene(pos);
    if (m_root.contains(s)) return -1;
    for (int i = 0; i < m_boxes.size(); ++i)
        if (m_boxes[i].contains(s)) return i;
    return -2;
}

void WbsView::setCurrentId(const QString &id)
{
    const int r = m_doc->project().taskIndex(id);
    m_current = r < 0 ? QString() : id;
    if (r >= 0) {
        const QRectF v = toView(m_boxes[r]);
        if (!QRectF(viewport()->rect()).contains(v)) {
            horizontalScrollBar()->setValue(int(m_boxes[r].center().x() * m_zoom - viewport()->width() / 2.0));
            verticalScrollBar()->setValue(int(m_boxes[r].center().y() * m_zoom - viewport()->height() / 2.0));
        }
    }
    viewport()->update();
    emit currentChanged(m_current);
}

void WbsView::create(const QString &parentId, int beforeRow)
{
    Task t;
    t.id = newId();
    t.name = tr("New task");
    m_doc->edit(tr("New task"), [&](Project &p) {
        const int par = p.taskIndex(parentId);
        if (par >= 0 && beforeRow < 0) outline::insertChild(p, par, t);
        else if (beforeRow >= 0 && beforeRow < p.tasks.size() && p.tasks[beforeRow].parent == parentId) outline::insert(p, beforeRow, t);
        else {
            t.parent = parentId;
            p.tasks.append(t); // the outline is rebuilt after the edit
        }
    });
    setCurrentId(t.id);
    rename();
}

void WbsView::addChild() { create(m_current, -1); }

void WbsView::addSibling()
{
    const Project &p = m_doc->project();
    const int r = p.taskIndex(m_current);
    if (r < 0) create({}, -1);
    else create(p.tasks[r].parent, p.subtreeEnd(r)); // before the next sibling, if there is one
}

void WbsView::rename()
{
    const int r = m_doc->project().taskIndex(m_current);
    if (r < 0) return;
    m_edited = m_current;
    const QRectF v = toView(m_boxes[r]);
    m_editor->setGeometry(v.adjusted(2, v.height() / 2 - 12, -2, -v.height() / 2 + 14).toRect());
    m_editor->setText(m_doc->project().tasks[r].name);
    m_editor->selectAll();
    m_editor->show();
    m_editor->setFocus();
}

void WbsView::paintEvent(QPaintEvent *)
{
    QPainter p(viewport());
    p.fillRect(viewport()->rect(), QColor("#fafafa"));
    p.setRenderHint(QPainter::Antialiasing);
    p.translate(-horizontalScrollBar()->value(), -verticalScrollBar()->value());
    p.scale(m_zoom, m_zoom);
    const Project &pr = m_doc->project();
    const Schedule &s = m_doc->schedule();
    if (m_boxes.size() != pr.tasks.size()) return;

    // Connectors
    p.setPen(QPen(QColor("#97a5b5"), 1.4));
    QHash<QString, int> idx;
    for (int i = 0; i < pr.tasks.size(); ++i) idx.insert(pr.tasks[i].id, i);
    const double bus = m_root.bottom() + 22;
    for (int i = 0; i < pr.tasks.size(); ++i) {
        const QRectF &b = m_boxes[i];
        const int par = idx.value(pr.tasks[i].parent, -1);
        if (par < 0) {
            p.drawPolyline(QPolygonF({{m_root.center().x(), m_root.bottom()}, {m_root.center().x(), bus}, {b.center().x(), bus}, {b.center().x(), b.top()}}));
        } else {
            const double x = m_boxes[par].left() + INDENT / 2;
            p.drawPolyline(QPolygonF({{x, m_boxes[par].bottom()}, {x, b.center().y()}, {b.left(), b.center().y()}}));
        }
    }

    auto box = [&](const QRectF &r, const QString &head, const QString &headRight, const QString &name, const QColor &strip, const QColor &fillC, const QColor &text, bool selected, bool target, bool bold) {
        p.setPen(QPen(selected || target ? col::brand : QColor("#c3ccd6"), selected || target ? 2.5 : 1));
        p.setBrush(target ? col::brandLight : fillC);
        p.drawRoundedRect(r, 4, 4);
        p.setPen(Qt::NoPen);
        p.setBrush(strip);
        p.drawRoundedRect(QRectF(r.left() + 1, r.top() + 1, 5, r.height() - 2), 2, 2);
        QFont f = font();
        f.setPixelSize(11);
        p.setFont(f);
        p.setPen(text);
        p.setOpacity(0.75);
        p.drawText(r.adjusted(13, 5, -8, 0), Qt::AlignLeft | Qt::AlignTop, head);
        p.drawText(r.adjusted(13, 5, -8, 0), Qt::AlignRight | Qt::AlignTop, headRight);
        p.setOpacity(1);
        f.setPixelSize(13);
        f.setBold(bold);
        p.setFont(f);
        p.drawText(r.adjusted(13, 20, -8, -6), Qt::AlignLeft | Qt::AlignVCenter, p.fontMetrics().elidedText(name, Qt::ElideRight, int(r.width() - 21)));
    };
    box(m_root, tr("Project"), QStringLiteral("%1%").arg(qRound(s.total.percent)), pr.name, col::brandDark, col::brand, Qt::white, false, m_dragging && m_target == -1, true);
    for (int i = 0; i < pr.tasks.size(); ++i) {
        const TaskCalc &c = s.tasks[i];
        box(m_boxes[i], c.wbs, (c.milestone && !c.summary ? QStringLiteral("◆") : pr.formatDuration(c.duration)) + QStringLiteral(" · %1%").arg(qRound(c.percent)),
            pr.tasks[i].name, statusColor(c.status), c.level == 0 ? QColor("#eaf1fb") : QColor(Qt::white), col::ink, pr.tasks[i].id == m_current, m_dragging && m_target == i, c.summary);
    }
    if (m_dragging && m_drag >= 0) {
        p.setOpacity(0.6);
        box(m_boxes[m_drag].translated(toScene(m_pos) - toScene(m_press)), s.tasks[m_drag].wbs, {}, pr.tasks[m_drag].name, col::brand, Qt::white, col::ink, true, false, false);
    }
    if (pr.tasks.isEmpty()) {
        p.setOpacity(1);
        p.setPen(col::inkSoft);
        p.drawText(QRectF(MARGIN, m_root.bottom() + 20, 600, 30), Qt::AlignLeft, tr("Press Insert to add the first task."));
    }
}

void WbsView::mousePressEvent(QMouseEvent *e)
{
    setFocus();
    const int h = hit(e->pos());
    setCurrentId(h >= 0 ? m_doc->project().tasks[h].id : QString());
    if (e->button() == Qt::LeftButton && h >= 0) {
        m_drag = h;
        m_press = e->pos();
    }
}

void WbsView::mouseMoveEvent(QMouseEvent *e)
{
    if (m_drag < 0) return;
    m_pos = e->pos();
    if (!m_dragging && (m_pos - m_press).manhattanLength() < QApplication::startDragDistance()) return;
    m_dragging = true;
    const auto &t = m_doc->project().tasks;
    m_target = hit(m_pos);
    if (m_target == m_drag || (m_target >= 0 && m_doc->project().isAncestor(t[m_drag].id, t[m_target].id))) m_target = -2;
    viewport()->update();
}

void WbsView::mouseReleaseEvent(QMouseEvent *)
{
    const int drag = m_drag, target = m_target;
    const bool dropped = m_dragging && drag >= 0 && target >= -1;
    m_drag = m_target = -2;
    m_dragging = false;
    viewport()->update();
    if (!dropped) return;
    const QString id = m_doc->project().tasks[drag].id, parent = target < 0 ? QString() : m_doc->project().tasks[target].id;
    m_doc->edit(tr("Move in WBS"), [&](Project &p) { outline::reparent(p, id, parent); });
    setCurrentId(id);
}

void WbsView::mouseDoubleClickEvent(QMouseEvent *e)
{
    m_drag = -2;
    if (hit(e->pos()) >= 0) rename();
}

void WbsView::contextMenuEvent(QContextMenuEvent *e)
{
    m_drag = -2;
    QMenu m;
    m.addAction(icon("task-add"), tr("Add subtask"), this, &WbsView::addChild);
    m.addAction(tr("Add task at the same level"), this, &WbsView::addSibling);
    if (!m_current.isEmpty()) {
        m.addAction(tr("Rename"), this, &WbsView::rename);
        m.addAction(icon("info"), tr("Task information…"), this, [this] { emit openTask(m_current); });
        m.addSeparator();
        m.addAction(icon("delete"), tr("Delete"), this, [this] { emit deleteTask(m_current); });
    }
    m.exec(e->globalPos());
}

void WbsView::wheelEvent(QWheelEvent *e)
{
    if (e->modifiers() & Qt::ControlModifier) setZoom(m_zoom * std::pow(1.15, e->angleDelta().y() / 120.0));
    else QAbstractScrollArea::wheelEvent(e);
}

void WbsView::keyPressEvent(QKeyEvent *e)
{
    const Project &p = m_doc->project();
    const int r = p.taskIndex(m_current);
    const auto go = [&](int row) { if (row >= 0 && row < p.tasks.size()) setCurrentId(p.tasks[row].id); };
    const auto sibling = [&](int dir) {
        for (int i = r + dir; i >= 0 && i < p.tasks.size(); i += dir)
            if (m_doc->schedule().tasks[i].level == 0) return go(i);
    };
    switch (e->key()) {
    case Qt::Key_Up: return go(r < 0 ? 0 : r - 1);
    case Qt::Key_Down: return go(r + 1);
    case Qt::Key_Left: return sibling(-1);
    case Qt::Key_Right: return sibling(1);
    case Qt::Key_F2: return rename();
    case Qt::Key_Return: case Qt::Key_Enter: return addSibling();
    default: QAbstractScrollArea::keyPressEvent(e);
    }
}

} // namespace pp::ui
