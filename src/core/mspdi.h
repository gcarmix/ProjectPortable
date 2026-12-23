#pragma once
#include "scheduler.h"

// Exchange with Microsoft Project through its documented XML format ("Microsoft Project Data Interchange").
namespace pp::mspdi {

struct ImportResult {
    bool ok = false;
    QString error;
    Project project;
    QStringList notes; // what could not be taken over exactly
};

bool looksLikeProjectFile(const QByteArray &head); // Project XML, or a binary .mpp that gets a helpful message
ImportResult importXml(const QByteArray &data);
QByteArray exportXml(const Project &p, const Schedule &s);

} // namespace pp::mspdi
