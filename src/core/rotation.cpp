#include "rotation.h"

#include <QRandomGenerator>
#include <QVector>

namespace lw {

QString pickNextPlayable(const QList<WallpaperItem> &items, const QString &activeKey,
                         bool shuffle, quint32 seed) {
    QVector<int> eligible;
    int activeIndex = -1;
    for (int i = 0; i < items.size(); ++i) {
        if (!items.at(i).canApply()) continue;
        if (items.at(i).key == activeKey) activeIndex = i;
        eligible.append(i);
    }
    if (eligible.isEmpty()) return QString();
    if (eligible.size() == 1 && activeIndex >= 0) return QString();
    if (shuffle) {
        QVector<int> others;
        for (int idx : eligible) if (idx != activeIndex) others.append(idx);
        if (others.isEmpty()) return QString();
        QRandomGenerator rng(seed);
        return items.at(others.at(rng.bounded(others.size()))).key;
    }
    if (activeIndex >= 0) {
        for (int step = 1; step <= items.size(); ++step) {
            const int idx = (activeIndex + step) % items.size();
            if (items.at(idx).canApply()) return items.at(idx).key;
        }
        return QString();
    }
    return items.at(eligible.first()).key;
}

int playableCount(const QList<WallpaperItem> &items) {
    int n = 0;
    for (const WallpaperItem &i : items) if (i.canApply()) ++n;
    return n;
}

qint64 nextSwitchAtMs(qint64 nowMs, int intervalMinutes) {
    return nowMs + static_cast<qint64>(qBound(1, intervalMinutes, 1440)) * 60LL * 1000LL;
}

} // namespace lw

