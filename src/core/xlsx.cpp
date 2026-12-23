#include "xlsx.h"
#include <QDate>
#include <QtEndian>
#include <array>

namespace pp::xlsx {
namespace {

quint32 crc32(const QByteArray &data)
{
    static const auto table = [] {
        std::array<quint32, 256> t{};
        for (quint32 i = 0; i < 256; ++i) {
            quint32 c = i;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    quint32 c = 0xFFFFFFFFu;
    for (const char ch : data) c = table[(c ^ quint8(ch)) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

class Zip {
public:
    void add(const QByteArray &name, const QByteArray &data)
    {
        // qCompress = 4 bytes size + zlib header (2) + deflate stream + checksum (4)
        const QByteArray z = qCompress(data);
        const QByteArray packed = z.mid(6, z.size() - 10);
        QByteArray common;
        put16(common, 20);     // version needed
        put16(common, 0x0800); // UTF-8 names
        put16(common, 8);      // deflate
        put16(common, 0);      // time
        put16(common, 0x0021); // date: 1980-01-01, exports of the same project are identical
        put32(common, crc32(data));
        put32(common, quint32(packed.size()));
        put32(common, quint32(data.size()));
        put16(common, quint16(name.size()));
        put16(common, 0);
        const quint32 offset = quint32(m_out.size());
        m_out += "PK\x03\x04" + common + name + packed;
        m_dir += "PK\x01\x02";
        put16(m_dir, 20);
        m_dir += common;
        put16(m_dir, 0); // comment
        put16(m_dir, 0); // disk
        put16(m_dir, 0); // internal attributes
        put32(m_dir, 0); // external attributes
        put32(m_dir, offset);
        m_dir += name;
        ++m_count;
    }
    QByteArray finish()
    {
        QByteArray end("PK\x05\x06");
        put16(end, 0);
        put16(end, 0);
        put16(end, m_count);
        put16(end, m_count);
        put32(end, quint32(m_dir.size()));
        put32(end, quint32(m_out.size()));
        put16(end, 0);
        return m_out + m_dir + end;
    }

private:
    template<class T> static void put(QByteArray &b, T v)
    {
        v = qToLittleEndian(v);
        b.append(reinterpret_cast<const char *>(&v), sizeof v);
    }
    static void put16(QByteArray &b, quint16 v) { put(b, v); }
    static void put32(QByteArray &b, quint32 v) { put(b, v); }
    QByteArray m_out, m_dir;
    quint16 m_count = 0;
};

QString escape(const QString &s)
{
    QString clean;
    for (const QChar c : s) // control characters are not allowed in XML at all
        if (c >= u' ' || c == u'\n' || c == u'\t') clean += c;
    return clean.left(32767).toHtmlEscaped(); // Excel's limit for one cell
}

QString columnName(int c)
{
    QString s;
    for (++c; c > 0; c = (c - 1) / 26) s.prepend(QChar('A' + (c - 1) % 26));
    return s;
}

const char *kHead = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n";
#define NS "http://schemas.openxmlformats.org/spreadsheetml/2006/main"
#define REL "http://schemas.openxmlformats.org/officeDocument/2006/relationships"
#define PKG "http://schemas.openxmlformats.org/package/2006/"
#define CT "application/vnd.openxmlformats-officedocument.spreadsheetml."

class Styles {
public:
    int id(const Style &s)
    {
        qsizetype i = m_list.indexOf(s);
        if (i < 0) {
            i = m_list.size();
            m_list.append(s);
        }
        return int(i);
    }
    QString xml() const
    {
        QString formats, fonts, xfs;
        QStringList codes;
        for (const Style &s : m_list) {
            int fmt = 0;
            if (!s.format.isEmpty()) {
                if (!codes.contains(s.format)) {
                    codes << s.format;
                    formats += QStringLiteral("<numFmt numFmtId=\"%1\" formatCode=\"%2\"/>").arg(163 + codes.size()).arg(escape(s.format));
                }
                fmt = 164 + int(codes.indexOf(s.format));
            }
            const int font = int(fonts.count("<font>"));
            fonts += QStringLiteral("<font>") + (s.bold || s.header ? "<b/>" : "") + "<sz val=\"11\"/>"
                   + QStringLiteral("<color rgb=\"FF%1\"/>").arg(s.header ? QStringLiteral("FFFFFF") : s.color.isEmpty() ? QStringLiteral("191919") : s.color)
                   + "<name val=\"Calibri\"/><family val=\"2\"/></font>";
            QString align = QStringLiteral("<alignment vertical=\"%1\"").arg(s.header ? "center" : "top");
            if (s.header) align += " horizontal=\"center\"";
            if (s.header || s.wrap) align += " wrapText=\"1\"";
            if (s.indent) align += QStringLiteral(" horizontal=\"left\" indent=\"%1\"").arg(qMin(s.indent, 15));
            xfs += QStringLiteral("<xf numFmtId=\"%1\" fontId=\"%2\" fillId=\"%3\" borderId=\"0\" xfId=\"0\" applyNumberFormat=\"1\" applyFont=\"1\" applyFill=\"1\" applyAlignment=\"1\">%4/></xf>")
                       .arg(fmt).arg(font).arg(s.header ? 2 : 0).arg(align);
        }
        return QStringLiteral("<styleSheet xmlns=\"" NS "\">")
             + (codes.isEmpty() ? QString() : QStringLiteral("<numFmts count=\"%1\">%2</numFmts>").arg(codes.size()).arg(formats))
             + QStringLiteral("<fonts count=\"%1\">").arg(m_list.size()) + fonts
             + "</fonts><fills count=\"3\"><fill><patternFill patternType=\"none\"/></fill><fill><patternFill patternType=\"gray125\"/></fill>"
               "<fill><patternFill patternType=\"solid\"><fgColor rgb=\"FF1F64C8\"/><bgColor indexed=\"64\"/></patternFill></fill></fills>"
               "<borders count=\"1\"><border><left/><right/><top/><bottom/><diagonal/></border></borders>"
               "<cellStyleXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\"/></cellStyleXfs>"
             + QStringLiteral("<cellXfs count=\"%1\">").arg(m_list.size()) + xfs
             + "</cellXfs><cellStyles count=\"1\"><cellStyle name=\"Normal\" xfId=\"0\" builtinId=\"0\"/></cellStyles></styleSheet>";
    }

private:
    QVector<Style> m_list{Style{}};
};

QString sheetXml(const Sheet &s, Styles &styles, bool active)
{
    int columns = 1, depth = 0;
    for (const auto &r : s.rows) columns = qMax<int>(columns, r.size());
    for (int o : s.outline) depth = qMax(depth, qMin(o, 7)); // Excel supports seven levels
    const bool table = s.table && !s.rows.isEmpty();

    QString x = QStringLiteral("<worksheet xmlns=\"" NS "\"><sheetPr><outlinePr summaryBelow=\"0\"/></sheetPr><sheetViews><sheetView%1 workbookViewId=\"0\">").arg(active ? " tabSelected=\"1\"" : "");
    if (table)
        x += s.frozenColumns ? QStringLiteral("<pane xSplit=\"%1\" ySplit=\"1\" topLeftCell=\"%2\" activePane=\"bottomRight\" state=\"frozen\"/>").arg(s.frozenColumns).arg(columnName(s.frozenColumns) + '2')
                             : QStringLiteral("<pane ySplit=\"1\" topLeftCell=\"A2\" activePane=\"bottomLeft\" state=\"frozen\"/>");
    x += QStringLiteral("</sheetView></sheetViews><sheetFormatPr defaultRowHeight=\"15\"") + (depth ? QStringLiteral(" outlineLevelRow=\"%1\"").arg(depth) : QString()) + "/>";
    if (!s.widths.isEmpty()) {
        x += "<cols>";
        for (int c = 0; c < s.widths.size(); ++c) x += QStringLiteral("<col min=\"%1\" max=\"%1\" width=\"%2\" customWidth=\"1\"/>").arg(c + 1).arg(s.widths[c]);
        x += "</cols>";
    }
    x += "<sheetData>";
    for (int r = 0; r < s.rows.size(); ++r) {
        x += QStringLiteral("<row r=\"%1\"").arg(r + 1);
        if (const int o = qMin(s.outline.value(r), 7)) x += QStringLiteral(" outlineLevel=\"%1\"").arg(o);
        if (table && r == 0) x += " ht=\"32\" customHeight=\"1\"";
        x += '>';
        for (int c = 0; c < s.rows[r].size(); ++c) {
            const Cell &k = s.rows[r][c];
            const QString at = QStringLiteral("<c r=\"%1%2\" s=\"%3\"").arg(columnName(c)).arg(r + 1).arg(styles.id(k.style));
            switch (k.value.typeId()) {
            case QMetaType::UnknownType: x += at + "/>"; break;
            case QMetaType::Int: case QMetaType::LongLong: case QMetaType::Double:
                x += at + "><v>" + QString::number(k.value.toDouble(), 'g', 15) + "</v></c>";
                break;
            case QMetaType::Bool: x += at + " t=\"b\"><v>" + (k.value.toBool() ? '1' : '0') + "</v></c>"; break;
            case QMetaType::QDate:
                if (const QDate d = k.value.toDate(); d.isValid()) x += at + "><v>" + QString::number(QDate(1899, 12, 30).daysTo(d)) + "</v></c>";
                else x += at + "/>";
                break;
            default: // inline text is never evaluated as a formula
                if (k.value.toString().isEmpty()) {
                    x += at + "/>";
                    break;
                }
                x += at + " t=\"inlineStr\"><is><t xml:space=\"preserve\">" + escape(k.value.toString()) + "</t></is></c>";
            }
        }
        x += "</row>";
    }
    x += "</sheetData>";
    if (table) x += QStringLiteral("<autoFilter ref=\"A1:%1%2\"/>").arg(columnName(columns - 1)).arg(s.rows.size());
    return x + "<pageMargins left=\"0.4\" right=\"0.4\" top=\"0.5\" bottom=\"0.5\" header=\"0.3\" footer=\"0.3\"/>"
               "<pageSetup paperSize=\"9\" orientation=\"landscape\"/></worksheet>";
}

} // namespace

QByteArray Workbook::toBytes() const
{
    Zip zip;
    Styles styles;
    const auto add = [&](const QByteArray &name, const QString &xml) { zip.add(name, kHead + xml.toUtf8()); };
    QString types, list, rels;
    for (int i = 0; i < sheets.size(); ++i) {
        types += QStringLiteral("<Override PartName=\"/xl/worksheets/sheet%1.xml\" ContentType=\"" CT "worksheet+xml\"/>").arg(i + 1);
        list += QStringLiteral("<sheet name=\"%1\" sheetId=\"%2\" r:id=\"rId%2\"/>").arg(escape(sheets[i].name)).arg(i + 1);
        rels += QStringLiteral("<Relationship Id=\"rId%1\" Type=\"" REL "/worksheet\" Target=\"worksheets/sheet%1.xml\"/>").arg(i + 1);
    }
    add("[Content_Types].xml", "<Types xmlns=\"" PKG "content-types\"><Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
        "<Default Extension=\"xml\" ContentType=\"application/xml\"/><Override PartName=\"/xl/workbook.xml\" ContentType=\"" CT "sheet.main+xml\"/>"
        "<Override PartName=\"/xl/styles.xml\" ContentType=\"" CT "styles+xml\"/>" + types + "</Types>");
    add("_rels/.rels", QStringLiteral("<Relationships xmlns=\"" PKG "relationships\"><Relationship Id=\"rId1\" Type=\"" REL "/officeDocument\" Target=\"xl/workbook.xml\"/></Relationships>"));
    add("xl/workbook.xml", "<workbook xmlns=\"" NS "\" xmlns:r=\"" REL "\"><bookViews><workbookView/></bookViews><sheets>" + list + "</sheets></workbook>");
    add("xl/_rels/workbook.xml.rels", "<Relationships xmlns=\"" PKG "relationships\">" + rels
        + QStringLiteral("<Relationship Id=\"rId%1\" Type=\"" REL "/styles\" Target=\"styles.xml\"/></Relationships>").arg(sheets.size() + 1));
    for (int i = 0; i < sheets.size(); ++i) add("xl/worksheets/sheet" + QByteArray::number(i + 1) + ".xml", sheetXml(sheets[i], styles, i == 0));
    add("xl/styles.xml", styles.xml());
    return zip.finish();
}

} // namespace pp::xlsx
