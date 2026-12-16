#pragma once

#include "models.h"

#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

namespace lw {

struct ImportResult {
    QList<WallpaperItem> items;
    QStringList libraries;
    QStringList workshopRoots;
    int skipped = 0;
    int filteredOut = 0;             // installed-list entries that are not shown for the current user
    bool installedFilterApplied = false;
    QStringList warnings;
};

// Reads Wallpaper Engine's per-user cache (bin/workshopcache.json) and collects
// workshop ids whose status is "installed". Returns false when the file is unusable.
bool readInstalledWorkshopCache(const QString &cachePath, QSet<QString> *ids, QString *error = nullptr);
QStringList findSteamLibraries();
QStringList findWorkshopRoots(const QStringList &libraries = QStringList());
// installedFilter, when non-null, restricts the import to those workshop ids.
ImportResult importSteamWorkshop(const QStringList &workshopRootOverride = QStringList(),
                                 const QSet<QString> *installedFilter = nullptr);
ImportResult importLocalPaths(const QStringList &paths, QStringList *errors = nullptr);

WallpaperItem buildWallpaperFromProjectDir(const QString &dir, const QString &source,
                                            const QString &workshopId, bool *ok = nullptr);
WallpaperKind inferKindFromFile(const QString &path);

} // namespace lw
