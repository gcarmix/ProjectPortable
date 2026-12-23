#pragma once
#include "filestore.h"
#include "scheduler.h"
#include <QObject>
#include <functional>

namespace pp {

// The open project: owns the data and its computed schedule, undo history and synchronisation with the file.
class Document : public QObject {
    Q_OBJECT
public:
    explicit Document(QObject *parent = nullptr);

    const Project &project() const { return m_project; }
    const Schedule &schedule() const { return m_schedule; }
    QString path() const { return m_path; }
    bool isModified() const { return m_modified; }
    store::FileInfo fileInfo() const { return m_info; }
    void setUser(const QString &u) { m_user = u; }

    void newProject();
    bool load(const QString &path, QString *error);
    void adopt(Project p);                           // an imported project: open, unsaved and without a file
    bool save(QString *error);                       // merges with what others saved
    bool saveAs(const QString &path, QString *error);

    // Applies a change as one undoable step. Returns false when nothing changed.
    bool edit(const QString &text, const std::function<void(Project &)> &change);
    bool canUndo() const { return m_pos > 0; }
    bool canRedo() const { return m_pos < m_history.size(); }
    QString undoText() const { return canUndo() ? m_history[m_pos - 1].text : QString(); }
    QString redoText() const { return canRedo() ? m_history[m_pos].text : QString(); }
    void undo();
    void redo();

    // Looks for changes saved by others (without blocking) and merges them into the open project.
    void checkRemote();
    std::function<bool()> isBusy; // while true (e.g. a cell is being edited) remote changes are held back
    void recalculate(); // e.g. after midnight

signals:
    void changed();      // project data or schedule
    void stateChanged(); // path, modified flag, undo availability
    void notice(const QString &text, const QStringList &details);

private:
    struct Step { QString text; Project before, after; };
    void step(const Project &from, const Project &to);
    void setProject(Project p);
    void applyRemote(const store::ReadResult &r);
    void reset(Project p);

    Project m_project;
    Schedule m_schedule;
    QString m_path, m_user;
    QJsonObject m_base; // content of the file as we last saw it
    store::FileInfo m_info;
    bool m_modified = false;
    QVector<Step> m_history;
    int m_pos = 0;
    int m_generation = 0; // invalidates background reads started before a load or save
    bool m_checking = false;
    qint64 m_seenTime = 0, m_seenSize = -1;
};

} // namespace pp
