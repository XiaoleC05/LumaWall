#pragma once

#include "core/models.h"

#include <QString>
#include <QStringList>

namespace lw {

// Build the hidden frame-tools worker command line. A non-empty ready event opts into
// upstream's hide-until-ready handshake so a wallpaper is revealed only after its first frame.
QStringList buildWorkerArguments(const WallpaperItem &item, int fps = 30,
                                 const QString &readyEventName = QString());

} // namespace lw
