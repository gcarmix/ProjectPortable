#pragma once
#include "common.h"
#include <QDialog>

class QCheckBox;
class QComboBox;
class QDateEdit;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QRadioButton;
class QSpinBox;
class QTableWidget;

namespace pp::ui {

// A date that may be empty.
class OptionalDate : public QWidget {
    Q_OBJECT
public:
    explicit OptionalDate(QWidget *parent = nullptr);
    void setDate(const QDate &d, const QDate &proposal);
    QDate date() const;
signals:
    void edited();
private:
    QCheckBox *m_check;
    QDateEdit *m_edit;
};

// Month calendar plus table to edit days off and extra working days.
class ExceptionsEditor : public QWidget {
    Q_OBJECT
public:
    explicit ExceptionsEditor(bool allowWorking, QWidget *parent = nullptr);
    void setData(const Calendar &base, const QVector<CalendarException> &exceptions);
    QVector<CalendarException> exceptions() const { return m_exceptions; }
signals:
    void changed();
private:
    class Month;
    void rebuild();
    void add(bool working);
    void resetDay(const QDate &d);
    bool m_allowWorking, m_loading = false;
    Calendar m_base;
    QVector<CalendarException> m_exceptions;
    Month *m_month;
    QTableWidget *m_table;
};

class CalendarDialog : public QDialog {
    Q_OBJECT
public:
    CalendarDialog(Document *doc, QWidget *parent = nullptr);
    void accept() override;
private:
    void select(int row);
    void store();
    void rebuildList(int current);
    Document *m_doc;
    QVector<Calendar> m_calendars;
    QString m_default;
    int m_row = -1;
    QListWidget *m_list;
    ExceptionsEditor *m_exceptions;
    QVector<QLineEdit *> m_week;
};

class TaskDialog : public QDialog {
    Q_OBJECT
public:
    enum Page { General, Predecessors, Resources, WorkLogPage, Advanced, Notes };
    TaskDialog(Document *doc, const QString &taskId, Page page, QWidget *parent = nullptr);
    void accept() override;
private:
    void fillLinks();
    void addLinkRow(const Link &l);
    void addAssignmentRow(const Assignment &a);
    void addLogRow(const WorkLog &w);
    void updateLogTotal();
    Document *m_doc;
    Task m_task;
    bool m_summary;
    QLineEdit *m_name, *m_duration;
    QSpinBox *m_percent, *m_priority;
    QCheckBox *m_manual, *m_milestone;
    QDateEdit *m_start, *m_finish;
    OptionalDate *m_actualStart, *m_actualFinish, *m_deadline;
    QDateEdit *m_constraintDate;
    QComboBox *m_constraint, *m_calendar;
    QDoubleSpinBox *m_fixedCost;
    QTableWidget *m_links, *m_assign, *m_log;
    QLabel *m_logTotal;
    QPlainTextEdit *m_notes;
};

// Explains the baseline, shows how the plan differs from it and stores a new one.
class BaselineDialog : public QDialog {
    Q_OBJECT
public:
    BaselineDialog(Document *doc, const QStringList &selection, QWidget *parent = nullptr);
    void accept() override;
private:
    Document *m_doc;
    QStringList m_selection, m_missing;
    QRadioButton *m_all, *m_new, *m_selected;
};

class ProjectDialog : public QDialog {
    Q_OBJECT
public:
    ProjectDialog(Document *doc, QWidget *parent = nullptr);
    void accept() override;
private:
    Document *m_doc;
    QLineEdit *m_name, *m_manager, *m_currency, *m_prefix;
    QDateEdit *m_start;
    OptionalDate *m_status;
    QComboBox *m_calendar;
    QDoubleSpinBox *m_budget, *m_hours, *m_days, *m_month;
    QPlainTextEdit *m_notes;
};

class ResourceDialog : public QDialog {
    Q_OBJECT
public:
    ResourceDialog(Document *doc, const QString &id, QWidget *parent = nullptr);
    void accept() override;
private:
    void typeChanged();
    Document *m_doc;
    QString m_id;
    QLineEdit *m_name, *m_initials, *m_group, *m_email;
    QComboBox *m_type, *m_calendar;
    QDoubleSpinBox *m_units, *m_rate, *m_perUse;
    ExceptionsEditor *m_daysOff;
};

} // namespace pp::ui
