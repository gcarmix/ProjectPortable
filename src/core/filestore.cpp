#include "filestore.h"
#include "merge.h"
#include "model.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLockFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <QThread>

namespace pp::store {

static QString tr(const char *s) { return QCoreApplication::translate("pp", s); }

QJsonObject canonical(const QJsonObject &o)
{
    return QJsonDocument::fromJson(QJsonDocument(o).toJson(QJsonDocument::Compact)).object();
}

int headerVersion(const QByteArray &data)
{
    static const QRegularExpression re(QStringLiteral("^\\x{FEFF}?\\s*\\{\\s*\"format\"\\s*:\\s*\"ProjectPortable\"\\s*,\\s*\"formatVersion\"\\s*:\\s*(\\d{1,9})\\b"));
    return re.match(QString::fromUtf8(data.left(256))).captured(1).toInt();
}

static QByteArray toFile(QJsonObject o, const FileInfo &info)
{
    // QJsonObject sorts its members by name, so the header is written separately.
    const std::pair<const char *, QJsonValue> header[] = {
        {"format", o["format"]}, {"formatVersion", o["formatVersion"]}, {"revision", info.revision}, {"savedBy", info.savedBy}, {"savedAt", info.savedAt}};
    QByteArray out = "{\n";
    for (const auto &[key, value] : header) {
        out += QJsonDocument(QJsonObject{{QLatin1String(key), value}}).toJson().mid(2).chopped(3) + ",\n"; // without the braces
        o.remove(QLatin1String(key));
    }
    return out + QJsonDocument(o).toJson().mid(2);
}

ReadResult read(const QString &path)
{
    ReadResult r;
    QByteArray data;
    for (int attempt = 0;; ++attempt) { // another process may be replacing the file right now
        QFile f(path);
        if (f.open(QIODevice::ReadOnly)) {
            data = f.readAll();
            if (f.error() == QFile::NoError) break;
        }
        r.missing = !QFileInfo::exists(path);
        if (attempt >= 5) {
            r.error = r.missing ? tr("The file does not exist: %1").arg(path) : tr("Cannot read %1: %2").arg(path, f.errorString());
            return r;
        }
        QThread::msleep(60);
    }
    r.missing = false;
    const QString newer = tr("%1 was written by a newer version of ProjectPortable. Please update the program.").arg(path);
    const int version = headerVersion(data);
    if (version > kFormatVersion) { // the rest may be in a form unknown to this version
        r.error = newer;
        return r;
    }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &pe);
    if (!doc.isObject()) {
        r.error = data.trimmed().isEmpty() ? tr("%1 is empty.").arg(path)
            : version ? tr("%1 is a ProjectPortable project, but it is damaged or incomplete: %2 (at byte %3)").arg(path, pe.errorString()).arg(pe.offset)
                      : tr("%1 is not a ProjectPortable project.").arg(path);
        return r;
    }
    r.json = doc.object();
    if (r.json["format"].toString() != QLatin1String("ProjectPortable")) {
        r.error = tr("%1 is not a ProjectPortable project.").arg(path);
        return r;
    }
    if (r.json["formatVersion"].toInt() > kFormatVersion) {
        r.error = newer;
        return r;
    }
    r.info = {r.json["revision"].toInteger(), r.json["savedBy"].toString(), r.json["savedAt"].toString()};
    for (const char *k : {"revision", "savedBy", "savedAt"}) r.json.remove(QLatin1String(k));
    r.ok = true;
    return r;
}

SaveResult save(const QString &path, const QJsonObject &base, const QJsonObject &mine, const QString &user, int timeout)
{
    SaveResult r;
    QLockFile lock(path + QStringLiteral(".lock"));
    lock.setStaleLockTime(60000); // a computer that crashed or lost the network must not block the others forever
    if (!lock.tryLock(timeout)) {
        QString host, app;
        qint64 pid = 0;
        if (lock.error() == QLockFile::LockFailedError) {
            lock.getLockInfo(&pid, &host, &app);
            r.error = tr("The project file is being saved by another computer (%1). Please try again.").arg(host.isEmpty() ? tr("unknown") : host);
        } else {
            r.error = tr("Cannot write in the folder of %1. Check your permissions and the network connection.").arg(path);
        }
        return r;
    }

    QJsonObject out = canonical(mine);
    qint64 revision = 0;
    const ReadResult disk = read(path);
    if (!base.isEmpty()) {
        if (disk.ok) {
            if (disk.json != base) {
                const MergeResult m = mergeDocuments(base, out, disk.json);
                Project p = Project::fromJson(m.json);
                r.conflicts = m.conflicts + p.normalize();
                out = canonical(p.toJson());
                r.merged = true;
            }
        } else if (!disk.missing) {
            r.error = tr("The project file on disk cannot be merged, so it was left untouched. Use \"Save as\" to keep your work.\n\n%1").arg(disk.error);
            return r;
        }
    }
    if (disk.ok) revision = disk.info.revision;

    r.info = {revision + 1, user, QDateTime::currentDateTimeUtc().toString(Qt::ISODate)};
    const QByteArray data = toFile(out, r.info);
    for (int attempt = 0;; ++attempt) { // on Windows the replacement fails while someone is reading
        QSaveFile f(path);
        if (f.open(QIODevice::WriteOnly) && f.write(data) == data.size() && f.commit()) break;
        if (attempt >= 8) {
            r.error = tr("Cannot write %1: %2").arg(path, f.errorString());
            return r;
        }
        QThread::msleep(120);
    }
    r.json = out;
    r.ok = true;
    return r;
}

} // namespace pp::store
