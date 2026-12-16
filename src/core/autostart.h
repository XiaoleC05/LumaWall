#pragma once

#include <QString>

namespace lw {

// Command stored in HKCU Run: "<exe>" --autostart. Empty when the path is unusable.
QString autoStartCommand(const QString &exePath);
bool autoStartEnabled(const QString &valueName = QStringLiteral("LumaWall"));
bool setAutoStartEnabled(bool enabled, const QString &exePath, QString *error = nullptr,
                         const QString &valueName = QStringLiteral("LumaWall"));

} // namespace lw