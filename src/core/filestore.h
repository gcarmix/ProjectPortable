#pragma once
#include <QByteArray>
#include <QJsonObject>
#include <QStringList>

// Reading and writing of project files that several people may have open at the same time.
// Writers take "<file>.lock", re-read the file, merge what others saved meanwhile and
// replace the file atomically, so readers see either the old or the new document, never half of one.
//
// A project file (.prjp) is a JSON object whose first members are always "format" and "formatVersion", so the
// kind of file can be told from its first bytes. Files of development versions before 1.0 (.json) have them further down.
namespace pp::store {

inline constexpr char kSuffix[] = "prjp";
int headerVersion(const QByteArray &data); // format version in the header, or 0 without a header

struct FileInfo {
    qint64 revision = 0;
    QString savedBy, savedAt;
};

struct ReadResult {
    bool ok = false, missing = false;
    QString error;
    QJsonObject json; // without the bookkeeping fields
    FileInfo info;
};

struct SaveResult {
    bool ok = false;
    bool merged = false; // other people's changes were included
    QString error;
    QJsonObject json;    // what is now in the file
    FileInfo info;
    QStringList conflicts;
};

QJsonObject canonical(const QJsonObject &o); // as it would look after a round trip through the file
ReadResult read(const QString &path);

// `base` is the document as last read from / written to `path`; empty to overwrite unconditionally.
SaveResult save(const QString &path, const QJsonObject &base, const QJsonObject &mine, const QString &user, int lockTimeoutMs = 10000);

} // namespace pp::store
