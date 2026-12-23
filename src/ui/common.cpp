#include "common.h"
#include <QCoreApplication>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpression>
#include <functional>

namespace pp::ui {

static QString tr(const char *s) { return QCoreApplication::translate("pp", s); }

QString dateText(const QDate &d)
{
    if (!d.isValid()) return {};
    return QLocale().toString(d, QStringLiteral("ddd ")) + formatDate(d);
}
QString editDateFormat()
{
    QString f = dateFormat();
    if (!f.contains("yyyy")) f.replace("yy", "yyyy"); // two digits would be read as 19xx
    return f;
}

QString dateText(Minutes t) { return t == kNoTime ? QString() : dateText(dateOf(t)); }

QString moneyText(const Project &p, double v)
{
    const double a = qAbs(v);
    const QString n = QLocale().toString(v, 'f', a >= 100000 || qFuzzyCompare(a, std::floor(a)) ? 0 : 2);
    return p.currency.isEmpty() ? n : n + ' ' + p.currency;
}

QString unitsText(const Resource &r, double u)
{
    return r.type == ResourceType::Work ? QStringLiteral("%1%").arg(qRound(u * 100)) : QLocale().toString(u, 'g', 10);
}

QString assignmentsText(const Project &p, const Task &t)
{
    QStringList l;
    for (const Assignment &a : t.assignments) {
        const int r = p.resourceIndex(a.resource);
        if (r < 0) continue;
        const Resource &res = p.resources[r];
        l << (res.type == ResourceType::Work && a.units == 1.0 ? res.name : QStringLiteral("%1[%2]").arg(res.name, unitsText(res, a.units)));
    }
    return l.join(QStringLiteral("; "));
}

bool parseAssignments(Project &p, const QString &text, QVector<Assignment> *out, QString *error)
{
    static const QRegularExpression re(QStringLiteral("^([^\\[\\]]+?)\\s*(?:\\[\\s*([\\d.,]+)\\s*%?\\s*\\])?$"));
    for (const QString &raw : text.split(';', Qt::SkipEmptyParts)) {
        const QString s = raw.trimmed();
        if (s.isEmpty()) continue;
        const auto m = re.match(s);
        bool ok = true;
        double units = 1;
        if (m.hasMatch() && !m.captured(2).isEmpty()) {
            units = QLocale().toDouble(m.captured(2), &ok);
            if (!ok) units = m.captured(2).toDouble(&ok);
        }
        if (!m.hasMatch() || !ok) {
            *error = tr("\"%1\" is not valid. Use for example: Anna; Bob[50%]").arg(s);
            return false;
        }
        const QString name = m.captured(1);
        int r = -1;
        for (int i = 0; i < p.resources.size() && r < 0; ++i)
            if (p.resources[i].name.compare(name, Qt::CaseInsensitive) == 0) r = i;
        if (r < 0) {
            Resource n;
            n.id = newId();
            n.name = name;
            n.initials = name.left(1).toUpper();
            p.resources.append(n);
            r = p.resources.size() - 1;
        }
        if (p.resources[r].type == ResourceType::Work && !m.captured(2).isEmpty()) units /= 100;
        out->append({p.resources[r].id, units});
    }
    return true;
}

QString warningsText(const TaskCalc &c) { return c.warnings.join('\n'); }

QColor statusColor(Status s)
{
    switch (s) {
    case Status::NotStarted: return QColor("#8a8a8a");
    case Status::OnTime: return col::blue;
    case Status::Late: return col::critical;
    case Status::Slipping: return col::warning;
    case Status::Done: return col::good;
    case Status::DoneLate: return col::orange;
    }
    return {};
}

// ---------------------------------------------------------------- icons (32 x 32 grid)

namespace {
using P = QPainter;
const QColor R("#dc3c3d"), O("#f2a600"), W(Qt::white), Ok("#0aac23");
QColor B("#257de0"), G("#1b4b86"), D("#4a4a4a"); // accent and outline, lighter on a dark background

void pen(P &p, const QColor &c, double w = 2.4) { p.setPen(QPen(c, w, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin)); p.setBrush(Qt::NoBrush); }
void fill(P &p, const QColor &c) { p.setPen(Qt::NoPen); p.setBrush(c); }
void poly(P &p, std::initializer_list<QPointF> pts) { p.drawPolygon(QPolygonF(QList<QPointF>(pts))); }
void line(P &p, std::initializer_list<QPointF> pts) { p.drawPolyline(QPolygonF(QList<QPointF>(pts))); }
void page(P &p) { pen(p, D, 2); p.setBrush(W); poly(p, {{7, 3}, {19, 3}, {25, 9}, {25, 29}, {7, 29}}); line(p, {{19, 3}, {19, 9}, {25, 9}}); }
void person(P &p, double x, double y, double s, const QColor &c)
{
    fill(p, c);
    p.drawEllipse(QPointF(x, y), 4.5 * s, 4.5 * s);
    QPainterPath b;
    b.moveTo(x - 9 * s, y + 17 * s);
    b.cubicTo(x - 9 * s, y + 3 * s, x + 9 * s, y + 3 * s, x + 9 * s, y + 17 * s);
    p.drawPath(b);
}
void plus(P &p, double x, double y, const QColor &c = G) { fill(p, c); p.drawEllipse(QPointF(x, y), 7, 7); pen(p, W, 2.2); line(p, {{x - 3.5, y}, {x + 3.5, y}}); line(p, {{x, y - 3.5}, {x, y + 3.5}}); }
void cross(P &p, double x, double y) { fill(p, R); p.drawEllipse(QPointF(x, y), 7, 7); pen(p, W, 2.2); line(p, {{x - 2.7, y - 2.7}, {x + 2.7, y + 2.7}}); line(p, {{x + 2.7, y - 2.7}, {x - 2.7, y + 2.7}}); }
void rows(P &p) { pen(p, D, 2); line(p, {{14, 8}, {28, 8}}); line(p, {{18, 16}, {28, 16}}); line(p, {{14, 24}, {28, 24}}); }
void calendar(P &p) { pen(p, D, 2); p.setBrush(W); p.drawRoundedRect(QRectF(4, 6, 24, 22), 2, 2); fill(p, G); p.drawRect(QRectF(5, 7, 22, 5)); fill(p, D); for (int y = 0; y < 3; ++y) for (int x = 0; x < 4; ++x) p.drawRect(QRectF(8 + x * 4.6, 14.5 + y * 4.2, 2.4, 2.4)); }
void gantt(P &p) { fill(p, B); p.drawRoundedRect(QRectF(4, 5, 13, 5), 1, 1); p.drawRoundedRect(QRectF(11, 13.5, 13, 5), 1, 1); fill(p, G); p.drawRoundedRect(QRectF(18, 22, 10, 5), 1, 1); }
void arrow(P &p, double d) { fill(p, G); poly(p, {{16 + 10 * d, 16}, {16, 7}, {16, 12.5}, {16 - 10 * d, 12.5}, {16 - 10 * d, 19.5}, {16, 19.5}, {16, 25}}); }
void turn(P &p, bool right)
{
    if (right) { p.translate(32, 0); p.scale(-1, 1); }
    pen(p, B, 3.2);
    QPainterPath a;
    a.moveTo(6, 12);
    a.cubicTo(18, 6, 30, 14, 24, 26);
    p.drawPath(a);
    line(p, {{13, 5}, {5.5, 12}, {14, 17}});
}
void bar(P &p, int pct)
{
    pen(p, D, 2);
    p.setBrush(W);
    p.drawRoundedRect(QRectF(3, 4, 26, 9), 2, 2);
    fill(p, pct == 100 ? Ok : B);
    p.drawRect(QRectF(5, 6, 22 * pct / 100.0, 5));
    QFont f = p.font();
    f.setPixelSize(12);
    f.setBold(true);
    p.setFont(f);
    p.setPen(D);
    p.drawText(QRectF(0, 15, 32, 16), Qt::AlignCenter, QString::number(pct));
}
void link(P &p) { pen(p, D, 3); p.save(); p.translate(16, 16); p.rotate(-45); p.drawRoundedRect(QRectF(-13, -4, 14, 8), 4, 4); p.drawRoundedRect(QRectF(-1, -4, 14, 8), 4, 4); p.restore(); }

const QHash<QString, std::function<void(P &)>> &table()
{
    static const QHash<QString, std::function<void(P &)>> t{
        {"app", [](P &p) { fill(p, QColor("#16304f")); p.drawEllipse(QRectF(1, 1, 30, 30)); fill(p, QColor("#5aa9ff")); p.drawRoundedRect(QRectF(6, 9.5, 12, 4), 2, 2); fill(p, W); p.drawRoundedRect(QRectF(10, 15, 15, 4), 2, 2); fill(p, QColor("#ffc53d")); p.drawRoundedRect(QRectF(15, 20.5, 8, 4), 2, 2); }},
        {"new", [](P &p) { page(p); }},
        {"open", [](P &p) { fill(p, QColor("#d59a1c")); p.drawRoundedRect(QRectF(3, 7, 24, 19), 2, 2); fill(p, QColor("#ffd36b")); poly(p, {{8, 13}, {31, 13}, {26, 27}, {3, 27}}); }},
        {"save", [](P &p) { fill(p, G); p.drawRoundedRect(QRectF(4, 4, 24, 24), 2, 2); fill(p, W); p.drawRect(QRectF(10, 4, 12, 8)); p.drawRect(QRectF(8, 17, 16, 11)); fill(p, G); p.drawRect(QRectF(17, 5, 3, 6)); }},
        {"undo", [](P &p) { turn(p, false); }},
        {"redo", [](P &p) { turn(p, true); }},
        {"task-add", [](P &p) { gantt(p); plus(p, 24, 24); }},
        {"milestone", [](P &p) { fill(p, D); poly(p, {{16, 4}, {28, 16}, {16, 28}, {4, 16}}); }},
        {"delete", [](P &p) { rows(p); cross(p, 9, 16); }},
        {"indent", [](P &p) { arrow(p, 1); }},
        {"outdent", [](P &p) { arrow(p, -1); }},
        {"up", [](P &p) { p.translate(16, 16); p.rotate(-90); p.translate(-16, -16); arrow(p, 1); }},
        {"down", [](P &p) { p.translate(16, 16); p.rotate(90); p.translate(-16, -16); arrow(p, 1); }},
        {"link", [](P &p) { link(p); }},
        {"unlink", [](P &p) { link(p); pen(p, R, 3); line(p, {{6, 6}, {26, 26}}); }},
        {"info", [](P &p) { page(p); fill(p, B); p.drawEllipse(QPointF(22, 22), 8, 8); pen(p, W, 2.6); line(p, {{22, 21.5}, {22, 26}}); line(p, {{22, 17.8}, {22, 17.9}}); }},
        {"pct0", [](P &p) { bar(p, 0); }},
        {"pct25", [](P &p) { bar(p, 25); }},
        {"pct50", [](P &p) { bar(p, 50); }},
        {"pct75", [](P &p) { bar(p, 75); }},
        {"pct100", [](P &p) { bar(p, 100); }},
        {"ontrack", [](P &p) { fill(p, Ok); p.drawEllipse(QPointF(16, 16), 12, 12); pen(p, W, 3.4); line(p, {{10, 16.5}, {14.5, 21}, {22.5, 11.5}}); }},
        {"manual", [](P &p) { fill(p, O); poly(p, {{16, 4}, {21, 9}, {19, 14}, {23, 19}, {9, 19}, {13, 14}, {11, 9}}); pen(p, D, 2.4); line(p, {{16, 19}, {16, 29}}); }},
        {"auto", [](P &p) { gantt(p); fill(p, O); poly(p, {{4, 17}, {13, 23}, {4, 29}}); }},
        {"resource-add", [](P &p) { person(p, 13, 9, 1.05, B); plus(p, 24, 24); }},
        {"resource", [](P &p) { person(p, 22, 8, .85, QColor("#84b9f3")); person(p, 12, 10, 1, B); }},
        {"assign", [](P &p) { person(p, 11, 8, .95, B); pen(p, G, 3); line(p, {{18, 24}, {28, 24}}); line(p, {{24, 20}, {28.5, 24}, {24, 28}}); }},
        {"calendar", [](P &p) { calendar(p); }},
        {"dayoff", [](P &p) { calendar(p); cross(p, 24, 24); }},
        {"baseline", [](P &p) { fill(p, B); p.drawRoundedRect(QRectF(4, 6, 20, 6), 1, 1); fill(p, QColor("#a0a0a0")); p.drawRoundedRect(QRectF(4, 13.5, 16, 4), 1, 1); pen(p, Ok, 3); line(p, {{12, 25}, {16, 29}, {27, 20}}); }},
        {"project", [](P &p) { page(p); fill(p, B); p.drawRect(QRectF(11, 14, 7, 3)); p.drawRect(QRectF(14, 19, 8, 3)); fill(p, G); p.drawRect(QRectF(16, 24, 6, 3)); }},
        {"gantt", [](P &p) { pen(p, QColor("#b5b5b5"), 1); for (int x : {10, 18, 26}) line(p, {{double(x), 3}, {double(x), 29}}); gantt(p); }},
        {"wbs", [](P &p) { pen(p, D, 2); line(p, {{16, 10}, {16, 17}}); line(p, {{7, 22}, {7, 17}, {25, 17}, {25, 22}}); fill(p, G); p.drawRoundedRect(QRectF(9, 4, 14, 8), 1.5, 1.5); fill(p, B); p.drawRoundedRect(QRectF(2, 21, 11, 7), 1.5, 1.5); p.drawRoundedRect(QRectF(19, 21, 11, 7), 1.5, 1.5); }},
        {"work", [](P &p) { pen(p, D, 2.4); p.setBrush(W); p.drawEllipse(QPointF(16, 16), 12, 12); pen(p, B, 2.8); line(p, {{16, 9}, {16, 16}, {21, 19}}); }},
        {"cost", [](P &p) { fill(p, O); p.drawEllipse(QPointF(16, 16), 12.5, 12.5); fill(p, QColor("#ffd36b")); p.drawEllipse(QPointF(16, 16), 9.5, 9.5); QFont f = p.font(); f.setPixelSize(16); f.setBold(true); p.setFont(f); p.setPen(QColor("#7a5200")); p.drawText(QRectF(0, 0, 32, 32), Qt::AlignCenter, QStringLiteral("¤")); }},
        {"critical", [](P &p) { fill(p, R); p.drawRoundedRect(QRectF(4, 5, 13, 5), 1, 1); p.drawRoundedRect(QRectF(15, 22, 13, 5), 1, 1); pen(p, R, 2); line(p, {{17, 8}, {21, 8}, {21, 20}}); }},
        {"zoom-in", [](P &p) { pen(p, D, 3); p.drawEllipse(QPointF(13, 13), 9, 9); line(p, {{20, 20}, {28, 28}}); pen(p, G, 2.6); line(p, {{9, 13}, {17, 13}}); line(p, {{13, 9}, {13, 17}}); }},
        {"zoom-out", [](P &p) { pen(p, D, 3); p.drawEllipse(QPointF(13, 13), 9, 9); line(p, {{20, 20}, {28, 28}}); pen(p, G, 2.6); line(p, {{9, 13}, {17, 13}}); }},
        {"fit", [](P &p) { pen(p, D, 2.6); line(p, {{4, 6}, {4, 26}}); line(p, {{28, 6}, {28, 26}}); pen(p, G, 2.6); line(p, {{8, 16}, {24, 16}}); line(p, {{12, 12}, {8, 16}, {12, 20}}); line(p, {{20, 12}, {24, 16}, {20, 20}}); }},
        {"today", [](P &p) { calendar(p); fill(p, R); p.drawEllipse(QPointF(22, 21), 5, 5); }},
        {"sync", [](P &p) { pen(p, G, 3); p.drawArc(QRectF(6, 6, 20, 20), 30 * 16, 130 * 16); p.drawArc(QRectF(6, 6, 20, 20), 210 * 16, 130 * 16); fill(p, G); poly(p, {{20, 13}, {29, 13}, {26, 5}}); poly(p, {{12, 19}, {3, 19}, {6, 27}}); }},
        {"excel", [](P &p) { page(p); pen(p, B, 1.6); p.drawRect(QRectF(10.5, 13, 11, 12)); line(p, {{10.5, 17}, {21.5, 17}}); line(p, {{10.5, 21}, {21.5, 21}}); line(p, {{15, 13}, {15, 25}}); }},
        {"msimport", [](P &p) { page(p); gantt(p); fill(p, G); poly(p, {{1, 21}, {8, 21}, {8, 17}, {15, 24}, {8, 31}, {8, 27}, {1, 27}}); }},
        {"msexport", [](P &p) { page(p); fill(p, B); p.drawRect(QRectF(10, 13, 8, 3)); fill(p, G); poly(p, {{16, 21}, {23, 21}, {23, 17}, {31, 24}, {23, 31}, {23, 27}, {16, 27}}); }},
        {"export", [](P &p) { page(p); pen(p, R, 3); line(p, {{16, 14}, {16, 24}}); line(p, {{11.5, 20}, {16, 24.5}, {20.5, 20}}); }},
    };
    return t;
}
} // namespace

QIcon icon(const QString &name)
{
    static QHash<QString, QIcon> cache;
    auto it = cache.constFind(name);
    if (it != cache.constEnd()) return *it;
    QIcon ic;
    const bool light = name.endsWith(QLatin1String("@light"));
    const auto draw = table().value(light ? name.chopped(6) : name);
    const QColor blue = B, accent = G, outline = D;
    if (light) B = QColor("#5aa9ff"), G = QColor("#8cc4ff"), D = QColor("#d5e0ec");
    Q_ASSERT_X(draw, "icon", qPrintable(name));
    for (int size : {16, 20, 24, 32, 48, 64, 128}) {
        if (!draw) break;
        QPixmap pm(size, size);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        p.scale(size / 32.0, size / 32.0);
        draw(p);
        p.end();
        ic.addPixmap(pm);
    }
    B = blue, G = accent, D = outline;
    return *cache.insert(name, ic);
}

} // namespace pp::ui
