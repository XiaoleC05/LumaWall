#include "models.h"

#include <QJsonArray>
#include <QJsonValue>
#include <QLocale>

namespace lw {

QJsonObject Finding_toJson(const Finding &f) {
    return QJsonObject{{QStringLiteral("severity"), f.severity},
                       {QStringLiteral("title"), f.title},
                       {QStringLiteral("detail"), f.detail},
                       {QStringLiteral("file"), f.file}};
}
static Finding findingFromJson(const QJsonObject &o) {
    Finding f;
    f.severity = o.value(QStringLiteral("severity")).toString(QStringLiteral("info"));
    f.title = o.value(QStringLiteral("title")).toString();
    f.detail = o.value(QStringLiteral("detail")).toString();
    f.file = o.value(QStringLiteral("file")).toString();
    return f;
}

QJsonObject ScanReport::toJson() const {
    QJsonArray fs;
    for (const Finding &f : findings) fs.append(Finding_toJson(f));
    QJsonArray flagged;
    for (const QString &s : flaggedFiles) flagged.append(s);
    return QJsonObject{
        {QStringLiteral("level"), scanLevelKey(level)},
        {QStringLiteral("score"), score},
        {QStringLiteral("findings"), fs},
        {QStringLiteral("filesScanned"), filesScanned},
        {QStringLiteral("bytesScanned"), static_cast<double>(bytesScanned)},
        {QStringLiteral("scannedAt"), scannedAt.isValid() ? scannedAt.toString(Qt::ISODate) : QString()},
        {QStringLiteral("defender"), defenderStateKey(defender)},
        {QStringLiteral("defenderMessage"), defenderMessage},
        {QStringLiteral("flaggedFiles"), flagged},
    };
}

ScanReport ScanReport::fromJson(const QJsonObject &o) {
    ScanReport r;
    r.level = scanLevelFromKey(o.value(QStringLiteral("level")).toString());
    r.score = o.value(QStringLiteral("score")).toInt();
    for (const QJsonValue &v : o.value(QStringLiteral("findings")).toArray()) {
        if (v.isObject()) r.findings.append(findingFromJson(v.toObject()));
    }
    r.filesScanned = o.value(QStringLiteral("filesScanned")).toInt();
    r.bytesScanned = static_cast<qint64>(o.value(QStringLiteral("bytesScanned")).toDouble());
    const QString at = o.value(QStringLiteral("scannedAt")).toString();
    if (!at.isEmpty()) r.scannedAt = QDateTime::fromString(at, Qt::ISODate);
    r.defender = defenderStateFromKey(o.value(QStringLiteral("defender")).toString());
    r.defenderMessage = o.value(QStringLiteral("defenderMessage")).toString();
    for (const QJsonValue &v : o.value(QStringLiteral("flaggedFiles")).toArray())
        r.flaggedFiles.append(v.toString());
    return r;
}

QString kindKey(WallpaperKind kind) {
    switch (kind) {
    case WallpaperKind::Image: return QStringLiteral("image");
    case WallpaperKind::Gif: return QStringLiteral("gif");
    case WallpaperKind::Video: return QStringLiteral("video");
    case WallpaperKind::Scene: return QStringLiteral("scene");
    case WallpaperKind::Web: return QStringLiteral("web");
    case WallpaperKind::Application: return QStringLiteral("application");
    default: return QStringLiteral("unsupported");
    }
}

WallpaperKind kindFromKey(const QString &key) {
    const QString k = key.trimmed().toLower();
    if (k == QLatin1String("image")) return WallpaperKind::Image;
    if (k == QLatin1String("gif")) return WallpaperKind::Gif;
    if (k == QLatin1String("video")) return WallpaperKind::Video;
    if (k == QLatin1String("scene")) return WallpaperKind::Scene;
    if (k == QLatin1String("web")) return WallpaperKind::Web;
    if (k == QLatin1String("application")) return WallpaperKind::Application;
    return WallpaperKind::Unsupported;
}

QString kindLabel(WallpaperKind kind) {
    switch (kind) {
    case WallpaperKind::Image: return QStringLiteral("静态图片");
    case WallpaperKind::Gif: return QStringLiteral("GIF 动图");
    case WallpaperKind::Video: return QStringLiteral("视频");
    case WallpaperKind::Scene: return QStringLiteral("动态场景");
    case WallpaperKind::Web: return QStringLiteral("网页壁纸");
    case WallpaperKind::Application: return QStringLiteral("可执行程序");
    default: return QStringLiteral("未知类型");
    }
}

QString kindShortLabel(WallpaperKind kind) {
    switch (kind) {
    case WallpaperKind::Image: return QStringLiteral("图片");
    case WallpaperKind::Gif: return QStringLiteral("GIF");
    case WallpaperKind::Video: return QStringLiteral("视频");
    case WallpaperKind::Scene: return QStringLiteral("场景");
    case WallpaperKind::Web: return QStringLiteral("网页");
    case WallpaperKind::Application: return QStringLiteral("程序");
    default: return QStringLiteral("其他");
    }
}

bool isPlayableKind(WallpaperKind kind) {
    return kind == WallpaperKind::Image || kind == WallpaperKind::Gif ||
           kind == WallpaperKind::Video || kind == WallpaperKind::Scene ||
           kind == WallpaperKind::Web;
}

QString WallpaperItem::typeLabel() const { return kindLabel(kind); }
QString WallpaperItem::sourceLabel() const {
    return source == QLatin1String("steam") ? QStringLiteral("Steam 创意工坊") : QStringLiteral("本地添加");
}
bool WallpaperItem::isPlayableKind() const { return lw::isPlayableKind(kind); }
bool WallpaperItem::canApply() const {
    return isPlayableKind() && report.level != ScanLevel::Blocked &&
           report.level != ScanLevel::Unscanned && !targetPath.isEmpty();
}

QJsonObject WallpaperItem::toJson() const {
    return QJsonObject{
        {QStringLiteral("key"), key},
        {QStringLiteral("title"), title},
        {QStringLiteral("kind"), kindKey(kind)},
        {QStringLiteral("source"), source},
        {QStringLiteral("workshopId"), workshopId},
        {QStringLiteral("targetPath"), targetPath},
        {QStringLiteral("previewPath"), previewPath},
        {QStringLiteral("scanRoot"), scanRoot},
        {QStringLiteral("extraScanRoots"), QJsonArray::fromStringList(extraScanRoots)},
        {QStringLiteral("sizeBytes"), static_cast<double>(sizeBytes)},
        {QStringLiteral("fileCount"), fileCount},
        {QStringLiteral("report"), report.toJson()},
    };
}

WallpaperItem WallpaperItem::fromJson(const QJsonObject &o) {
    WallpaperItem i;
    i.key = o.value(QStringLiteral("key")).toString();
    i.title = o.value(QStringLiteral("title")).toString();
    i.kind = kindFromKey(o.value(QStringLiteral("kind")).toString());
    i.source = o.value(QStringLiteral("source")).toString();
    i.workshopId = o.value(QStringLiteral("workshopId")).toString();
    i.targetPath = o.value(QStringLiteral("targetPath")).toString();
    i.previewPath = o.value(QStringLiteral("previewPath")).toString();
    i.scanRoot = o.value(QStringLiteral("scanRoot")).toString();
    for (const QJsonValue &v : o.value(QStringLiteral("extraScanRoots")).toArray())
        if (v.isString()) i.extraScanRoots << v.toString();
    i.sizeBytes = static_cast<qint64>(o.value(QStringLiteral("sizeBytes")).toDouble());
    i.fileCount = o.value(QStringLiteral("fileCount")).toInt();
    i.report = ScanReport::fromJson(o.value(QStringLiteral("report")).toObject());
    return i;
}

QString scanLevelKey(ScanLevel level) {
    switch (level) {
    case ScanLevel::Safe: return QStringLiteral("safe");
    case ScanLevel::Caution: return QStringLiteral("caution");
    case ScanLevel::Blocked: return QStringLiteral("blocked");
    default: return QStringLiteral("unscanned");
    }
}
ScanLevel scanLevelFromKey(const QString &key) {
    if (key == QLatin1String("safe")) return ScanLevel::Safe;
    if (key == QLatin1String("caution")) return ScanLevel::Caution;
    if (key == QLatin1String("blocked")) return ScanLevel::Blocked;
    return ScanLevel::Unscanned;
}
QString scanLevelLabel(ScanLevel level) {
    switch (level) {
    case ScanLevel::Safe: return QStringLiteral("未发现风险");
    case ScanLevel::Caution: return QStringLiteral("需要留意");
    case ScanLevel::Blocked: return QStringLiteral("已阻止");
    default: return QStringLiteral("待检查");
    }
}

QString defenderStateKey(DefenderState state) {
    switch (state) {
    case DefenderState::Clean: return QStringLiteral("clean");
    case DefenderState::Threat: return QStringLiteral("threat");
    case DefenderState::Unavailable: return QStringLiteral("unavailable");
    case DefenderState::Error: return QStringLiteral("error");
    default: return QStringLiteral("not_scanned");
    }
}
DefenderState defenderStateFromKey(const QString &key) {
    if (key == QLatin1String("clean")) return DefenderState::Clean;
    if (key == QLatin1String("threat")) return DefenderState::Threat;
    if (key == QLatin1String("unavailable")) return DefenderState::Unavailable;
    if (key == QLatin1String("error")) return DefenderState::Error;
    return DefenderState::NotScanned;
}
QString defenderStateLabel(DefenderState state) {
    switch (state) {
    case DefenderState::Clean: return QStringLiteral("Defender 未发现威胁");
    case DefenderState::Threat: return QStringLiteral("Defender 检出威胁");
    case DefenderState::Unavailable: return QStringLiteral("Defender 不可用");
    case DefenderState::Error: return QStringLiteral("Defender 扫描失败");
    default: return QStringLiteral("尚未用 Defender 复核");
    }
}

QString formatBytes(qint64 bytes) {
    if (bytes < 1024) return QStringLiteral("%1 B").arg(bytes);
    const double kb = bytes / 1024.0;
    if (kb < 1024.0) return QStringLiteral("%1 KB").arg(kb, 0, 'f', 0);
    const double mb = kb / 1024.0;
    if (mb < 1024.0) return QStringLiteral("%1 MB").arg(mb, 0, 'f', mb >= 100 ? 0 : 1);
    return QStringLiteral("%1 GB").arg(mb / 1024.0, 0, 'f', 2);
}

QString formatDateTime(const QDateTime &dt) {
    if (!dt.isValid()) return QString();
    return QLocale(QLocale::Chinese, QLocale::China).toString(dt.toLocalTime(), QStringLiteral("M月d日 HH:mm"));
}

} // namespace lw
