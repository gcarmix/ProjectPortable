#pragma once
#include "tasktable.h"
#include <QAbstractScrollArea>

namespace pp::ui {

// Two-row calendar header shared by the Gantt chart and the resource load chart.
struct TimeScale {
    QDate origin;
    double ppd = 24; // pixels for each day
    double x(const QDate &d) const { return double(origin.daysTo(d)) * ppd; }
    QDate dateAt(double x) const { return origin.addDays(qint64(std::floor(x / ppd))); }
    void paintHeader(QPainter &p, const QRectF &area, double scroll) const;
    void paintNonWorking(QPainter &p, const QRectF &area, double scroll, const WorkTime &w) const;
};

struct GanttOptions {
    bool critical = true, baseline = true, links = true, names = true;
};

class GanttChart : public QAbstractScrollArea {
    Q_OBJECT
public:
    GanttChart(TaskTable *table, QWidget *parent = nullptr);

    void setOptions(const GanttOptions &o);
    GanttOptions options() const { return m_opt; }
    double zoom() const { return m_scale.ppd; }
    void setZoom(double ppd);
    void zoomToFit();
    void scrollToDate(const QDate &d);
    bool exportPdf(const QString &file);

signals:
    void openTask(const QString &id);
    void message(const QString &text);
    void zoomChanged(double ppd);

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void scrollContentsBy(int, int) override { viewport()->update(); }
    void wheelEvent(QWheelEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    bool viewportEvent(QEvent *e) override;

private:
    enum Mode { None, Pending, Move, Resize, Progress, LinkTo };
    enum Part { Nothing, Body, RightEdge, ProgressEdge };
    void refresh();
    void updateScrollBars();
    double timeX(const TimeScale &s, Minutes t) const; // working hours are stretched over the whole day
    QRectF barRect(const TimeScale &s, int task, double y) const;
    void paintRows(QPainter &p, const QRectF &area, const TimeScale &s, const QVector<int> &rows, double scrollX, double scrollY) const;
    int taskAt(const QPoint &pos, Part *part) const;
    QPointF contentPos(const QPoint &pos) const;
    const Project &project() const { return m_table->taskModel()->document()->project(); }
    const Schedule &schedule() const { return m_table->taskModel()->document()->schedule(); }

    TaskTable *m_table;
    TimeScale m_scale;
    GanttOptions m_opt;
    QVector<int> m_rows;
    int m_days = 100;
    Mode m_mode = None;
    int m_task = -1, m_target = -1;
    QPoint m_press, m_pos;
    int m_delta = 0; // days, or percent while dragging the progress
};

} // namespace pp::ui
