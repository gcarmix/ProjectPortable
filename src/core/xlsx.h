#pragma once
#include <QHash>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVector>

// Minimal writer for Excel workbooks (.xlsx): typed cells, a few styles, frozen header, filter and outline.
namespace pp::xlsx {

struct Style {
    QString format; // Excel number format, empty = general
    bool bold = false, header = false, wrap = false;
    int indent = 0;
    QString color;  // text colour as RRGGBB, empty = automatic
    bool operator==(const Style &) const = default;
};

struct Cell {
    QVariant value; // invalid = empty; numbers, QDate and bool keep their type, everything else is text
    Style style;
};

struct Sheet {
    QString name;
    QVector<double> widths;     // characters
    QVector<QVector<Cell>> rows;
    QVector<int> outline;       // outline level of each row, may be empty
    bool table = true;          // first row is a header: frozen, with filter buttons
    int frozenColumns = 0;
};

struct Workbook {
    QVector<Sheet> sheets;
    QByteArray toBytes() const; // the complete file
};

} // namespace pp::xlsx
