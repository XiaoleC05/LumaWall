#include "steamimporter.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QRegularExpression>
#include <QSettings>
#include <QSet>

namespace lw {
namespace {

const QSet<QString> &imageExts() {
    static const QSet<QString> s{QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"),
                                  QStringLiteral("bmp"), QStringLiteral("webp"), QStringLiteral("jfif")};
    return s;
}
const QSet<QString> &videoExts() {
    static const QSet<QString> s{QStringLiteral("mp4"), QStringLiteral("webm"), QStringLiteral("mkv"),
                                  QStringLiteral("mov"), QStringLiteral("avi"), QStringLiteral("m4v"),
                                  QStringLiteral("wmv"), QStringLiteral("flv"), QStringLiteral("mpg"),
                                  QStringLiteral("mpeg"), QStringLiteral("ts"), QStringLiteral("m2ts"),
                                  QStringLiteral("3gp")};
    return s;
}

QString extOf(const QString &path) { return QFileInfo(path).suffix().toLower(); }

QString cleanTitle(QString raw, const QString &fallback) {
    raw.replace(QChar(0xFEFF), QString());
    raw.remove(QRegularExpression(QStringLiteral("[\\x00-\\x08\\x0B\\x0C\\x0E-\\x1F]")));
    raw = raw.simplified();
    if (raw.isEmpty()) raw = fallback;
    if (raw.size() > 160) raw = raw.left(159) + QStringLiteral("…");
    return raw;
}

QString safeJoin(const QString &root, const QString &relative) {
    QString rel = relative.trimmed();
    if (rel.isEmpty()) return QString();
    rel.replace('\\', '/');
    if (rel.startsWith('/') || rel.startsWith(QStringLiteral("//")) ||
        QRegularExpression(QStringLiteral("^[A-Za-z]:")).match(rel).hasMatch())
        return QString();
    const QString clean = QDir::cleanPath(rel);
    if (clean == QLatin1String(".") || clean == QLatin1String("..") ||
        clean.startsWith(QStringLiteral("../")) || clean.contains(QStringLiteral("/../")) || clean.endsWith(QStringLiteral("/..")))
        return QString();
    return QDir(root).filePath(clean);
}

struct ProjectInfo {
    QString title;
    QString type;
    QString file;
    QString preview;
    QString presetBase;
    bool presetObject = false;
    bool jsonParsed = false;
};

ProjectInfo readProjectInfo(const QString &dir) {
    ProjectInfo info;
    QFile f(QDir(dir).filePath(QStringLiteral("project.json")));
    if (!f.open(QIODevice::ReadOnly)) return info;
    QByteArray raw = f.read(4 * 1024 * 1024);
    if (raw.startsWith("\xEF\xBB\xBF")) raw.remove(0, 3);
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (doc.isObject()) {
        const QJsonObject o = doc.object();
        auto text = [&o](const char *k) {
            const QJsonValue v = o.value(QLatin1String(k));
            if (v.isString()) return v.toString();
            if (v.isDouble()) return QString::number(v.toInteger());
            return QString();
        };
        info.title = text("title");
        info.type = text("type");
        info.file = text("file");
        info.preview = text("preview");
        info.presetBase = text("dependency");
        const QJsonValue presetVal = o.value(QStringLiteral("preset"));
        if (presetVal.isObject()) info.presetObject = true;
        if (info.presetBase.isEmpty() && presetVal.isString()) info.presetBase = presetVal.toString();
        info.jsonParsed = true;
        return info;
    }
    // Lenient fallback for old workshop entries with comments/trailing commas.
    const QString text = QString::fromUtf8(raw);
    auto pick = [&text](const QString &key) {
        const QRegularExpression re(QStringLiteral("\"%1\"\\s*:\\s*\"((?:[^\"\\\\]|\\\\.)*)\"").arg(key),
                                    QRegularExpression::CaseInsensitiveOption);
        const auto m = re.match(text);
        return m.hasMatch() ? m.captured(1) : QString();
    };
    info.title = pick(QStringLiteral("title"));
    info.type = pick(QStringLiteral("type"));
    info.file = pick(QStringLiteral("file"));
    info.preview = pick(QStringLiteral("preview"));
    info.presetBase = pick(QStringLiteral("dependency"));
    info.presetObject = info.presetBase.isEmpty() && text.contains(QStringLiteral("\"preset\"")) && text.contains(QLatin1Char('{'));
    info.jsonParsed = !info.title.isEmpty() || !info.type.isEmpty() || !info.file.isEmpty();
    return info;
}

QString findPreview(const QString &dir, const QString &explicitRel) {
    const QString explicitPath = safeJoin(dir, explicitRel);
    if (!explicitPath.isEmpty() && QFileInfo(explicitPath).isFile()) return QFileInfo(explicitPath).absoluteFilePath();
    const QDir d(dir);
    const QStringList names{QStringLiteral("preview.jpg"), QStringLiteral("preview.jpeg"), QStringLiteral("preview.png"),
                             QStringLiteral("preview.gif"), QStringLiteral("preview.webp")};
    for (const QString &n : names) {
        const QFileInfo fi(d.filePath(n));
        if (fi.isFile()) return fi.absoluteFilePath();
    }
    const QFileInfoList entries = d.entryInfoList(QDir::Files | QDir::NoDotAndDotDot);
    for (const QFileInfo &fi : entries) {
        if (fi.fileName().startsWith(QStringLiteral("preview."), Qt::CaseInsensitive))
            return fi.absoluteFilePath();
    }
    return QString();
}

bool looksLikePreviewName(const QString &name) {
    return name.startsWith(QStringLiteral("preview."), Qt::CaseInsensitive) ||
           name.compare(QStringLiteral("project.json"), Qt::CaseInsensitive) == 0;
}

QString inferEntryFromDir(const QString &dir) {
    const QFileInfoList files = QDir(dir).entryInfoList(QDir::Files | QDir::NoDotAndDotDot);
    QStringList names;
    for (const QFileInfo &fi : files) names << fi.fileName();
    auto has = [&names](const QString &name) {
        for (const QString &n : names) if (n.compare(name, Qt::CaseInsensitive) == 0) return true;
        return false;
    };
    for (const QString &n : {QStringLiteral("scene.pkg"), QStringLiteral("scene.json"), QStringLiteral("index.html"), QStringLiteral("index.htm")})
        if (has(n)) return n;
    // Prefer non-preview candidate files; order: video, executable, gif, image, other.
    auto pickByExt = [&](auto pred) -> QString {
        for (const QFileInfo &fi : files) {
            if (looksLikePreviewName(fi.fileName())) continue;
            if (pred(fi.suffix().toLower())) return fi.fileName();
        }
        return QString();
    };
    QString p = pickByExt([&](const QString &e) { return videoExts().contains(e); });
    if (!p.isEmpty()) return p;
    p = pickByExt([&](const QString &e) { return e == QLatin1String("exe"); });
    if (!p.isEmpty()) return p;
    p = pickByExt([&](const QString &e) { return e == QLatin1String("gif"); });
    if (!p.isEmpty()) return p;
    p = pickByExt([&](const QString &e) { return imageExts().contains(e); });
    if (!p.isEmpty()) return p;
    return QString();
}

WallpaperKind kindFromTypeAndFile(const QString &rawType, const QString &entry, const QString &dir) {
    const QString t = rawType.trimmed().toLower();
    if (t == QLatin1String("scene")) return WallpaperKind::Scene;
    if (t == QLatin1String("video")) return WallpaperKind::Video;
    if (t == QLatin1String("web")) return WallpaperKind::Web;
    if (t == QLatin1String("application")) return WallpaperKind::Application;
    if (t == QLatin1String("live2d")) return WallpaperKind::Unsupported;
    if (t == QLatin1String("preset") || t == QLatin1String("dependency")) return WallpaperKind::Unsupported;
    if (!t.isEmpty()) return WallpaperKind::Unsupported;
    QString entryFile = entry;
    if (entryFile.isEmpty() && !dir.isEmpty()) entryFile = inferEntryFromDir(dir);
    if (entryFile.isEmpty()) return WallpaperKind::Unsupported;
    const QString ext = extOf(entryFile);
    if (ext == QLatin1String("pkg")) return WallpaperKind::Scene;
    if (ext == QLatin1String("json")) {
        // scene.json is a scene; model3.json / other json are not supported here.
        if (QFileInfo(entryFile).fileName().compare(QStringLiteral("scene.json"), Qt::CaseInsensitive) == 0 || entry.isEmpty())
            return WallpaperKind::Scene;
        return WallpaperKind::Unsupported;
    }
    return inferKindFromFile(entryFile);
}

void collectStats(const QString &root, int &files, qint64 &bytes) {
    files = 0;
    bytes = 0;
    const QFileInfo fi(root);
    if (fi.isFile()) {
        files = 1;
        bytes = fi.size();
        return;
    }
    QDirIterator it(root, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        const QFileInfo entry = it.fileInfo();
        if (entry.isSymLink()) continue;
        ++files;
        bytes += entry.size();
    }
}

QString localKey(const QString &absolutePath) {
    const QByteArray digest = QCryptographicHash::hash(absolutePath.toUtf8(), QCryptographicHash::Sha1).toHex();
    return QStringLiteral("local:") + QString::fromLatin1(digest.left(12));
}

QString unescapeVdf(const QString &in) {
    QString out = in;
    out.replace(QStringLiteral("\\\\"), QStringLiteral("\\"));
    out.replace(QStringLiteral("\\/"), QStringLiteral("/"));
    return out;
}

} // namespace

WallpaperKind inferKindFromFile(const QString &path) {
    const QString ext = extOf(path);
    if (ext == QLatin1String("gif")) return WallpaperKind::Gif;
    if (imageExts().contains(ext)) return WallpaperKind::Image;
    if (videoExts().contains(ext)) return WallpaperKind::Video;
    if (ext == QLatin1String("html") || ext == QLatin1String("htm")) return WallpaperKind::Web;
    if (ext == QLatin1String("pkg")) return WallpaperKind::Scene;
    if (ext == QLatin1String("exe")) return WallpaperKind::Application;
    return WallpaperKind::Unsupported;
}

WallpaperItem buildWallpaperFromProjectDir(const QString &dirIn, const QString &source,
                                            const QString &workshopId, bool *ok) {
    WallpaperItem item;
    if (ok) *ok = false;
    const QFileInfo dfi(dirIn);
    const QString dir = dfi.canonicalFilePath().isEmpty() ? dfi.absoluteFilePath() : dfi.canonicalFilePath();
    if (!dfi.isDir()) return item;
    const ProjectInfo info = readProjectInfo(dir);
    const QString fallbackTitle = workshopId.isEmpty() ? dfi.fileName() : workshopId;
    item.title = cleanTitle(info.title, fallbackTitle);
    item.source = source;
    item.workshopId = workshopId;
    item.key = source == QLatin1String("steam") ? QStringLiteral("steam:") + workshopId
                                                  : QStringLiteral("local:") + QString::fromLatin1(
                                                        QCryptographicHash::hash(dir.toUtf8(), QCryptographicHash::Sha1).toHex().left(12));
    const QString resolvedFile = safeJoin(dir, info.file);
    const QString entryForKind = resolvedFile.isEmpty() ? info.file : resolvedFile;
    item.kind = kindFromTypeAndFile(info.type, entryForKind, dir);
    item.targetPath = dir;
    item.scanRoot = dir;
    item.previewPath = findPreview(dir, info.preview);
    collectStats(dir, item.fileCount, item.sizeBytes);
    if (!info.presetBase.isEmpty() || info.presetObject) {
        // A workshop preset stores only overrides; the playback worker resolves and applies
        // the base wallpaper. Classify and scan the base too so a blocked dependency cannot slip through.
        item.kind = WallpaperKind::Unsupported;
        const QString base = info.presetBase.trimmed();
        if (QRegularExpression(QStringLiteral("^[0-9]{3,20}$")).match(base).hasMatch() && base != workshopId) {
            const QString baseDir = QDir::cleanPath(QDir(dir).filePath(QStringLiteral("../") + base));
            if (QFileInfo(baseDir).isDir() && QFileInfo::exists(QDir(baseDir).filePath(QStringLiteral("project.json")))) {
                bool baseOk = false;
                WallpaperItem baseItem = buildWallpaperFromProjectDir(baseDir, source, base, &baseOk);
                if (baseOk) {
                    item.kind = baseItem.kind;
                    item.scanRoot = baseDir;
                    item.extraScanRoots << dir;
                    if (item.previewPath.isEmpty()) item.previewPath = baseItem.previewPath;
                }
            }
        }
    }
    if (ok) *ok = true;
    return item;
}

ImportResult importLocalPaths(const QStringList &paths, QStringList *errors) {
    ImportResult out;
    for (const QString &raw : paths) {
        const QFileInfo fi(raw);
        if (!fi.exists()) {
            out.skipped++;
            if (errors) *errors << QStringLiteral("路径不存在：%1").arg(raw);
            continue;
        }
        if (fi.isDir()) {
            bool ok = false;
            WallpaperItem item;
            if (QFileInfo::exists(QDir(fi.absoluteFilePath()).filePath(QStringLiteral("project.json")))) {
                item = buildWallpaperFromProjectDir(fi.absoluteFilePath(), QStringLiteral("local"), QString(), &ok);
            } else {
                const QString absDir = fi.canonicalFilePath().isEmpty() ? fi.absoluteFilePath() : fi.canonicalFilePath();
                const QString entry = inferEntryFromDir(absDir);
                if (!entry.isEmpty()) {
                    item.key = localKey(absDir);
                    item.kind = kindFromTypeAndFile(QString(), entry, absDir);
                    item.title = cleanTitle(fi.fileName(), QStringLiteral("本地壁纸"));
                    item.source = QStringLiteral("local");
                    item.targetPath = absDir;
                    item.scanRoot = absDir;
                    item.previewPath = findPreview(absDir, QString());
                    collectStats(absDir, item.fileCount, item.sizeBytes);
                    ok = true;
                }
            }
            if (ok) out.items.append(item);
            else {
                out.skipped++;
                if (errors) *errors << QStringLiteral("无法识别该文件夹中的壁纸：%1").arg(fi.fileName());
            }
            continue;
        }
        const QString abs = fi.canonicalFilePath().isEmpty() ? fi.absoluteFilePath() : fi.canonicalFilePath();
        WallpaperItem item;
        item.key = localKey(abs);
        item.kind = inferKindFromFile(abs);
        item.title = cleanTitle(fi.completeBaseName(), QStringLiteral("本地壁纸"));
        item.source = QStringLiteral("local");
        item.targetPath = abs;
        item.scanRoot = abs;
        item.fileCount = 1;
        item.sizeBytes = fi.size();
        if (item.kind == WallpaperKind::Image || item.kind == WallpaperKind::Gif) {
            item.previewPath = abs;
        } else if (item.kind == WallpaperKind::Web) {
            item.previewPath = findPreview(fi.absolutePath(), QString());
        } else {
            for (const QString &pe : {QStringLiteral(".jpg"), QStringLiteral(".jpeg"), QStringLiteral(".png"), QStringLiteral(".gif"), QStringLiteral(".webp")}) {
                const QString p = QDir(fi.absolutePath()).filePath(fi.completeBaseName() + pe);
                if (QFileInfo(p).isFile()) { item.previewPath = QFileInfo(p).absoluteFilePath(); break; }
            }
        }
        out.items.append(item);
    }
    return out;
}

QStringList findSteamLibraries() {
    QStringList roots;
    QString steamPath;
    {
        QSettings reg(QStringLiteral("HKEY_CURRENT_USER\\Software\\Valve\\Steam"), QSettings::NativeFormat);
        steamPath = reg.value(QStringLiteral("SteamPath")).toString();
    }
    if (steamPath.isEmpty()) {
        QSettings reg(QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\WOW6432Node\\Valve\\Steam"), QSettings::NativeFormat);
        steamPath = reg.value(QStringLiteral("InstallPath")).toString();
    }
    auto addRoot = [&roots](QString p) {
        p = QDir::fromNativeSeparators(p.trimmed());
        if (p.isEmpty()) return;
        QDir d(p);
        if (d.dirName().compare(QStringLiteral("steamapps"), Qt::CaseInsensitive) == 0) d.cdUp();
        const QString clean = QDir::cleanPath(d.absolutePath());
        if (!QFileInfo(clean).isDir()) return;
        for (const QString &r : roots) if (r.compare(clean, Qt::CaseInsensitive) == 0) return;
        roots << clean;
    };
    addRoot(steamPath);
    QStringList vdfFiles;
    if (!steamPath.isEmpty()) {
        vdfFiles << QDir(steamPath).filePath(QStringLiteral("steamapps/libraryfolders.vdf"));
        vdfFiles << QDir(steamPath).filePath(QStringLiteral("config/libraryfolders.vdf"));
    }
    const QStringList initial = roots;
    for (const QString &vdf : vdfFiles) {
        QFile f(vdf);
        if (!f.open(QIODevice::ReadOnly)) continue;
        const QString text = QString::fromUtf8(f.read(2 * 1024 * 1024));
        QRegularExpression re1(QStringLiteral("\"path\"\\s+\"((?:[^\"\\\\]|\\\\.)*)\""), QRegularExpression::CaseInsensitiveOption);
        auto it = re1.globalMatch(text);
        while (it.hasNext()) addRoot(unescapeVdf(it.next().captured(1)));
        QRegularExpression re2(QStringLiteral("^\\s*\"\\d+\"\\s+\"((?:[^\"\\\\]|\\\\.)*)\"\\s*$"), QRegularExpression::MultilineOption);
        auto it2 = re2.globalMatch(text);
        while (it2.hasNext()) addRoot(unescapeVdf(it2.next().captured(1)));
    }
    if (roots.isEmpty()) {
        for (const QString &guess : {QStringLiteral("C:/Program Files (x86)/Steam"), QStringLiteral("C:/Program Files/Steam")})
            if (QFileInfo(guess).isDir()) addRoot(guess);
    }
    Q_UNUSED(initial);
    return roots;
}

QStringList findWorkshopRoots(const QStringList &librariesIn) {
    const QStringList libs = librariesIn.isEmpty() ? findSteamLibraries() : librariesIn;
    QStringList out;
    for (const QString &lib : libs) {
        const QString p = QDir(lib).filePath(QStringLiteral("steamapps/workshop/content/431960"));
        if (QFileInfo(p).isDir()) {
            const QString clean = QDir::cleanPath(QFileInfo(p).absoluteFilePath());
            if (!out.contains(clean)) out << clean;
        }
    }
    return out;
}

bool readInstalledWorkshopCache(const QString &cachePath, QSet<QString> *ids, QString *error) {
    if (ids) ids->clear();
    QFile file(cachePath);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("无法读取 %1").arg(cachePath);
        return false;
    }
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.read(16 * 1024 * 1024), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject() ||
        !doc.object().value(QStringLiteral("wallpapers")).isArray()) {
        if (error) *error = QStringLiteral("已安装列表格式无效：%1").arg(cachePath);
        return false;
    }
    QSet<QString> out;
    static const QRegularExpression pathId(QStringLiteral("(?:^|/)431960/([0-9]+)/"));
    for (const QJsonValue &value : doc.object().value(QStringLiteral("wallpapers")).toArray()) {
        if (!value.isObject()) continue;
        const QJsonObject entry = value.toObject();
        if (entry.value(QStringLiteral("status")).toString() != QLatin1String("installed")) continue;
        QString id;
        const QJsonValue rawId = entry.value(QStringLiteral("workshopid"));
        if (rawId.isString()) id = rawId.toString().trimmed();
        else if (rawId.isDouble()) id = QString::number(static_cast<qint64>(rawId.toDouble()));
        if (id.isEmpty()) {
            const QRegularExpressionMatch m = pathId.match(entry.value(QStringLiteral("file")).toString());
            if (m.hasMatch()) id = m.captured(1);
        }
        if (!id.isEmpty() && id != QLatin1String("0")) out.insert(id);
    }
    if (ids) *ids = out;
    return true;
}

static QString findInstalledCache(const QStringList &libraries) {
    for (const QString &library : libraries) {
        const QString path = QDir(library).filePath(QStringLiteral("steamapps/common/wallpaper_engine/bin/workshopcache.json"));
        if (QFileInfo(path).isFile()) return QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    }
    return QString();
}

ImportResult importSteamWorkshop(const QStringList &overrideRoots, const QSet<QString> *installedFilter) {
    ImportResult out;
    out.libraries = findSteamLibraries();
    out.workshopRoots = overrideRoots.isEmpty() ? findWorkshopRoots(out.libraries) : overrideRoots;
    if (out.workshopRoots.isEmpty()) {
        out.warnings << QStringLiteral("没有找到 Wallpaper Engine 创意工坊目录");
        return out;
    }
    QSet<QString> filter;
    bool hasFilter = installedFilter != nullptr;
    if (installedFilter) filter = *installedFilter;
    else if (overrideRoots.isEmpty()) {
        const QString cachePath = findInstalledCache(out.libraries);
        if (cachePath.isEmpty()) {
            out.warnings << QStringLiteral("未找到 Wallpaper Engine 已安装列表，已回退为导入全部本地工坊项目");
        } else {
            QString error;
            if (readInstalledWorkshopCache(cachePath, &filter, &error)) {
                hasFilter = true;
                out.installedFilterApplied = true;
            } else {
                out.warnings << QStringLiteral("无法读取 Wallpaper Engine 已安装列表，已回退为导入全部本地工坊项目：%1").arg(error);
            }
        }
    }
    QSet<QString> seen;
    for (const QString &root : out.workshopRoots) {
        const QFileInfoList dirs = QDir(root).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for (const QFileInfo &d : dirs) {
            const QString id = d.fileName();
            if (seen.contains(id)) continue;
            if (hasFilter && !filter.contains(id)) { ++out.filteredOut; continue; }
            if (!QFileInfo::exists(QDir(d.absoluteFilePath()).filePath(QStringLiteral("project.json")))) {
                out.skipped++;
                continue;
            }
            bool ok = false;
            WallpaperItem item = buildWallpaperFromProjectDir(d.absoluteFilePath(), QStringLiteral("steam"), id, &ok);
            if (!ok) { out.skipped++; continue; }
            seen.insert(id);
            out.items.append(item);
        }
    }
    return out;
}

} // namespace lw
