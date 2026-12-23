#pragma once
#include <QJsonObject>
#include <QStringList>

namespace pp {

struct MergeResult {
    QJsonObject json;
    QStringList conflicts; // human readable; the local value won unless stated otherwise
};

// Field level three-way merge of two project documents that both derive from `base`.
// Arrays of objects with an "id" are merged element by element, everything else is atomic.
// Edits win over deletions so that nobody loses work.
MergeResult mergeDocuments(const QJsonObject &base, const QJsonObject &mine, const QJsonObject &theirs);

} // namespace pp
