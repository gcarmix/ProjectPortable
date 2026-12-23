#pragma once
#include "taskmodel.h"
#include <QTreeView>

namespace pp::ui {

constexpr int kRowHeight = 24;
constexpr int kHeaderHeight = 44;

// Spreadsheet-like task tree. Keeps selection and collapsed summaries when the model is rebuilt.
class TaskTable : public QTreeView {
    Q_OBJECT
public:
    struct Col { int column, width; };
    TaskTable(TaskModel *model, const QVector<Col> &columns, QWidget *parent = nullptr);

    TaskModel *taskModel() const { return m_model; }
    QStringList selectedIds() const; // outline order
    QString currentId() const;
    void setCurrentId(const QString &id);
    QVector<int> visibleTasks() const; // task rows from top to bottom, honouring collapsed summaries
    bool isEditing() const { return state() == EditingState; }

signals:
    void layoutChangedByUser();
    void openTask(const QString &id);

protected:
    void keyPressEvent(QKeyEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void drawRow(QPainter *p, const QStyleOptionViewItem &o, const QModelIndex &i) const override;

private:
    void remember();
    void restore();
    TaskModel *m_model;
    QSet<QString> m_collapsed;
    QStringList m_selection;
    QString m_current;
    int m_currentColumn = TaskModel::Name;
    int m_scroll = 0;
    bool m_toNewRow = false;
};

} // namespace pp::ui
