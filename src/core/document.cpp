#include "document.h"
#include "merge.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QFileInfo>
#include <QPointer>
#include <QThreadPool>

namespace pp {

static constexpr int kMaxUndo = 200;

Document::Document(QObject *parent) : QObject(parent) { reset(Project::createNew()); }

void Document::reset(Project p)
{
    ++m_generation;
    m_history.clear();
    m_pos = 0;
    m_modified = false;
    m_seenTime = 0;
    m_seenSize = -1;
    setProject(std::move(p));
}

void Document::setProject(Project p)
{
    m_project = std::move(p);
    m_schedule = computeSchedule(m_project);
    emit changed();
    emit stateChanged();
}

void Document::recalculate() { setProject(m_project); }

void Document::newProject()
{
    m_path.clear();
    m_base = {};
    m_info = {};
    reset(Project::createNew());
}

void Document::adopt(Project p)
{
    m_path.clear();
    m_base = {};
    m_info = {};
    reset(std::move(p));
    m_modified = true;
    emit stateChanged();
}

bool Document::load(const QString &path, QString *error)
{
    const store::ReadResult r = store::read(path);
    if (!r.ok) {
        *error = r.error;
        return false;
    }
    Project p = Project::fromJson(r.json);
    const QStringList fixes = p.normalize();
    m_path = path;
    m_base = r.json;
    m_info = r.info;
    reset(std::move(p));
    if (!fixes.isEmpty()) emit notice(tr("The project was repaired while opening"), fixes);
    return true;
}

bool Document::save(QString *error)
{
    const store::SaveResult r = store::save(m_path, m_base, m_project.toJson(), m_user);
    if (!r.ok) {
        *error = r.error;
        return false;
    }
    ++m_generation;
    m_base = r.json;
    m_info = r.info;
    m_modified = false;
    if (r.merged) {
        Project p = Project::fromJson(r.json);
        p.normalize();
        setProject(std::move(p));
        emit notice(tr("Saved together with changes made by other users"), r.conflicts);
    } else {
        emit stateChanged();
    }
    return true;
}

bool Document::saveAs(const QString &path, QString *error)
{
    const store::SaveResult r = store::save(path, {}, m_project.toJson(), m_user);
    if (!r.ok) {
        *error = r.error;
        return false;
    }
    ++m_generation;
    m_path = path;
    m_base = r.json;
    m_info = r.info;
    m_modified = false;
    m_seenSize = -1;
    emit stateChanged();
    return true;
}

bool Document::edit(const QString &text, const std::function<void(Project &)> &change)
{
    Project p = m_project;
    change(p);
    const QStringList fixes = p.normalize();
    if (p == m_project) return false;
    m_history.resize(m_pos);
    m_history.append({text, m_project, p});
    if (m_history.size() > kMaxUndo) m_history.removeFirst();
    m_pos = m_history.size();
    m_modified = true;
    setProject(std::move(p));
    if (!fixes.isEmpty()) emit notice(tr("Some links were adjusted"), fixes);
    return true;
}

// Moves the project from one state to another. If others changed it in the meantime, only our own change is moved.
void Document::step(const Project &from, const Project &to)
{
    Project target = to;
    if (!(m_project == from)) {
        const MergeResult m = mergeDocuments(store::canonical(from.toJson()), store::canonical(to.toJson()), store::canonical(m_project.toJson()));
        target = Project::fromJson(m.json);
        target.normalize();
    }
    m_modified = true;
    setProject(std::move(target));
}

void Document::undo()
{
    if (!canUndo()) return;
    const Step s = m_history[--m_pos];
    step(s.after, s.before);
}

void Document::redo()
{
    if (!canRedo()) return;
    const Step s = m_history[m_pos++];
    step(s.before, s.after);
}

void Document::checkRemote()
{
    if (m_path.isEmpty() || m_checking) return;
    m_checking = true;
    // File access may hang for a long time when a network share disappears: never do it on the GUI thread.
    QThreadPool::globalInstance()->start([self = QPointer<Document>(this), app = QCoreApplication::instance(), path = m_path, gen = m_generation,
                                          time = m_seenTime, size = m_seenSize] {
        const QFileInfo fi(path);
        const qint64 t = fi.exists() ? fi.lastModified().toMSecsSinceEpoch() : 0, s = fi.exists() ? fi.size() : -1;
        store::ReadResult r;
        if (s >= 0 && (t != time || s != size)) r = store::read(path);
        if (!app) return;
        QMetaObject::invokeMethod(app, [self, r, gen, t, s] {
            if (!self) return;
            self->m_checking = false;
            if (gen != self->m_generation) return;
            if (!r.ok || (self->isBusy && self->isBusy())) return; // retried at the next check
            self->m_seenTime = t;
            self->m_seenSize = s;
            self->applyRemote(r);
        }, Qt::QueuedConnection);
    });
}

void Document::applyRemote(const store::ReadResult &r)
{
    if (r.json == m_base || r.info.revision < m_info.revision) return;
    QStringList conflicts;
    Project p;
    if (m_modified) {
        const MergeResult m = mergeDocuments(m_base, store::canonical(m_project.toJson()), r.json);
        p = Project::fromJson(m.json);
        conflicts = m.conflicts;
    } else {
        p = Project::fromJson(r.json);
    }
    conflicts += p.normalize();
    m_base = r.json;
    m_info = r.info;
    setProject(std::move(p));
    emit notice(tr("Updated with changes saved by %1").arg(r.info.savedBy.isEmpty() ? tr("another user") : r.info.savedBy), conflicts);
}

} // namespace pp
