#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

namespace lw {

enum class WallpaperKind {
    Image, Gif, Video, Scene, Web, Application, Unsupported
};

enum class ScanLevel { Unscanned = 0, Safe = 1, Caution = 2, Blocked = 3 };
enum class DefenderState { NotScanned, Clean, Threat, Unavailable, Error };

struct Finding {
    QString severity; // info | warn | danger
    QString title;
    QString detail;
    QString file; // relative path or empty
};

struct ScanReport {
    ScanLevel level = ScanLevel::Unscanned;
    int score = 0;
    QList<Finding> findings;
    int filesScanned = 0;
    qint64 bytesScanned = 0;
    QDateTime scannedAt;
    DefenderState defender = DefenderState::NotScanned;
    QString defenderMessage;
    QStringList flaggedFiles;

    QJsonObject toJson() const;
    static ScanReport fromJson(const QJsonObject &obj);
};

struct WallpaperItem {
    QString key;
    QString title;
    WallpaperKind kind = WallpaperKind::Unsupported;
    QString source; // steam | local
    QString workshopId;
    QString targetPath; // passed to playback worker
    QString previewPath;
    QString scanRoot; // directory or single file to inspect
    QStringList extraScanRoots; // e.g. base wallpaper referenced by a workshop preset
    qint64 sizeBytes = 0;
    int fileCount = 0;
    ScanReport report;

    QString typeLabel() const;
    QString sourceLabel() const;
    bool isPlayableKind() const;
    bool canApply() const;
    bool hasPreview() const { return !previewPath.isEmpty(); }

    QJsonObject toJson() const;
    static WallpaperItem fromJson(const QJsonObject &obj);
};

QString kindKey(WallpaperKind kind);
WallpaperKind kindFromKey(const QString &key);
QString kindLabel(WallpaperKind kind);
QString kindShortLabel(WallpaperKind kind);
bool isPlayableKind(WallpaperKind kind);

QString scanLevelKey(ScanLevel level);
ScanLevel scanLevelFromKey(const QString &key);
QString scanLevelLabel(ScanLevel level);

QString defenderStateKey(DefenderState state);
DefenderState defenderStateFromKey(const QString &key);
QString defenderStateLabel(DefenderState state);

QString formatBytes(qint64 bytes);
QString formatDateTime(const QDateTime &dt);

} // namespace lw
