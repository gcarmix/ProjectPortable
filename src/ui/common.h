#pragma once
#include "core/document.h"
#include <QColor>
#include <QIcon>

namespace pp::ui {

namespace col {
inline const QColor brand{"#1f64c8"}, brandDark{"#16304f"}, brandLight{"#e3edfb"};
inline const QColor ink{"#191919"}, inkSoft{"#666666"}, grid{"#e7e7e7"}, axis{"#c2c2c2"}, page{"#f3f3f3"};
inline const QColor blue{"#257de0"}, blueLight{"#84b9f3"}, blueDark{"#1757ac"}, orange{"#f47230"};
inline const QColor good{"#0aac23"}, warning{"#fbb315"}, critical{"#dc3c3d"}, criticalLight{"#f3a9a9"}, criticalDark{"#9c2223"};
}

QString dateText(Minutes t); // with the day of the week
QString editDateFormat();    // for input fields: always with a four digit year
QString dateText(const QDate &d);
QString moneyText(const Project &p, double v);
QString unitsText(const Resource &r, double units);
QString assignmentsText(const Project &p, const Task &t);
// "Anna; Bob[50%]" - names that do not exist yet are created as new resources
bool parseAssignments(Project &p, const QString &text, QVector<Assignment> *out, QString *error);
QString warningsText(const TaskCalc &c);
QColor statusColor(Status s);
// Vector icons drawn in code, no external files needed. "name@light" is drawn for a dark background.
QIcon icon(const QString &name);

} // namespace pp::ui
