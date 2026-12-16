#pragma once

#include "models.h"

#include <QList>
#include <QString>

namespace lw {

// Returns the next eligible key, or an empty string when no other wallpaper can be played.
QString pickNextPlayable(const QList<WallpaperItem> &items, const QString &activeKey,
                         bool shuffle, quint32 seed);
int playableCount(const QList<WallpaperItem> &items);
qint64 nextSwitchAtMs(qint64 nowMs, int intervalMinutes);

} // namespace lw

