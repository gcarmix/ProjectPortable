#pragma once
#include "common.h"
#include <QAbstractScrollArea>

class QLineEdit;

namespace pp::ui {

// Graphical WBS editor: boxes can be added, renamed in place and dragged onto another box to regroup them.
class WbsView : public QAbstractScrollArea {
    Q_OBJECT
public:
    explicit WbsView(Document *doc, QWidget *parent = nullptr);
    QString currentId() const { return m_current; }
    void setCurrentId(const QString &id);
    bool isEditing() const;
    void setZoom(double z);
    double zoom() const { return m_zoom; }

public slots:
    void addChild();
    void addSibling();
    void rename();

signals:
    void currentChanged(const QString &id);
    void openTask(const QString &id);
    void deleteTask(const QString &id);
    void message(const QString &text);

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override { updateScrollBars(); }
    void scrollContentsBy(int, int) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void contextMenuEvent(QContextMenuEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    void layoutBoxes();
    void updateScrollBars();
    QPointF toScene(const QPoint &p) const;
    QRectF toView(const QRectF &r) const;
    int hit(const QPoint &p) const; // -2 nothing, -1 project box, otherwise the task row
    void create(const QString &parentId, int beforeRow);

    Document *m_doc;
    QVector<QRectF> m_boxes;
    QRectF m_root;
    QSizeF m_size;
    double m_zoom = 1;
    QString m_current;
    QLineEdit *m_editor;
    QString m_edited;
    int m_drag = -2, m_target = -2;
    bool m_dragging = false;
    QPoint m_press, m_pos;
};

} // namespace pp::ui
