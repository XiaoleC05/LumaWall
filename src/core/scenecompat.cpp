#include "core/scenecompat.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QRegularExpression>
#include <QUuid>
#include <QVector>
#include <QtEndian>
#include <cmath>

namespace lw {
namespace {

constexpr double kDateTextWidthPoints = 48.0;
constexpr const char *kCacheTag = "lumawall-scene-compat-v1";
constexpr const char *kMarkerName = ".lumawall-scene-compat-v1";
constexpr qint64 kMaxPkgBytes = 512LL * 1024 * 1024;

struct PkgEntry {
    QString path;
    quint32 offset = 0;
    quint32 length = 0;
};

bool readU32(const QByteArray &data, qint64 &pos, quint32 *out) {
    if (pos < 0 || pos + 4 > data.size()) return false;
    *out = qFromLittleEndian<quint32>(reinterpret_cast<const uchar *>(data.constData() + pos));
    pos += 4;
    return true;
}

bool readString(const QByteArray &data, qint64 &pos, int maxLen, QString *out) {
    quint32 len = 0;
    if (!readU32(data, pos, &len) || len > static_cast<quint32>(maxLen)) return false;
    if (pos + static_cast<qint64>(len) > data.size()) return false;
    *out = QString::fromUtf8(data.constData() + pos, static_cast<int>(len));
    pos += len;
    return true;
}

bool parsePkg(const QByteArray &data, QVector<PkgEntry> *entries, qint64 *dataBase, QString *error) {
    if (data.size() > kMaxPkgBytes) {
        if (error) *error = QStringLiteral("场景包超过解析上限");
        return false;
    }
    qint64 pos = 0;
    QString magic;
    if (!readString(data, pos, 32, &magic) || magic.size() != 8 || !magic.startsWith(QLatin1String("PKGV"))) {
        if (error) *error = QStringLiteral("场景包魔数无效");
        return false;
    }
    for (int i = 4; i < 8; ++i) {
        if (!magic.at(i).isDigit()) {
            if (error) *error = QStringLiteral("场景包版本无效");
            return false;
        }
    }
    quint32 count = 0;
    if (!readU32(data, pos, &count) || count > 250000) {
        if (error) *error = QStringLiteral("场景包索引项数无效");
        return false;
    }
    entries->clear();
    entries->reserve(static_cast<int>(count));
    for (quint32 i = 0; i < count; ++i) {
        PkgEntry entry;
        quint32 offset = 0, length = 0;
        if (!readString(data, pos, 4096, &entry.path) || !readU32(data, pos, &offset) || !readU32(data, pos, &length)) {
            if (error) *error = QStringLiteral("场景包索引截断");
            return false;
        }
        entry.path.replace(QLatin1Char('\\'), QLatin1Char('/'));
        entry.offset = offset;
        entry.length = length;
        entries->append(entry);
    }
    *dataBase = pos;
    for (const PkgEntry &entry : *entries) {
        const quint64 end = static_cast<quint64>(*dataBase) + entry.offset + entry.length;
        if (end > static_cast<quint64>(data.size())) {
            if (error) *error = QStringLiteral("场景包条目越界：%1").arg(entry.path);
            return false;
        }
    }
    return true;
}

QString safeRelativePath(const QString &raw) {
    QString path = raw;
    path.replace(QLatin1Char('\\'), QLatin1Char('/'));
    if (path.isEmpty() || path.startsWith(QLatin1Char('/')) || path.contains(QLatin1Char(':'))) return QString();
    const QStringList parts = path.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const QString &part : parts) {
        if (part == QLatin1String(".") || part == QLatin1String("..")) return QString();
    }
    return parts.join(QLatin1Char('/'));
}

bool writeBytes(const QString &path, const QByteArray &bytes, QString *error) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write(bytes) != bytes.size()) {
        if (error) *error = QStringLiteral("无法写入兼容副本：%1").arg(path);
        return false;
    }
    return true;
}

double numericValue(const QJsonValue &value, bool *ok) {
    if (value.isDouble()) { *ok = true; return value.toDouble(); }
    if (value.isString()) {
        bool parsed = false;
        const double v = value.toString().trimmed().toDouble(&parsed);
        if (parsed) { *ok = true; return v; }
    }
    if (value.isObject()) {
        const QJsonValue inner = value.toObject().value(QStringLiteral("value"));
        if (inner.isDouble()) { *ok = true; return inner.toDouble(); }
        if (inner.isString()) {
            bool parsed = false;
            const double v = inner.toString().trimmed().toDouble(&parsed);
            if (parsed) { *ok = true; return v; }
        }
    }
    *ok = false;
    return 0.0;
}

bool isDateScript(const QString &script) {
    static const QRegularExpression re(QStringLiteral(
        "\\b(getMonth|getFullYear|getDate|getUTCMonth|getUTCFullYear|getUTCDate|getDay|toLocaleDateString|toLocaleString|toDateString)\\b|Intl\\.DateTimeFormat"));
    return re.match(script).hasMatch();
}

QString sourceKey(const QStringList &parts) {
    QCryptographicHash hash(QCryptographicHash::Sha1);
    for (const QString &part : parts) {
        hash.addData(part.toUtf8());
        hash.addData(QByteArray(1, '\0'));
    }
    return QString::fromLatin1(hash.result().toHex().left(24));
}

bool extractEntries(const QByteArray &data, qint64 dataBase, const QVector<PkgEntry> &entries,
                    const QString &destDir, QString *error) {
    for (const PkgEntry &entry : entries) {
        const QString rel = safeRelativePath(entry.path);
        if (rel.isEmpty()) {
            if (error) *error = QStringLiteral("场景包含不安全的条目路径：%1").arg(entry.path);
            return false;
        }
        if (rel.compare(QStringLiteral("scene.json"), Qt::CaseInsensitive) == 0) continue;
        const QString dest = QDir(destDir).filePath(rel);
        if (entry.path.endsWith(QLatin1Char('/'))) {
            QDir().mkpath(dest);
            continue;
        }
        const QByteArray bytes = data.mid(static_cast<int>(dataBase + entry.offset), static_cast<int>(entry.length));
        if (!writeBytes(dest, bytes, error)) return false;
    }
    return true;
}

bool copyDirectory(const QString &src, const QString &dst, QString *error) {
    QDirIterator it(src, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    const QDir root(src);
    while (it.hasNext()) {
        const QString file = it.next();
        const QFileInfo fi(file);
        if (fi.isSymLink()) continue;
        const QString rel = root.relativeFilePath(file);
        if (rel.compare(QStringLiteral("scene.json"), Qt::CaseInsensitive) == 0) continue;
        QFile in(file);
        if (!in.open(QIODevice::ReadOnly)) {
            if (error) *error = QStringLiteral("无法读取场景文件：%1").arg(file);
            return false;
        }
        if (!writeBytes(QDir(dst).filePath(rel), in.readAll(), error)) return false;
    }
    return true;
}

QByteArray makeProjectJson(const WallpaperItem &item, const QByteArray &originalBytes,
                           const QString &stagedDir, QString *error) {
    QJsonDocument doc;
    QJsonObject project;
    if (!originalBytes.isEmpty()) {
        QJsonParseError pe{};
        doc = QJsonDocument::fromJson(originalBytes, &pe);
        if (pe.error == QJsonParseError::NoError && doc.isObject()) project = doc.object();
    }
    if (project.isEmpty()) project.insert(QStringLiteral("title"), item.title);
    if (!project.contains(QStringLiteral("type"))) project.insert(QStringLiteral("type"), QStringLiteral("scene"));
    const QString fileField = project.value(QStringLiteral("file")).toString();
    if (fileField.isEmpty() || !QFileInfo(QDir(stagedDir).filePath(fileField)).isFile()) {
        project.insert(QStringLiteral("file"), QStringLiteral("scene.json"));
    }
    doc.setObject(project);
    Q_UNUSED(error);
    return doc.toJson(QJsonDocument::Indented);
}

} // namespace

bool patchSceneTextWrapping(const QByteArray &sceneJson, QByteArray *patchedJson,
                            QStringList *patchedLayers, QString *error) {
    if (patchedLayers) patchedLayers->clear();
    if (error) error->clear();
    if (!patchedJson) return false;
    *patchedJson = sceneJson;
    QJsonParseError pe{};
    const QJsonDocument doc = QJsonDocument::fromJson(sceneJson, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error) *error = QStringLiteral("scene.json 解析失败：%1").arg(pe.errorString());
        return false;
    }
    QJsonObject root = doc.object();
    const QJsonArray objects = root.value(QStringLiteral("objects")).toArray();
    QJsonArray patchedObjects;
    int changed = 0;
    for (int i = 0; i < objects.size(); ++i) {
        QJsonObject obj = objects.at(i).toObject();
        const QJsonValue textValue = obj.value(QStringLiteral("text"));
        const QJsonObject text = textValue.toObject();
        const QString script = text.value(QStringLiteral("script")).toString();
        const bool limited = obj.value(QStringLiteral("limitwidth")).toBool(false);
        const bool hasEffects = !obj.value(QStringLiteral("effects")).toArray().isEmpty();
        if (textValue.isObject() && !script.isEmpty() && !limited && hasEffects && isDateScript(script)) {
            bool pointOk = false, widthOk = false;
            const double pointSize = numericValue(obj.value(QStringLiteral("pointsize")), &pointOk);
            const QString sizeStr = obj.value(QStringLiteral("size")).toString();
            const QStringList parts = sizeStr.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
            const double oldWidth = parts.isEmpty() ? 0.0 : parts.at(0).toDouble(&widthOk);
            if (pointOk && widthOk && pointSize > 0.0 && oldWidth > 0.0) {
                const double newWidth = std::ceil(qMax(oldWidth, pointSize * kDateTextWidthPoints) * 100000.0) / 100000.0;
                if (newWidth > oldWidth + 0.001) {
                    QStringList newParts = parts;
                    newParts[0] = QString::number(newWidth, 'f', 5);
                    obj.insert(QStringLiteral("size"), newParts.join(QLatin1Char(' ')));
                    if (patchedLayers) patchedLayers->append(obj.value(QStringLiteral("name")).toString(QStringLiteral("#%1").arg(i)));
                    ++changed;
                }
            }
        }
        patchedObjects.append(obj);
    }
    if (changed == 0) return true;
    root.insert(QStringLiteral("objects"), patchedObjects);
    QJsonDocument out;
    out.setObject(root);
    *patchedJson = out.toJson(QJsonDocument::Indented);
    return true;
}

QString prepareSceneCompatibility(const WallpaperItem &item, const QString &cacheRoot, QString *error) {
    if (error) error->clear();
    if (item.kind != WallpaperKind::Scene || item.targetPath.isEmpty() || cacheRoot.isEmpty()) return QString();
    const QFileInfo target(item.targetPath);
    const QString sourceDir = target.isDir() ? target.absoluteFilePath() : target.absolutePath();
    const QString pkgPath = target.isDir() ? QDir(sourceDir).filePath(QStringLiteral("scene.pkg")) : target.absoluteFilePath();
    const QString directScenePath = QDir(sourceDir).filePath(QStringLiteral("scene.json"));

    QByteArray sceneJson;
    QByteArray pkgBytes;
    QVector<PkgEntry> pkgEntries;
    qint64 pkgDataBase = 0;
    QString keySource;
    bool fromPkg = false;
    if (QFileInfo(pkgPath).isFile()) {
        QFile pkg(pkgPath);
        if (!pkg.open(QIODevice::ReadOnly)) {
            if (error) *error = QStringLiteral("无法读取场景包：%1").arg(pkgPath);
            return QString();
        }
        pkgBytes = pkg.readAll();
        QString pkgError;
        if (!parsePkg(pkgBytes, &pkgEntries, &pkgDataBase, &pkgError)) {
            if (error) *error = pkgError;
            return QString();
        }
        const PkgEntry *sceneEntry = nullptr;
        for (const PkgEntry &entry : pkgEntries) {
            if (entry.path.compare(QStringLiteral("scene.json"), Qt::CaseInsensitive) == 0) { sceneEntry = &entry; break; }
        }
        if (!sceneEntry) return QString();
        sceneJson = pkgBytes.mid(static_cast<int>(pkgDataBase + sceneEntry->offset), static_cast<int>(sceneEntry->length));
        const QFileInfo pfi(pkgPath);
        keySource = QStringLiteral("%1|%2|%3|%4").arg(QFileInfo(pkgPath).absoluteFilePath())
                        .arg(pfi.size()).arg(pfi.lastModified().toMSecsSinceEpoch())
                        .arg(item.title);
        fromPkg = true;
    } else if (QFileInfo(directScenePath).isFile()) {
        // Direct scene folders are copied as well; packaged workshop scenes take the branch above.
        QFile sf(directScenePath);
        if (!sf.open(QIODevice::ReadOnly)) return QString();
        sceneJson = sf.readAll();
        const QFileInfo sfi(directScenePath);
        keySource = QStringLiteral("%1|%2|%3|%4").arg(target.absoluteFilePath())
                        .arg(sfi.size()).arg(sfi.lastModified().toMSecsSinceEpoch()).arg(item.title);
    } else {
        return QString();
    }

    QByteArray patchedJson;
    QStringList layers;
    QString patchError;
    if (!patchSceneTextWrapping(sceneJson, &patchedJson, &layers, &patchError)) {
        if (error) *error = patchError;
        return QString();
    }
    if (layers.isEmpty()) return QString();

    const QString key = sourceKey({QString::fromLatin1(kCacheTag), keySource, layers.join(QLatin1Char(','))});
    QDir().mkpath(cacheRoot);
    const QString finalDir = QDir(cacheRoot).filePath(key);
    const QString markerPath = QDir(finalDir).filePath(QString::fromLatin1(kMarkerName));
    if (QFileInfo(markerPath).isFile() && QFileInfo(QDir(finalDir).filePath(QStringLiteral("scene.json"))).isFile()
        && QFileInfo(QDir(finalDir).filePath(QStringLiteral("project.json"))).isFile()) {
        return finalDir;
    }

    const QString tempDir = QDir(cacheRoot).filePath(QStringLiteral(".tmp-%1-%2")
        .arg(key, QUuid::createUuid().toString(QUuid::WithoutBraces)));
    QDir().mkpath(tempDir);
    auto fail = [&](const QString &message) {
        if (error) *error = message;
        QDir(tempDir).removeRecursively();
        return QString();
    };
    QString extractError;
    if (fromPkg) {
        if (!extractEntries(pkgBytes, pkgDataBase, pkgEntries, tempDir, &extractError)) return fail(extractError);
    } else if (!copyDirectory(sourceDir, tempDir, &extractError)) {
        return fail(extractError);
    }
    if (!writeBytes(QDir(tempDir).filePath(QStringLiteral("scene.json")), patchedJson, &extractError)) return fail(extractError);

    QByteArray projectBytes;
    QFile projectFile(QDir(sourceDir).filePath(QStringLiteral("project.json")));
    if (projectFile.open(QIODevice::ReadOnly)) projectBytes = projectFile.readAll();
    const QByteArray stagedProject = makeProjectJson(item, projectBytes, tempDir, &extractError);
    if (!writeBytes(QDir(tempDir).filePath(QStringLiteral("project.json")), stagedProject, &extractError)) return fail(extractError);
    if (!writeBytes(QDir(tempDir).filePath(QString::fromLatin1(kMarkerName)),
                    QByteArray(kCacheTag) + "\n" + (fromPkg ? pkgPath : directScenePath).toUtf8(), &extractError)) {
        return fail(extractError);
    }

    const auto validFinal = [&]() {
        return QFileInfo(markerPath).isFile() && QFileInfo(QDir(finalDir).filePath(QStringLiteral("scene.json"))).isFile()
            && QFileInfo(QDir(finalDir).filePath(QStringLiteral("project.json"))).isFile();
    };
    if (validFinal()) { QDir(tempDir).removeRecursively(); return finalDir; }
    if (QDir(finalDir).exists()) QDir(finalDir).removeRecursively();
    if (!QDir().rename(tempDir, finalDir)) {
        if (validFinal()) {
            QDir(tempDir).removeRecursively();
            return finalDir;
        }
        return fail(QStringLiteral("无法提交场景兼容副本：%1").arg(finalDir));
    }
    return finalDir;
}

} // namespace lw
