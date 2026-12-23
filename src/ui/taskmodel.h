#pragma once
#include "common.h"
#include <QAbstractItemModel>

namespace pp::ui {

// Tree model of the tasks with every column any view needs; views show a subset.
// The last top level row is a placeholder: typing a name there creates a task.
class TaskModel : public QAbstractItemModel {
    Q_OBJECT
public:
    enum Column {
        Number, Indicator, Wbs, Name, Duration, Start, Finish, Predecessors, Resources, Percent, StatusCol, Expected,
        BaselineStart, BaselineFinish, FinishVariance, Slack, Deadline,
        PlannedDuration, ActualDuration, ActualStart, ActualFinish,
        PlannedWork, BaselineWork, ActualWork, RemainingWork, WorkVariance,
        FixedCost, Cost, BaselineCost, ActualCost, RemainingCost, CostVariance, Pv, Ev, Cpi, Spi,
        ColumnCount
    };
    enum Role { SortRole = Qt::UserRole, StatusRole };

    TaskModel(Document *doc, QObject *parent);

    int taskRow(const QModelIndex &i) const { return i.isValid() && i.internalId() != kNew ? int(i.internalId()) : -1; }
    QModelIndex indexOf(int taskRow, int column = 0) const;
    QModelIndex newRowIndex(int column = Name) const { return index(rowCount() - 1, column); }
    bool isNewRow(const QModelIndex &i) const { return i.isValid() && i.internalId() == kNew; }
    Document *document() const { return m_doc; }

    QModelIndex index(int row, int column, const QModelIndex &parent = {}) const override;
    QModelIndex parent(const QModelIndex &i) const override;
    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex & = {}) const override { return ColumnCount; }
    QVariant data(const QModelIndex &i, int role) const override;
    QVariant headerData(int section, Qt::Orientation o, int role) const override;
    Qt::ItemFlags flags(const QModelIndex &i) const override;
    bool setData(const QModelIndex &i, const QVariant &v, int role) override;

signals:
    void error(const QString &text);

private:
    static constexpr quintptr kNew = quintptr(-1);
    void sync();
    void rebuild();
    Document *m_doc;
    QStringList m_ids, m_parents;
    QVector<int> m_parentRow, m_rowInParent;
    QVector<QVector<int>> m_children; // index n = top level
};

} // namespace pp::ui
