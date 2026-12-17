#include "core/workerarguments.h"

namespace lw {

QStringList buildWorkerArguments(const WallpaperItem &item, int fps,
                                 const QString &readyEventName) {
    QStringList args;
    args << QStringLiteral("run-wallpaper") << item.targetPath
         << QStringLiteral("--no-pause") << QStringLiteral("--no-tray")
         << QStringLiteral("--mute") << QStringLiteral("--fps") << QString::number(qBound(10, fps, 60))
         << QStringLiteral("--volume") << QStringLiteral("0");
    if (!readyEventName.isEmpty()) {
        args << QStringLiteral("--ready-event") << readyEventName;
    }
    return args;
}

} // namespace lw
