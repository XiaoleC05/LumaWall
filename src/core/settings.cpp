#include "settings.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QCoreApplication>

namespace lw {

QString defaultDataDir() {
    QString base = qEnvironmentVariable("LOCALAPPDATA");
    if (base.isEmpty()) base = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    return QDir(base).filePath(QStringLiteral("LumaWall"));
}

AppStore::AppStore(QString dataDir) : m_dataDir(QDir::cleanPath(dataDir)) {}
QString AppStore::settingsPath() const { return QDir(m_dataDir).filePath(QStringLiteral("settings.json")); }
QString AppStore::libraryPath() const { return QDir(m_dataDir).filePath(QStringLiteral("library.json")); }
QString AppStore::scanReportPath() const { return QDir(m_dataDir).filePath(QStringLiteral("security-report.json")); }
QString AppStore::logDir() const { return QDir(m_dataDir).filePath(QStringLiteral("logs")); }

bool AppStore::ensureDataDir(QString *error) const {
    if (QDir().mkpath(m_dataDir) && QDir().mkpath(logDir())) return true;
    if (error) *error = QStringLiteral("无法创建数据目录：%1").arg(m_dataDir);
    return false;
}

static bool writeJson(const QString &path, const QJsonObject &obj, QString *error) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error) *error = QStringLiteral("无法写入 %1：%2").arg(path, file.errorString());
        return false;
    }
    file.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        if (error) *error = QStringLiteral("保存 %1 失败：%2").arg(path, file.errorString());
        return false;
    }
    return true;
}

LoadResult AppStore::load() const {
    LoadResult out;
    QFile sf(settingsPath());
    if (sf.open(QIODevice::ReadOnly)) {
        const QJsonDocument doc = QJsonDocument::fromJson(sf.readAll());
        if (doc.isObject()) {
            const QJsonObject o = doc.object();
            out.settings.intervalMinutes = qBound(1, o.value(QStringLiteral("intervalMinutes")).toInt(30), 1440);
            out.settings.autoRotate = o.value(QStringLiteral("autoRotate")).toBool(true);
            out.settings.shuffle = o.value(QStringLiteral("shuffle")).toBool(true);
            out.settings.pauseOnFullscreen = o.value(QStringLiteral("pauseOnFullscreen")).toBool(true);
            out.settings.playbackEnabled = o.value(QStringLiteral("playbackEnabled")).toBool(true);
            out.settings.closeToTray = o.value(QStringLiteral("closeToTray")).toBool(true);
            out.settings.activeKey = o.value(QStringLiteral("activeKey")).toString();
            out.settings.targetFps = qBound(10, o.value(QStringLiteral("targetFps")).toInt(30), 60);
        } else {
            out.warnings << QStringLiteral("设置文件损坏，已使用默认值");
        }
    } else if (sf.exists()) {
        out.warnings << QStringLiteral("无法读取设置文件：%1").arg(sf.errorString());
    }
    QFile lf(libraryPath());
    if (lf.open(QIODevice::ReadOnly)) {
        const QJsonDocument doc = QJsonDocument::fromJson(lf.readAll());
        const QJsonArray arr = doc.isObject() ? doc.object().value(QStringLiteral("items")).toArray() : QJsonArray();
        for (const QJsonValue &v : arr) {
            if (!v.isObject()) continue;
            WallpaperItem item = WallpaperItem::fromJson(v.toObject());
            if (!item.key.isEmpty()) out.library.append(item);
        }
    } else if (lf.exists()) {
        out.warnings << QStringLiteral("无法读取壁纸库：%1").arg(lf.errorString());
    }
    return out;
}

bool AppStore::saveSettings(const AppSettings &s, QString *error) const {
    if (!ensureDataDir(error)) return false;
    const QJsonObject o{
        {QStringLiteral("intervalMinutes"), s.intervalMinutes},
        {QStringLiteral("autoRotate"), s.autoRotate},
        {QStringLiteral("shuffle"), s.shuffle},
        {QStringLiteral("pauseOnFullscreen"), s.pauseOnFullscreen},
        {QStringLiteral("playbackEnabled"), s.playbackEnabled},
        {QStringLiteral("closeToTray"), s.closeToTray},
        {QStringLiteral("activeKey"), s.activeKey},
        {QStringLiteral("targetFps"), s.targetFps},
    };
    return writeJson(settingsPath(), o, error);
}

bool AppStore::saveLibrary(const QList<WallpaperItem> &items, QString *error) const {
    if (!ensureDataDir(error)) return false;
    QJsonArray arr;
    for (const WallpaperItem &i : items) arr.append(i.toJson());
    const QJsonObject o{{QStringLiteral("version"), 1}, {QStringLiteral("items"), arr}};
    return writeJson(libraryPath(), o, error);
}

bool AppStore::saveScanReport(const QList<WallpaperItem> &items, QString *error) const {
    if (!ensureDataDir(error)) return false;
    QJsonArray arr;
    for (const WallpaperItem &i : items) {
        arr.append(QJsonObject{
            {QStringLiteral("key"), i.key},
            {QStringLiteral("title"), i.title},
            {QStringLiteral("kind"), kindKey(i.kind)},
            {QStringLiteral("source"), i.source},
            {QStringLiteral("workshopId"), i.workshopId},
            {QStringLiteral("sizeBytes"), static_cast<double>(i.sizeBytes)},
            {QStringLiteral("report"), i.report.toJson()},
        });
    }
    const QJsonObject o{
        {QStringLiteral("generatedAt"), QDateTime::currentDateTime().toString(Qt::ISODate)},
        {QStringLiteral("disclaimer"), QStringLiteral("静态规则 + 可选 Windows Defender 本地扫描不能证明壁纸绝对安全；程序类壁纸一律阻止执行。")},
        {QStringLiteral("items"), arr},
    };
    return writeJson(scanReportPath(), o, error);
}

} // namespace lw
