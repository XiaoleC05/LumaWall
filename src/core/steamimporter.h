#pragma once

#include "models.h"

#include <QList>
#include <QString>
#include <QStringList>

namespace lw {

struct ImportResult {
    QList<WallpaperItem> items;
    QStringList libraries;
    QStringList workshopRoots;
    int skipped = 0;
    QStringList warnings;
};

QStringList findSteamLibraries();
QStringList findWorkshopRoots(const QStringList &libraries = QStringList());
ImportResult importSteamWorkshop(const QStringList &workshopRootOverride = QStringList());
ImportResult importLocalPaths(const QStringList &paths, QStringList *errors = nullptr);

WallpaperItem buildWallpaperFromProjectDir(const QString &dir, const QString &source,
                                            const QString &workshopId, bool *ok = nullptr);
WallpaperKind inferKindFromFile(const QString &path);

} // namespace lw

