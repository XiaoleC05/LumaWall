#pragma once

#include "core/models.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

namespace lw {

// Some Scene Text layers combine fixed-size effect textures with date scripts. Their authored
// box is only a placeholder; frame-tools v2.1.1 wraps the runtime date inside that box even when
// limitwidth is false. Widen those local boxes in a copied scene JSON, never in the source files.
// Returns false only when the JSON cannot be parsed; patchedLayers is empty when nothing needed changing.
bool patchSceneTextWrapping(const QByteArray &sceneJson, QByteArray *patchedJson,
                            QStringList *patchedLayers = nullptr, QString *error = nullptr);

// Prepare a cached compatibility copy of a Scene package/folder for worker playback.
// Returns an empty string when the original path is already fine (or unsupported); source files
// are never modified. cacheRoot normally lives under the LumaWall data directory.
QString prepareSceneCompatibility(const WallpaperItem &item, const QString &cacheRoot,
                                  QString *error = nullptr);

} // namespace lw
