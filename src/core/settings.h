#pragma once

#include "models.h"

#include <QList>
#include <QString>

namespace lw {

struct AppSettings {
    int intervalMinutes = 30;
    bool autoRotate = true;
    bool shuffle = true;
    bool pauseOnFullscreen = true;
    bool playbackEnabled = true;
    bool closeToTray = true;
    QString activeKey;
    int targetFps = 30;
};

struct LoadResult {
    AppSettings settings;
    QList<WallpaperItem> library;
    QStringList warnings;
};

class AppStore {
public:
    explicit AppStore(QString dataDir);

    QString dataDir() const { return m_dataDir; }
    QString settingsPath() const;
    QString libraryPath() const;
    QString scanReportPath() const;
    QString logDir() const;

    bool ensureDataDir(QString *error = nullptr) const;
    LoadResult load() const;
    bool saveSettings(const AppSettings &settings, QString *error = nullptr) const;
    bool saveLibrary(const QList<WallpaperItem> &items, QString *error = nullptr) const;
    bool saveScanReport(const QList<WallpaperItem> &items, QString *error = nullptr) const;

private:
    QString m_dataDir;
};

QString defaultDataDir();

} // namespace lw
