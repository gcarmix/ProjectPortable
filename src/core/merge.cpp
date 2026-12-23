#include "merge.h"
#include <QCoreApplication>
#include <QHash>
#include <QJsonArray>

namespace pp {
namespace {

QString tr(const char *s) { return QCoreApplication::translate("pp", s); }

struct Merger {
    QStringList conflicts;

    static bool keyed(const QJsonValue &v)
    {
        if (!v.isArray()) return false;
        const QJsonArray a = v.toArray();
        for (const QJsonValue &x : a)
            if (!x.isObject() || !x["id"].isString()) return false;
        return true;
    }
    static bool keyedOrNone(const QJsonValue &v) { return v.isUndefined() || keyed(v); }

    static QString label(const QString &path, const QJsonObject &o)
    {
        const QString name = o["name"].toString();
        return name.isEmpty() ? path : name;
    }

    QJsonValue value(const QJsonValue &b, const QJsonValue &m, const QJsonValue &t, const QString &path, const QString &key)
    {
        if (m == t || t == b) return m;
        if (m == b) return t;
        if (key != QLatin1String("baseline") && m.isObject() && t.isObject()) return object(b.toObject(), m.toObject(), t.toObject(), path);
        if (keyedOrNone(b) && keyedOrNone(m) && keyedOrNone(t)) {
            const QJsonArray r = array(b.toArray(), m.toArray(), t.toArray(), path);
            return r.isEmpty() && (m.isUndefined() || t.isUndefined()) ? QJsonValue(QJsonValue::Undefined) : QJsonValue(r);
        }
        conflicts << tr("%1: \"%2\" was changed by both; your value was kept").arg(path, key);
        return m;
    }

    QJsonObject object(const QJsonObject &b, const QJsonObject &m, const QJsonObject &t, const QString &path)
    {
        QStringList keys = m.keys();
        for (const QString &k : t.keys())
            if (!m.contains(k)) keys << k;
        QJsonObject r;
        for (const QString &k : std::as_const(keys)) {
            const QJsonValue v = value(b.value(k), m.value(k), t.value(k), path, k);
            if (!v.isUndefined()) r[k] = v;
        }
        return r;
    }

    QJsonArray array(const QJsonArray &b, const QJsonArray &m, const QJsonArray &t, const QString &path)
    {
        using Map = QHash<QString, QJsonObject>;
        auto index = [](const QJsonArray &a, Map &map, QStringList &ids) {
            for (const QJsonValue &v : a) {
                const QJsonObject o = v.toObject();
                const QString id = o["id"].toString();
                if (!map.contains(id)) ids << id;
                map.insert(id, o);
            }
        };
        Map bm, mm, tm;
        QStringList bi, mi, ti;
        index(b, bm, bi);
        index(m, mm, mi);
        index(t, tm, ti);

        Map out;
        auto add = [&](const QString &id) {
            if (out.contains(id)) return;
            const bool inB = bm.contains(id), inM = mm.contains(id), inT = tm.contains(id);
            if (inM && inT) {
                out.insert(id, object(bm.value(id), mm[id], tm[id], label(path, mm[id])));
            } else if (!inB) {
                out.insert(id, inM ? mm[id] : tm[id]);
            } else {
                const QJsonObject kept = inM ? mm[id] : tm[id];
                if (kept == bm[id]) return; // deleted on one side, untouched on the other
                out.insert(id, kept);
                conflicts << (inM ? tr("%1 was deleted by another user but you changed it; it was kept")
                                  : tr("%1 was changed by another user after you deleted it; it was kept")).arg(label(path, kept));
            }
        };
        for (const QString &id : std::as_const(mi)) add(id);
        for (const QString &id : std::as_const(ti)) add(id);

        // Order: follow the side that reordered, then insert what only the other side has after its neighbour there.
        auto common = [](const QStringList &a, const Map &x) {
            QStringList r;
            for (const QString &i : a) if (x.contains(i)) r << i;
            return r;
        };
        const bool mineMoved = common(mi, bm) != common(bi, mm);
        const QStringList &lead = mineMoved ? mi : ti, &other = mineMoved ? ti : mi;
        QStringList order;
        for (const QString &i : lead) if (out.contains(i)) order << i;
        QString prev;
        const Map &leadMap = mineMoved ? mm : tm;
        for (const QString &i : other) {
            if (!out.contains(i)) continue;
            if (!leadMap.contains(i)) order.insert(prev.isEmpty() ? 0 : order.indexOf(prev) + 1, i);
            prev = i;
        }
        QJsonArray r;
        for (const QString &i : std::as_const(order)) r.append(out[i]);
        return r;
    }
};

} // namespace

MergeResult mergeDocuments(const QJsonObject &base, const QJsonObject &mine, const QJsonObject &theirs)
{
    Merger m;
    MergeResult r;
    r.json = m.object(base, mine, theirs, tr("Project"));
    r.conflicts = m.conflicts;
    return r;
}

} // namespace pp
