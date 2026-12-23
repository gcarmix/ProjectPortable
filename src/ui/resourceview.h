#pragma once
#include "ganttchart.h"
#include <QAbstractTableModel>
#include <QWidget>

class QTableView;
class QTreeWidget;
class QLabel;

namespace pp::ui {

class ResourceModel : public QAbstractTableModel {
    Q_OBJECT
public:
    enum Column { Name, Type, Initials, Group, MaxUnits, Rate, PerUse, CalendarCol, PlannedWork, ActualWork, RemainingWork, Cost, ActualCost, Peak, ColumnCount };
    ResourceModel(Document *doc, QObject *parent);
    int rowCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : m_rows + 1; }
    int columnCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : ColumnCount; }
    QVariant data(const QModelIndex &i, int role) const override;
    QVariant headerData(int s, Qt::Orientation o, int role) const override;
    Qt::ItemFlags flags(const QModelIndex &i) const override;
    bool setData(const QModelIndex &i, const QVariant &v, int role) override;
    Document *document() const { return m_doc; }
private:
    Document *m_doc;
    int m_rows;
};

// Daily (or weekly, when zoomed out) load of one resource compared with its capacity.
class LoadChart : public QAbstractScrollArea {
    Q_OBJECT
public:
    explicit LoadChart(Document *doc, QWidget *parent = nullptr);
    void setResource(const QString &id);
    void setZoom(double ppd);
protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override { updateRange(); }
    void scrollContentsBy(int, int) override { viewport()->update(); }
    void wheelEvent(QWheelEvent *e) override;
    bool viewportEvent(QEvent *e) override;
private:
    struct Bucket { QDate from; int days; double planned, actual, capacity; };
    QVector<Bucket> buckets() const;
    void updateRange();
    Document *m_doc;
    QString m_id;
    TimeScale m_scale;
    int m_days = 60;
};

class ResourceView : public QWidget {
    Q_OBJECT
public:
    explicit ResourceView(Document *doc, QWidget *parent = nullptr);
    QStringList selectedIds() const;
    void setCurrentId(const QString &id);
    bool isEditing() const;
signals:
    void openResource(const QString &id);
    void openTask(const QString &id);
private:
    void updateDetails();
    Document *m_doc;
    ResourceModel *m_model;
    QTableView *m_table;
    LoadChart *m_chart;
    QTreeWidget *m_tasks;
    QLabel *m_title;
    QString m_current;
};

} // namespace pp::ui
