#include "securityscanner.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>
#include <algorithm>

namespace lw {
namespace {

struct Found {
    Finding finding;
    int weight = 0;
};

int severityRank(const QString &s) {
    if (s == QLatin1String("danger")) return 0;
    if (s == QLatin1String("warn")) return 1;
    return 2;
}

bool isHighRiskBinaryExt(const QString &e) {
    static const QSet<QString> s{QStringLiteral("exe"), QStringLiteral("dll"), QStringLiteral("scr"),
        QStringLiteral("com"), QStringLiteral("pif"), QStringLiteral("cpl"), QStringLiteral("sys"),
        QStringLiteral("msi"), QStringLiteral("msp"), QStringLiteral("drv"), QStringLiteral("ocx"),
        QStringLiteral("ax")};
    return s.contains(e);
}
bool isHighRiskScriptExt(const QString &e) {
    static const QSet<QString> s{QStringLiteral("bat"), QStringLiteral("cmd"), QStringLiteral("ps1"),
        QStringLiteral("psm1"), QStringLiteral("vbs"), QStringLiteral("vbe"), QStringLiteral("wsf"),
        QStringLiteral("wsh"), QStringLiteral("hta"), QStringLiteral("lnk"), QStringLiteral("reg"),
        QStringLiteral("ahk"), QStringLiteral("jse")};
    return s.contains(e);
}
bool isCautionExt(const QString &e) {
    static const QSet<QString> s{QStringLiteral("jar"), QStringLiteral("py"), QStringLiteral("pyw"),
        QStringLiteral("rb"), QStringLiteral("sh"), QStringLiteral("bash"), QStringLiteral("ps1xml")};
    return s.contains(e);
}
bool isMediaExt(const QString &e) {
    static const QSet<QString> s{QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"),
        QStringLiteral("bmp"), QStringLiteral("webp"), QStringLiteral("gif"), QStringLiteral("mp4"),
        QStringLiteral("webm"), QStringLiteral("mkv"), QStringLiteral("mov"), QStringLiteral("avi"),
        QStringLiteral("wmv"), QStringLiteral("flv"), QStringLiteral("m4v")};
    return s.contains(e);
}
bool isScriptTextExt(const QString &e) {
    static const QSet<QString> s{QStringLiteral("js"), QStringLiteral("mjs"), QStringLiteral("cjs"),
        QStringLiteral("html"), QStringLiteral("htm"), QStringLiteral("xhtml"), QStringLiteral("ps1"),
        QStringLiteral("psm1"), QStringLiteral("bat"), QStringLiteral("cmd"), QStringLiteral("vbs"),
        QStringLiteral("vbe"), QStringLiteral("wsf"), QStringLiteral("wsh"), QStringLiteral("hta"),
        QStringLiteral("py"), QStringLiteral("ahk"), QStringLiteral("sh")};
    return s.contains(e);
}
bool isUrlScanExt(const QString &e) {
    static const QSet<QString> s{QStringLiteral("js"), QStringLiteral("mjs"), QStringLiteral("cjs"),
        QStringLiteral("html"), QStringLiteral("htm"), QStringLiteral("xhtml")};
    return s.contains(e);
}

bool looksLikePE(const QByteArray &head) {
    if (head.size() < 64 || head.at(0) != 'M' || head.at(1) != 'Z') return false;
    const int off = static_cast<unsigned char>(head.at(0x3c)) |
                    (static_cast<unsigned char>(head.at(0x3d)) << 8) |
                    (static_cast<unsigned char>(head.at(0x3e)) << 16) |
                    (static_cast<unsigned char>(head.at(0x3f)) << 24);
    return off >= 64 && off + 4 <= head.size() && head.mid(off, 4) == QByteArray("PE\0\0", 4);
}

int findEmbeddedPE(const QByteArray &data) {
    int pos = 0;
    const int end = data.size() - 64;
    while (pos < end) {
        pos = data.indexOf("MZ", pos);
        if (pos < 0 || pos >= end) return -1;
        const int off = static_cast<unsigned char>(data.at(pos + 0x3c)) |
                        (static_cast<unsigned char>(data.at(pos + 0x3d)) << 8) |
                        (static_cast<unsigned char>(data.at(pos + 0x3e)) << 16) |
                        (static_cast<unsigned char>(data.at(pos + 0x3f)) << 24);
        if (off >= 64 && off + 4 <= 4096 && pos + off + 4 <= data.size() &&
            data.mid(pos + off, 4) == QByteArray("PE\0\0", 4))
            return pos;
        pos += 2;
    }
    return -1;
}

struct TextRule {
    const char *pattern;
    const char *title;
    const char *detail;
    int weight;
};

QString lineOfOffset(const QString &text, int offset) {
    int line = 1;
    const int limit = qBound(0, offset, text.size());
    for (int i = 0; i < limit; ++i) if (text.at(i) == QLatin1Char('\n')) ++line;
    return QString::number(line);
}

QString excerpt(const QString &text, int start, int len) {
    QString s = text.mid(start, qMin(len, 120)).simplified();
    s.replace(QRegularExpression(QStringLiteral("[\\x00-\\x1F]")), QStringLiteral(" "));
    if (s.size() > 96) s = s.left(95) + QStringLiteral("…");
    return s;
}

QStringList externalHostsFrom(const QString &text) {
    QStringList hosts;
    static const QRegularExpression re(QStringLiteral("https?://[^\\s\\\"'<>\\)\\]`]+"), QRegularExpression::CaseInsensitiveOption);
    auto it = re.globalMatch(text);
    int count = 0;
    while (it.hasNext() && count < 5000) {
        ++count;
        const QUrl url(it.next().captured(0));
        QString host = url.host().toLower();
        if (host.isEmpty()) continue;
        if (host == QLatin1String("localhost") || host == QLatin1String("127.0.0.1") || host == QLatin1String("::1")) continue;
        if (host == QLatin1String("www.w3.org") || host == QLatin1String("w3.org") || host == QLatin1String("schema.org") ||
            host == QLatin1String("json-schema.org") || host == QLatin1String("schemastore.org")) continue;
        if (!hosts.contains(host)) hosts << host;
        if (hosts.size() >= 6) break;
    }
    return hosts;
}

} // namespace

ScanReport SecurityScanner::staticScan(const WallpaperItem &item) {
    if (!item.extraScanRoots.isEmpty()) {
        WallpaperItem primary = item;
        primary.extraScanRoots.clear();
        ScanReport combined = staticScan(primary);
        for (const QString &extraRoot : item.extraScanRoots) {
            WallpaperItem extra = item;
            extra.extraScanRoots.clear();
            extra.scanRoot = extraRoot;
            const ScanReport part = staticScan(extra);
            combined.filesScanned += part.filesScanned;
            combined.bytesScanned += part.bytesScanned;
            combined.score += part.score;
            auto keyOf = [](const Finding &f) { return f.severity + QLatin1Char('|') + f.title + QLatin1Char('|') + f.file; };
            QSet<QString> seen;
            for (const Finding &f : combined.findings) seen.insert(keyOf(f));
            for (const Finding &f : part.findings) {
                if (!seen.contains(keyOf(f))) { combined.findings.append(f); seen.insert(keyOf(f)); }
            }
            for (const QString &f : part.flaggedFiles) if (!combined.flaggedFiles.contains(f)) combined.flaggedFiles << f;
            if (part.level == ScanLevel::Blocked) combined.level = ScanLevel::Blocked;
        }
        bool hasDanger = false;
        for (const Finding &f : combined.findings) hasDanger |= f.severity == QLatin1String("danger");
        combined.findings.append(Finding{QStringLiteral("warn"), QStringLiteral("工坊预设叠加到基础壁纸"),
            QStringLiteral("预设只是属性覆盖，实际播放的是基础壁纸；复杂基础场景可能加载较慢或与 Wallpaper Engine 存在渲染差异。"),
            QString()});
        combined.score += 15;
        if (hasDanger) combined.level = ScanLevel::Blocked;
        else if (combined.level != ScanLevel::Blocked && combined.score >= 15) combined.level = ScanLevel::Caution;
        combined.scannedAt = QDateTime::currentDateTimeUtc();
        return combined;
    }
    ScanReport r;
    r.scannedAt = QDateTime::currentDateTimeUtc();
    QList<Found> found;
    QSet<QString> seenKeys;
    QSet<QString> flagged;
    int score = 0;
    int dangerCount = 0;

    auto add = [&](const QString &sev, const QString &title, const QString &detail, const QString &file, int weight) {
        const QString k = sev + QLatin1Char('|') + title + QLatin1Char('|') + file;
        if (seenKeys.contains(k)) return;
        seenKeys.insert(k);
        found.append(Found{Finding{sev, title, detail, file}, weight});
        score += weight;
        if (sev == QLatin1String("danger")) ++dangerCount;
    };

    if (item.kind == WallpaperKind::Application) {
        add(QStringLiteral("danger"), QStringLiteral("可执行程序壁纸"),
            QStringLiteral("该壁纸的主体是 .exe 程序。LumaWall 不会启动它，也不能把它当作桌面壁纸播放。"),
            QString(), 100);
    } else if (item.kind == WallpaperKind::Unsupported) {
        add(QStringLiteral("warn"), QStringLiteral("暂不支持的类型"),
            QStringLiteral("Live2D、预设或未知格式不会交给播放进程。"), QString(), 20);
    }

    QString root = item.scanRoot;
    if (root.isEmpty()) root = item.targetPath;
    if (root.isEmpty()) root = item.previewPath;
    const QFileInfo rootInfo(root);
    if (root.isEmpty() || !rootInfo.exists()) {
        add(QStringLiteral("warn"), QStringLiteral("源文件不存在"),
            QStringLiteral("无法读取壁纸内容，未完成全部检查。请重新导入。"), QString(), 30);
    } else {
        QStringList files;
        if (rootInfo.isFile()) {
            files << rootInfo.absoluteFilePath();
        } else {
            QDirIterator it(rootInfo.absoluteFilePath(), QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot | QDir::System,
                            QDirIterator::Subdirectories);
            while (it.hasNext()) { files << it.next(); }
            files.sort(Qt::CaseInsensitive);
        }
        r.filesScanned = files.size();
        const QString rootAbs = rootInfo.isDir() ? rootInfo.absoluteFilePath() : rootInfo.absolutePath();
        QMap<QString, QStringList> binaryByExt, scriptByExt, cautionByExt;
        int externalFiles = 0;
        QStringList externalHosts;
        for (const QString &filePath : files) {
            const QFileInfo fi(filePath);
            r.bytesScanned += fi.size();
            const QString rel = QDir(rootAbs).relativeFilePath(fi.absoluteFilePath());
            const QString ext = fi.suffix().toLower();
            if (fi.isSymLink()) {
                add(QStringLiteral("warn"), QStringLiteral("包含符号链接"),
                    QStringLiteral("已跳过链接目标，避免读取壁纸目录之外的文件。"), rel, 25);
                continue;
            }
            if (isHighRiskBinaryExt(ext)) { binaryByExt[ext] << rel; flagged.insert(rel); }
            else if (isHighRiskScriptExt(ext)) { scriptByExt[ext] << rel; flagged.insert(rel); }
            else if (isCautionExt(ext)) { cautionByExt[ext] << rel; flagged.insert(rel); }

            QFile f(filePath);
            if (!f.open(QIODevice::ReadOnly)) continue;
            const bool media = isMediaExt(ext);
            const bool scriptText = isScriptTextExt(ext);
            if (!(isHighRiskBinaryExt(ext) || isHighRiskScriptExt(ext) || isCautionExt(ext))) {
                const QByteArray head = f.read(4096);
                if (looksLikePE(head)) {
                    add(QStringLiteral("danger"), QStringLiteral("伪装成普通文件的可执行程序"),
                        QStringLiteral("文件头是可执行格式（PE），但扩展名不是 .exe。该文件已被标记。"), rel, 120);
                    flagged.insert(rel);
                }
                const qint64 sz = fi.size();
                if (media && sz > 64 && sz <= 4 * 1024 * 1024) {
                    f.seek(0);
                    const QByteArray data = f.read(static_cast<qint64>(sz));
                    const int off = findEmbeddedPE(data);
                    if (off > 0) {
                        add(QStringLiteral("warn"), QStringLiteral("媒体文件中发现嵌入的 PE 头"),
                            QStringLiteral("在偏移 %1 处发现可执行文件签名；建议用 Defender 复核。").arg(off), rel, 45);
                    }
                }
            }
            if (scriptText && fi.size() <= 2 * 1024 * 1024) {
                f.seek(0);
                const QString text = QString::fromUtf8(f.read(2 * 1024 * 1024));
                static const TextRule rules[] = {
                    {"(?i)powershell(?:\\.exe)?\\s+[^\\r\\n]{0,120}(?:-enc(?:odedcommand)?\\b|-w(?:indowstyle)?\\s+hidden)",
                     "隐藏执行的 PowerShell 命令", "检测到编码或隐藏窗口的 PowerShell 调用。", 55},
                    {"(?i)(?:WScript\\.Shell|Shell\\.Application|CreateObject\\s*\\(\\s*[\"']WScript\\.Shell)",
                     "脚本尝试调用系统 Shell", "检测到 WScript.Shell / Shell.Application 等本机命令接口。", 55},
                    {"(?i)certutil(?:\\.exe)?\\s+[^\\r\\n]{0,80}-urlcache",
                     "certutil 下载行为", "检测到 certutil 的 URL 缓存下载用法。", 55},
                    {"(?i)bitsadmin(?:\\.exe)?\\s+[^\\r\\n]{0,80}/transfer",
                     "BITS 后台下载行为", "检测到 bitsadmin 传输命令。", 55},
                    {"(?i)(?:mshta(?:\\.exe)?\\s+https?://|regsvr32(?:\\.exe)?\\s+[^\\r\\n]{0,60}/i:https?://)",
                     "远程脚本加载命令", "检测到 mshta/regsvr32 远程加载模式。", 60},
                    {"(?i)(?:Add-MpPreference|Set-MpPreference)\\s+[^\\r\\n]{0,100}(?:-Exclusion|-Disable)",
                     "尝试修改 Defender 设置", "检测到关闭防护或添加排除项的命令特征。", 65},
                    {"(?i)(?:vssadmin(?:\\.exe)?\\s+delete\\s+shadows|rundll32(?:\\.exe)?\\s+javascript:|schtasks(?:\\.exe)?\\s+/create)",
                     "高风险系统命令", "检测到删除卷影副本、执行 JavaScript 或创建计划任务的特征。", 60},
                    {"(?i)(?:Invoke-WebRequest|Invoke-Expression|DownloadString|DownloadFile|Start-BitsTransfer)[^\\r\\n]{0,120}https?://",
                     "脚本下载并执行远程内容", "检测到下载命令与远程 URL 同时出现。", 50},
                    {"(?i)eval\\s*\\(\\s*(?:atob|unescape|decodeURIComponent)\\s*\\(",
                     "混淆执行的脚本", "检测到 eval 搭配解码函数，常见于隐藏载荷。", 35},
                    {"(?i)ActiveXObject\\s*\\(", "旧式 ActiveX 对象调用", "检测到 ActiveXObject 调用，常见于旧式恶意网页。", 40},
                };
                for (const TextRule &rule : rules) {
                    const QRegularExpression re(QString::fromLatin1(rule.pattern));
                    const auto m = re.match(text);
                    if (m.hasMatch()) {
                        add(QStringLiteral("warn"), QString::fromUtf8(rule.title),
                            QString::fromUtf8(rule.detail) + QStringLiteral(" 片段：") + excerpt(text, m.capturedStart(), 120),
                            rel + QLatin1Char(':') + lineOfOffset(text, m.capturedStart()), rule.weight);
                    }
                }
                static const QRegularExpression b64(QStringLiteral("[A-Za-z0-9+/]{1500,}={0,2}"));
                if (b64.match(text).hasMatch() && text.contains(QStringLiteral("eval"), Qt::CaseInsensitive)) {
                    add(QStringLiteral("warn"), QStringLiteral("大段编码数据配合 eval"),
                        QStringLiteral("发现超过 1500 字符的疑似 Base64 块，周边出现 eval。"), rel, 30);
                }
                static const QRegularExpression hexEscape(QStringLiteral("\\\\x[0-9A-Fa-f]{2}"));
                int hexCount = 0; auto hexIt = hexEscape.globalMatch(text);
                while (hexIt.hasNext() && hexCount < 250) { hexIt.next(); ++hexCount; }
                if (hexCount >= 200 && text.contains(QStringLiteral("eval"), Qt::CaseInsensitive)) {
                    add(QStringLiteral("warn"), QStringLiteral("高度混淆的脚本字符串表"),
                        QStringLiteral("检测到至少 200 个十六进制转义，并配合 eval 动态执行；常见于隐藏真实行为的混淆代码。"), rel, 35);
                }
                if (isUrlScanExt(ext)) {
                    const QStringList hosts = externalHostsFrom(text);
                    if (!hosts.isEmpty()) {
                        ++externalFiles;
                        for (const QString &h : hosts) if (!externalHosts.contains(h)) externalHosts << h;
                    }
                }
            }
        }

        for (auto it = binaryByExt.constBegin(); it != binaryByExt.constEnd(); ++it) {
            const QStringList list = it.value();
            QStringList sample = list.mid(0, 3);
            add(QStringLiteral("danger"), QStringLiteral("包含 Windows 可执行文件（.%1）").arg(it.key()),
                QStringLiteral("%1 个文件：%2。LumaWall 不会运行它们，并已阻止整张壁纸。")
                    .arg(list.size()).arg(sample.join(QStringLiteral("、"))), list.first(), 110);
        }
        for (auto it = scriptByExt.constBegin(); it != scriptByExt.constEnd(); ++it) {
            const QStringList list = it.value();
            QStringList sample = list.mid(0, 3);
            add(QStringLiteral("danger"), QStringLiteral("包含可自动执行的脚本或快捷方式（.%1）").arg(it.key()),
                QStringLiteral("%1 个文件：%2。已阻止整张壁纸，不会触发脚本。")
                    .arg(list.size()).arg(sample.join(QStringLiteral("、"))), list.first(), 105);
        }
        for (auto it = cautionByExt.constBegin(); it != cautionByExt.constEnd(); ++it) {
            const QStringList list = it.value();
            add(QStringLiteral("warn"), QStringLiteral("包含可由解释器运行的文件（.%1）").arg(it.key()),
                QStringLiteral("%1 个文件：%2。默认不执行；建议用 Defender 复核。")
                    .arg(list.size()).arg(list.mid(0, 3).join(QStringLiteral("、"))), list.first(), 25);
        }
        if (!externalHosts.isEmpty()) {
            add(QStringLiteral("warn"), QStringLiteral("网页脚本引用了外部网络地址"),
                QStringLiteral("%1 个脚本文件，外部主机：%2。播放时仍可能发起网络请求；只对可信来源启用。")
                    .arg(externalFiles).arg(externalHosts.mid(0, 4).join(QStringLiteral("、"))), QString(), 15);
        }
    }

    switch (item.kind) {
    case WallpaperKind::Image:
    case WallpaperKind::Gif:
    case WallpaperKind::Video:
        add(QStringLiteral("info"), QStringLiteral("仅在播放内核中解码媒体"),
            QStringLiteral("图片、GIF 与视频不会被当作程序执行；声音输出已关闭。"), QString(), 0);
        break;
    case WallpaperKind::Scene:
        add(QStringLiteral("info"), QStringLiteral("场景在独立渲染进程中运行"),
            QStringLiteral("工作进程不提供系统命令或文件写入接口；音频输出已关闭。"), QString(), 0);
        break;
    case WallpaperKind::Web:
        add(QStringLiteral("info"), QStringLiteral("网页在 WebView2 沙箱中运行"),
            QStringLiteral("未暴露本机文件或命令接口，音频输出已关闭；但脚本仍可能访问网络。"), QString(), 0);
        add(QStringLiteral("warn"), QStringLiteral("网页壁纸运行时可以访问网络"),
            QStringLiteral("当前播放内核的 WebView2 容器未做断网隔离；它只能读取本壁纸目录，但可能向外部站点发起请求。仅启用可信作者的网页壁纸。"), QString(), 15);
        break;
    default:
        break;
    }

    std::stable_sort(found.begin(), found.end(), [](const Found &a, const Found &b) {
        return severityRank(a.finding.severity) < severityRank(b.finding.severity);
    });
    for (const Found &f : found) {
        if (r.findings.size() < 12) r.findings << f.finding;
    }
    r.flaggedFiles = QStringList(flagged.begin(), flagged.end());
    std::sort(r.flaggedFiles.begin(), r.flaggedFiles.end());
    r.score = score;
    if (dangerCount > 0) r.level = ScanLevel::Blocked;
    else if (score >= 15) r.level = ScanLevel::Caution;
    else r.level = ScanLevel::Safe;
    return r;
}

QString SecurityScanner::defenderExecutable() {
    const QString direct = QStringLiteral("C:/Program Files/Windows Defender/MpCmdRun.exe");
    if (QFileInfo(direct).isFile()) return QDir::toNativeSeparators(direct);
    const QDir platform(QStringLiteral("C:/ProgramData/Microsoft/Windows Defender/Platform"));
    if (platform.exists()) {
        const QFileInfoList dirs = platform.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::Reversed);
        for (const QFileInfo &d : dirs) {
            const QString p = QDir(d.absoluteFilePath()).filePath(QStringLiteral("MpCmdRun.exe"));
            if (QFileInfo(p).isFile()) return QDir::toNativeSeparators(p);
        }
    }
    return QString();
}

bool SecurityScanner::defenderAvailable() { return !defenderExecutable().isEmpty(); }

ScanReport SecurityScanner::defenderScan(const WallpaperItem &item) {
    ScanReport r = item.report;
    r.scannedAt = QDateTime::currentDateTimeUtc();
    const QString exe = defenderExecutable();
    if (exe.isEmpty()) {
        r.defender = DefenderState::Unavailable;
        r.defenderMessage = QStringLiteral("本机未找到 Windows Defender 命令行组件（MpCmdRun.exe）。");
        return r;
    }
    QString target = item.scanRoot;
    if (target.isEmpty()) target = item.targetPath;
    if (target.isEmpty() || !QFileInfo::exists(target)) {
        r.defender = DefenderState::Error;
        r.defenderMessage = QStringLiteral("源文件不存在，无法复核。");
        return r;
    }
    QProcess proc;
    proc.setProgram(exe);
    proc.setArguments({QStringLiteral("-Scan"), QStringLiteral("-ScanType"), QStringLiteral("3"),
                       QStringLiteral("-File"), QDir::toNativeSeparators(QFileInfo(target).absoluteFilePath()),
                       QStringLiteral("-DisableRemediation")});
    proc.start();
    if (!proc.waitForStarted(8000)) {
        r.defender = DefenderState::Error;
        r.defenderMessage = QStringLiteral("无法启动 Windows Defender：%1").arg(proc.errorString());
        return r;
    }
    if (!proc.waitForFinished(5 * 60 * 1000)) {
        proc.kill();
        proc.waitForFinished(3000);
        r.defender = DefenderState::Error;
        r.defenderMessage = QStringLiteral("Windows Defender 扫描超过 5 分钟，已中止。");
        return r;
    }
    const int code = proc.exitCode();
    QString out = QString::fromLocal8Bit(proc.readAllStandardOutput() + proc.readAllStandardError()).trimmed();
    out = out.simplified();
    if (code == 0) {
        r.defender = DefenderState::Clean;
        r.defenderMessage = QStringLiteral("Windows Defender 本地自定义扫描完成，未发现威胁。");
        r.findings.prepend(Finding{QStringLiteral("info"), QStringLiteral("Windows Defender 复核通过"),
                                   r.defenderMessage, QString()});
    } else if (code == 2) {
        r.defender = DefenderState::Threat;
        r.defenderMessage = QStringLiteral("Windows Defender 在本地自定义扫描中检出了威胁。");
        r.level = ScanLevel::Blocked;
        r.score = qMax(r.score, 100);
        r.findings.prepend(Finding{QStringLiteral("danger"), QStringLiteral("Windows Defender 检出威胁"),
                                   QStringLiteral("防病毒引擎报告了恶意内容。该壁纸已被阻止，不会启动播放进程。"),
                                   QString()});
    } else {
        r.defender = DefenderState::Error;
        QString tail = out.right(220);
        if (tail.isEmpty()) tail = QStringLiteral("退出码 %1").arg(code);
        r.defenderMessage = QStringLiteral("Windows Defender 扫描异常：%1").arg(tail);
    }
    return r;
}

} // namespace lw
