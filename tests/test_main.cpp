#include "core/models.h"
#include "core/autostart.h"
#include "core/rotation.h"
#include "core/securityscanner.h"
#include "core/settings.h"
#include "core/steamimporter.h"
#include "core/workerarguments.h"
#include "core/scenecompat.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QTemporaryDir>
#include <QTextStream>
#include <iostream>

using namespace lw;

static int g_failures = 0;
static int g_checks = 0;
#define CHECK(cond, what) do { ++g_checks; if (!(cond)) { ++g_failures; const QString msg = QStringLiteral("FAIL %1:%2 %3").arg(QString::fromUtf8(__FILE__)).arg(__LINE__).arg(QString::fromUtf8(what)); std::wcerr << msg.toStdWString() << L"\n"; } } while (0)

static void writeFile(const QString &path, const QByteArray &data) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    f.open(QIODevice::WriteOnly | QIODevice::Truncate);
    f.write(data);
}
static QByteArray peBytes() {
    QByteArray data(512, '\0');
    data[0] = 'M'; data[1] = 'Z';
    data[0x3c] = 0x40; data[0x3d] = 0; data[0x3e] = 0; data[0x3f] = 0;
    data[64] = 'P'; data[65] = 'E'; data[66] = 0; data[67] = 0;
    return data;
}
static WallpaperItem plainItem(const QString &key, WallpaperKind kind, ScanLevel level) {
    WallpaperItem i; i.key = key; i.title = key; i.kind = kind; i.targetPath = "X:/fake";
    i.report.level = level; return i;
}

static void testRotation() {
    QList<WallpaperItem> items{
        plainItem("a", WallpaperKind::Image, ScanLevel::Safe),
        plainItem("b", WallpaperKind::Video, ScanLevel::Blocked),
        plainItem("c", WallpaperKind::Scene, ScanLevel::Safe),
        plainItem("d", WallpaperKind::Web, ScanLevel::Caution),
        plainItem("e", WallpaperKind::Application, ScanLevel::Safe),
    };
    CHECK(playableCount(items) == 3, "three eligible items");
    CHECK(pickNextPlayable(items, "a", false, 0) == "c", "ordered next skips blocked");
    CHECK(pickNextPlayable(items, "c", false, 0) == "d", "ordered next c -> d");
    CHECK(pickNextPlayable(items, "d", false, 0) == "a", "ordered wraps");
    const QString shuffled = pickNextPlayable(items, "a", true, 42);
    CHECK(shuffled == "c" || shuffled == "d", "shuffle stays in pool and skips active");
    for (quint32 s = 0; s < 50; ++s) {
        const QString k = pickNextPlayable(items, "a", true, s);
        CHECK(k == "c" || k == "d", "shuffle never picks blocked");
    }
    QList<WallpaperItem> one{plainItem("one", WallpaperKind::Image, ScanLevel::Safe)};
    CHECK(pickNextPlayable(one, "one", true, 1).isEmpty(), "no repeat when only one");
    CHECK(pickNextPlayable(one, "missing", false, 1) == "one", "first eligible when none active");
    CHECK(nextSwitchAtMs(1000, 30) == 1000 + 30LL * 60 * 1000, "interval math");
    CHECK(nextSwitchAtMs(1000, 0) == 1000 + 60 * 1000, "interval clamps min 1");
}

static void testWorkerArguments() {
    WallpaperItem item = plainItem("scene", WallpaperKind::Scene, ScanLevel::Safe);
    item.targetPath = QStringLiteral("D:/壁纸/My Scene");

    const QStringList plain = buildWorkerArguments(item, 30);
    CHECK(plain.contains(QStringLiteral("run-wallpaper")), "worker command starts with run-wallpaper");
    CHECK(plain.contains(item.targetPath), "worker command carries the target path");
    CHECK(plain.contains(QStringLiteral("--no-pause")) && plain.contains(QStringLiteral("--no-tray")) && plain.contains(QStringLiteral("--mute")), "worker stays headless, paused-by-host and muted");
    CHECK(plain.value(plain.indexOf(QStringLiteral("--fps")) + 1) == QStringLiteral("30"), "worker respects target fps");
    CHECK(!plain.contains(QStringLiteral("--ready-event")), "plain start has no ready event");
    CHECK(buildWorkerArguments(item, 1).value(plain.indexOf(QStringLiteral("--fps")) + 1) == QStringLiteral("10"), "worker fps clamps to 10");
    CHECK(buildWorkerArguments(item, 240).value(plain.indexOf(QStringLiteral("--fps")) + 1) == QStringLiteral("60"), "worker fps clamps to 60");

    const QString eventName = QStringLiteral("Local\\LumaWallWorker_123_1");
    const QStringList ready = buildWorkerArguments(item, 30, eventName);
    const int readyAt = ready.indexOf(QStringLiteral("--ready-event"));
    CHECK(readyAt > 0 && readyAt + 1 < ready.size() && ready.at(readyAt + 1) == eventName, "ready handshake passes the named event");
    CHECK(!plain.contains(QStringLiteral("--ready-event")), "existing plain arguments stay unchanged");
}

static void testSceneTextCompat() {
    const QByteArray scene = R"JSON({
      "objects": [
        {"name":"Date","size":"596.00000 282.00000","pointsize":36,"limitwidth":false,"effects":[{"file":"shine"}],"text":{"script":"let d = new Date(); return d.getDate() + ' ' + d.getMonth();","value":"<Date>"}},
        {"name":"Day","size":"400.00000 221.00000","pointsize":{"value":26},"effects":[{"file":"glow"}],"text":{"script":"return new Date().getDay();","value":"DAY"}},
        {"name":"Clock","size":"300.00000 100.00000","pointsize":32,"effects":[{"file":"glow"}],"text":{"script":"return new Date().getHours();","value":"12:34"}},
        {"name":"Wrapped","size":"300.00000 100.00000","pointsize":32,"limitwidth":true,"effects":[{"file":"glow"}],"text":{"script":"return new Date().getMonth();","value":"x"}},
        {"name":"Plain","size":"300.00000 100.00000","pointsize":32,"effects":[],"text":{"script":"return new Date().getMonth();","value":"x"}}
      ]
    })JSON";
    QByteArray patched;
    QStringList layers;
    QString error;
    CHECK(patchSceneTextWrapping(scene, &patched, &layers, &error), "date scene JSON parses");
    CHECK(layers.size() == 2 && layers.contains(QStringLiteral("Date")) && layers.contains(QStringLiteral("Day")), "only fixed effect date layers are patched");
    const QJsonArray objects = QJsonDocument::fromJson(patched).object().value(QStringLiteral("objects")).toArray();
    CHECK(objects.at(0).toObject().value(QStringLiteral("size")).toString() == QStringLiteral("1728.00000 282.00000"), "date text box widens to 48pt-safe width");
    CHECK(objects.at(1).toObject().value(QStringLiteral("size")).toString() == QStringLiteral("1248.00000 221.00000"), "day text box resolves object pointsize and widens");
    CHECK(objects.at(2).toObject().value(QStringLiteral("size")).toString() == QStringLiteral("300.00000 100.00000"), "non-date clock layer is untouched");
    CHECK(objects.at(3).toObject().value(QStringLiteral("size")).toString() == QStringLiteral("300.00000 100.00000"), "limitwidth=true layer is untouched");
    CHECK(objects.at(4).toObject().value(QStringLiteral("size")).toString() == QStringLiteral("300.00000 100.00000"), "non-effect layer is untouched");
    CHECK(objects.at(0).toObject().value(QStringLiteral("effects")).toArray().size() == 1, "effect list is preserved");
    CHECK(patched != scene, "patched JSON differs from source");
    QByteArray unchanged;
    CHECK(patchSceneTextWrapping(QByteArray("{\"objects\":[]}"), &unchanged, &layers, &error) && layers.isEmpty() && unchanged == QByteArray("{\"objects\":[]}"), "scene without date text stays unchanged");
    CHECK(!patchSceneTextWrapping(QByteArray("{broken"), &unchanged, &layers, &error) && !error.isEmpty(), "invalid scene JSON reports an error");
}
static void testStaticScanner() {
    QTemporaryDir tmp; CHECK(tmp.isValid(), "temp dir");
    const QString root = tmp.path();

    const QString safe = QDir(root).filePath("safe.png");
    writeFile(safe, QByteArray("\x89PNG\r\n\x1a\n", 8) + QByteArray(128, 'x'));
    WallpaperItem img; img.key = "img"; img.kind = WallpaperKind::Image; img.targetPath = safe; img.scanRoot = safe;
    ScanReport ri = SecurityScanner::staticScan(img);
    CHECK(ri.level == ScanLevel::Safe, "safe image is safe");
    CHECK(ri.filesScanned == 1, "image file counted");
    img.report = ri; CHECK(img.canApply(), "safe image applicable");

    const QString spoof = QDir(root).filePath("spoof.jpg");
    writeFile(spoof, peBytes());
    WallpaperItem sp; sp.key = "sp"; sp.kind = WallpaperKind::Image; sp.targetPath = spoof; sp.scanRoot = spoof;
    ScanReport rs = SecurityScanner::staticScan(sp);
    CHECK(rs.level == ScanLevel::Blocked, "spoofed PE blocked");
    bool sawDisguise = false; for (const Finding &f : rs.findings) sawDisguise |= f.title.contains(QStringLiteral("伪装"));
    CHECK(sawDisguise, "disguised PE finding present");

    const QString project = QDir(root).filePath("bad_project");
    writeFile(QDir(project).filePath("project.json"), QByteArray("{\"title\":\"Bad\",\"type\":\"web\",\"file\":\"index.html\",\"preview\":\"preview.jpg\"}"));
    writeFile(QDir(project).filePath("index.html"), QByteArray("<html><body>hi</body></html>"));
    writeFile(QDir(project).filePath("preview.jpg"), QByteArray("notreallyjpg"));
    writeFile(QDir(project).filePath("run.bat"), QByteArray("@echo off\necho boom\n"));
    WallpaperItem wb; wb.key = "wb"; wb.kind = WallpaperKind::Web; wb.targetPath = project; wb.scanRoot = project;
    ScanReport rb = SecurityScanner::staticScan(wb);
    CHECK(rb.level == ScanLevel::Blocked, "script file blocks project");
    CHECK(rb.flaggedFiles.contains(QStringLiteral("run.bat")), "script flagged");
    wb.report = rb; CHECK(!wb.canApply(), "blocked project cannot apply");

    const QString web = QDir(root).filePath("web_net");
    writeFile(QDir(web).filePath("index.html"), QByteArray("<html><script>fetch('https://cdn.example.com/a.js')</script></html>"));
    WallpaperItem wn; wn.key = "wn"; wn.kind = WallpaperKind::Web; wn.targetPath = web; wn.scanRoot = web;
    ScanReport rn = SecurityScanner::staticScan(wn);
    CHECK(rn.level == ScanLevel::Caution, "external URL is caution");
    wn.report = rn; CHECK(wn.canApply(), "caution web remains applicable");

    const QString suspicious = QDir(root).filePath("web_susp");
    writeFile(QDir(suspicious).filePath("main.js"), QByteArray("let x = new ActiveXObject('WScript.Shell'); powershell.exe -enc AAA"));
    WallpaperItem ws; ws.key = "ws"; ws.kind = WallpaperKind::Web; ws.targetPath = suspicious; ws.scanRoot = suspicious;
    ScanReport rw = SecurityScanner::staticScan(ws);
    CHECK(rw.level == ScanLevel::Caution, "sandboxed suspicious script is caution");
    bool sawShell = false; for (const Finding &f : rw.findings) sawShell |= f.title.contains(QStringLiteral("Shell"));
    CHECK(sawShell, "shell indicator found");

    const QString app = QDir(root).filePath("app_wallpaper");
    writeFile(QDir(app).filePath("project.json"), QByteArray("{\"title\":\"App\",\"type\":\"application\",\"file\":\"payload.exe\"}"));
    writeFile(QDir(app).filePath("payload.exe"), peBytes());
    WallpaperItem wa; wa.key = "wa"; wa.kind = WallpaperKind::Application; wa.targetPath = app; wa.scanRoot = app;
    ScanReport ra = SecurityScanner::staticScan(wa);
    CHECK(ra.level == ScanLevel::Blocked, "application blocked");
    CHECK(ra.flaggedFiles.contains(QStringLiteral("payload.exe")), "exe flagged");
    wa.report = ra; CHECK(!wa.canApply(), "application cannot apply");
}

static void testImporter() {
    QTemporaryDir tmp; CHECK(tmp.isValid(), "importer temp dir");
    const QString root = tmp.path();
    const QString workshop = QDir(root).filePath("workshop");
    auto makeProject = [&](const QString &id, const QByteArray &json, const QStringList &files) {
        const QString dir = QDir(workshop).filePath(id);
        writeFile(QDir(dir).filePath("project.json"), json);
        for (const QString &f : files) writeFile(QDir(dir).filePath(f), QByteArray("data"));
        return dir;
    };
    makeProject("100", "{\"title\":\"  Rain   Scene \",\"type\":\"scene\",\"file\":\"scene.json\",\"preview\":\"preview.jpg\"}", {"scene.json", "scene.pkg", "preview.jpg"});
    makeProject("200", "{\"title\":\"Clip\",\"type\":\"Video\",\"file\":\"main.mp4\",\"preview\":\"preview.gif\"}", {"main.mp4", "preview.gif"});
    makeProject("300", "{\"title\":\"Site\",\"type\":\"web\",\"file\":\"index.html\"}", {"index.html", "preview.png"});
    makeProject("400", "{\"title\":\"AppWall\",\"type\":\"application\",\"file\":\"tool.exe\"}", {"tool.exe"});
    makeProject("500", "{\"title\":\"Legacy\"}", {"poster.jpg", "preview.png"});
    makeProject("600", "{\"title\":\"Escape\",\"type\":\"web\",\"file\":\"../outside.html\",\"preview\":\"../outside.jpg\"}", {"index.html"});
    makeProject("290", "{\"title\":\"Base Scene\",\"type\":\"scene\",\"file\":\"scene.json\"}", {"scene.json", "scene.pkg", "preview.jpg"});
    makeProject("291", "{\"title\":\"Preset Scene\",\"dependency\":\"290\",\"preset\":{\"_1\":\"x\"},\"preview\":\"preview.jpg\"}", {"preview.jpg"});
    QDir(workshop).mkpath("700"); // no project.json -> skipped
    ImportResult res = importSteamWorkshop({workshop});
    CHECK(res.items.size() == 8, "eight workshop projects imported");
    CHECK(res.skipped == 1, "missing manifest skipped");
    QHash<QString, WallpaperItem> byId; for (const auto &i : res.items) byId[i.workshopId] = i;
    CHECK(byId["100"].kind == WallpaperKind::Scene, "scene detected");
    CHECK(byId["100"].title == QStringLiteral("Rain Scene"), "title simplified");
    CHECK(byId["100"].key == QStringLiteral("steam:100"), "steam key");
    CHECK(byId["100"].previewPath.endsWith(QStringLiteral("preview.jpg")), "explicit preview");
    CHECK(byId["200"].kind == WallpaperKind::Video, "video detected");
    CHECK(byId["200"].previewPath.endsWith(QStringLiteral("preview.gif")), "gif preview");
    CHECK(byId["300"].kind == WallpaperKind::Web, "web detected");
    CHECK(byId["300"].previewPath.endsWith(QStringLiteral("preview.png")), "fallback preview");
    CHECK(byId["400"].kind == WallpaperKind::Application, "application detected");
    CHECK(byId["500"].kind == WallpaperKind::Image, "legacy inferred image");
    CHECK(byId["500"].targetPath == QDir(workshop).filePath("500"), "target is project dir");
    CHECK(byId["600"].previewPath.isEmpty(), "preview traversal rejected");
    CHECK(byId["600"].kind == WallpaperKind::Web, "type still from manifest");
    CHECK(byId["291"].kind == WallpaperKind::Scene, "preset inherits base kind");
    CHECK(byId["291"].targetPath.endsWith(QStringLiteral("291")), "preset target remains preset dir");
    CHECK(byId["291"].scanRoot.endsWith(QStringLiteral("290")), "preset scans base dir");
    CHECK(byId["291"].extraScanRoots.size() == 1 && byId["291"].extraScanRoots[0].endsWith(QStringLiteral("291")), "preset dir scanned as extra");
    {
        WallpaperItem preset = byId["291"];
        preset.report = SecurityScanner::staticScan(preset);
        CHECK(preset.report.level == ScanLevel::Caution, "preset overlay is caution, not blocked");
        CHECK(preset.canApply(), "caution preset can still be applied");
        bool sawPresetNote = false;
        for (const Finding &f : preset.report.findings) sawPresetNote |= f.title.contains(QStringLiteral("预设"));
        CHECK(sawPresetNote, "preset caveat finding present");
        CHECK(preset.report.filesScanned >= 4, "preset scan covers base and preset dirs");
    }

    // Wallpaper Engine installed cache: only status=installed entries are eligible; numeric, string
    // and path-derived workshop ids are supported.
    {
        const QString cache = QDir(root).filePath("workshopcache.json");
        writeFile(cache, QByteArray(R"JSON({"version":2,"wallpapers":[{"workshopid":100,"status":"installed"},{"workshopid":"200","status":"installed"},{"workshopid":300,"status":"uninstalled"},{"file":"D:/somewhere/431960/400/scene.pkg","status":"installed"},{"workshopid":401,"status":"installed","file":"D:/somewhere/431960/401/scene.pkg"}]})JSON"));
        QSet<QString> installed;
        QString cacheError;
        CHECK(readInstalledWorkshopCache(cache, &installed, &cacheError), "installed cache parsed");
        CHECK(installed.size() == 4 && installed.contains("100") && installed.contains("200") && installed.contains("400") && installed.contains("401") && !installed.contains("300"), "installed cache keeps only installed ids");
        QSet<QString> keep; keep << "100" << "200" << "999";
        ImportResult fr = importSteamWorkshop({workshop}, &keep);
        CHECK(fr.items.size() == 2, "installed filter keeps only selected projects");
        CHECK(fr.filteredOut == 7, "installed filter accounts for every other dir");
        CHECK(fr.skipped == 0, "filtered dirs are not counted as invalid");
        bool onlyExpected = true;
        for (const auto &i : fr.items) onlyExpected &= (i.workshopId == "100" || i.workshopId == "200");
        CHECK(onlyExpected, "filtered items match the installed ids");
        QSet<QString> bad;
        const QString badCache = QDir(root).filePath("bad_cache.json");
        writeFile(badCache, QByteArray("{not json"));
        CHECK(!readInstalledWorkshopCache(badCache, &bad, &cacheError) && bad.isEmpty(), "broken cache rejected and cleared");
        CHECK(!readInstalledWorkshopCache(QDir(root).filePath("missing_cache.json"), &bad, &cacheError), "missing cache rejected");
    }

    // Local import: single and directory.
    const QString localPng = QDir(root).filePath("local_cat.png");
    writeFile(localPng, QByteArray("\x89PNG\r\n\x1a\n", 8));
    const QString localHtml = QDir(root).filePath("local_site/index.html");
    writeFile(localHtml, QByteArray("<html></html>"));
    ImportResult lr = importLocalPaths({localPng, QDir(root).filePath("local_site")});
    CHECK(lr.items.size() == 2, "two local items imported");
    CHECK(lr.items[0].kind == WallpaperKind::Image && lr.items[0].source == "local" && lr.items[0].previewPath == localPng, "local image fields");
    CHECK(lr.items[1].kind == WallpaperKind::Web && lr.items[1].title == QStringLiteral("local_site"), "local web folder inferred");
}

static void testStore() {
    QTemporaryDir tmp; CHECK(tmp.isValid(), "store temp dir");
    AppStore store(QDir(tmp.path()).filePath("data"));
    AppSettings s; s.intervalMinutes = 17; s.shuffle = false; s.autoRotate = false; s.pauseOnFullscreen = false; s.playbackEnabled = false; s.closeToTray = false; s.activeKey = "steam:100";
    QString err; CHECK(store.saveSettings(s, &err), "save settings");
    WallpaperItem i; i.key = "steam:100"; i.title = "T"; i.kind = WallpaperKind::Video; i.source = "steam"; i.targetPath = "C:/x"; i.report.level = ScanLevel::Caution; i.report.score = 15; i.report.findings.append(Finding{"warn","w","d","f"}); i.report.defender = DefenderState::Clean;
    CHECK(store.saveLibrary({i}, &err), "save library");
    CHECK(store.saveScanReport({i}, &err), "save scan report");
    LoadResult lr = store.load();
    CHECK(lr.settings.intervalMinutes == 17 && !lr.settings.shuffle && !lr.settings.autoRotate && !lr.settings.pauseOnFullscreen && !lr.settings.playbackEnabled && !lr.settings.closeToTray && lr.settings.activeKey == "steam:100", "settings roundtrip");
    CHECK(lr.library.size() == 1 && lr.library[0].kind == WallpaperKind::Video && lr.library[0].report.level == ScanLevel::Caution && lr.library[0].report.defender == DefenderState::Clean, "library roundtrip");
    CHECK(lr.library.size() == 1 && lr.library[0].report.findings.size() == 1, "finding roundtrip");
    CHECK(QFileInfo::exists(store.scanReportPath()), "scan report written");
}

static void testAutoStart() {
    const QString spaced = autoStartCommand(QStringLiteral("C:/Program Files/LumaWall/LumaWall.exe"));
    CHECK(!spaced.isEmpty() && spaced.endsWith(QStringLiteral("\" --autostart")), "autostart command quotes exe and appends --autostart");
    CHECK(autoStartCommand(QString()).isEmpty(), "empty exe path yields no autostart command");
#ifdef Q_OS_WIN
    CHECK(spaced == QStringLiteral("\"C:\\Program Files\\LumaWall\\LumaWall.exe\" --autostart"), "autostart command uses native separators");
    const QString valueName = QStringLiteral("LumaWallUnitTest-%1").arg(QCoreApplication::applicationPid());
    QString err;
    const QString exe = QCoreApplication::applicationFilePath();
    CHECK(setAutoStartEnabled(true, exe, &err, valueName), "temporary autostart value written");
    CHECK(autoStartEnabled(valueName), "temporary autostart value detected");
    QSettings reg(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"), QSettings::NativeFormat);
    CHECK(reg.value(valueName).toString() == autoStartCommand(exe), "registry command matches exe + --autostart");
    CHECK(setAutoStartEnabled(false, QString(), &err, valueName), "temporary autostart value removed");
    CHECK(!autoStartEnabled(valueName), "temporary autostart value gone");
#endif
}

static void realInventory() {
    ImportResult res = importSteamWorkshop();
    std::wcout << L"Steam libraries: " << res.libraries.join(QStringLiteral(" ; ")).toStdWString() << L"\n";
    std::wcout << L"Workshop roots: " << res.workshopRoots.join(QStringLiteral(" ; ")).toStdWString() << L"\n";
    std::wcout << L"Imported " << res.items.size() << L" items, skipped " << res.skipped << L"\n";
    QMap<QString,int> kinds; QMap<QString,int> levels; int blocked=0, caution=0; QList<WallpaperItem> scanned;
    for (WallpaperItem i : res.items) {
        i.report = SecurityScanner::staticScan(i);
        scanned << i;
        kinds[kindKey(i.kind)]++; levels[scanLevelKey(i.report.level)]++;
        if (i.report.level == ScanLevel::Blocked) ++blocked;
        if (i.report.level == ScanLevel::Caution) { ++caution; std::wcout << L"  caution " << i.workshopId.toStdWString() << L" " << i.title.toStdWString() << L"\n"; for (const Finding &f : i.report.findings) if (f.severity == "danger" || f.severity == "warn") std::wcout << L"    - " << f.title.toStdWString() << L" | " << f.file.toStdWString() << L"\n"; }
        if (i.report.level == ScanLevel::Blocked) { std::wcout << L"  BLOCKED " << i.workshopId.toStdWString() << L" " << i.title.toStdWString() << L"\n"; }
    }
    std::wcout << L"Kinds:"; for (auto it=kinds.begin(); it!=kinds.end(); ++it) std::wcout << L" " << it.key().toStdWString() << L"=" << it.value(); std::wcout << L"\n";
    std::wcout << L"Levels:"; for (auto it=levels.begin(); it!=levels.end(); ++it) std::wcout << L" " << it.key().toStdWString() << L"=" << it.value(); std::wcout << L"\n";
    AppStore store(QDir::temp().filePath(QStringLiteral("lumawall-inventory")));
    store.saveLibrary(scanned); store.saveScanReport(scanned);
    std::wcout << L"Report: " << store.scanReportPath().toStdWString() << L"\n";
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const QStringList args = app.arguments();
    if (args.contains(QStringLiteral("--real-inventory"))) { realInventory(); return 0; }
    QTextStream out(stdout);
    testRotation(); out << "rotation done\n" << Qt::flush;
    testWorkerArguments(); out << "worker args done\n" << Qt::flush;
    testSceneTextCompat(); out << "scene text compat done\n" << Qt::flush;
    testStaticScanner(); out << "scanner done\n" << Qt::flush;
    testImporter(); out << "importer done\n" << Qt::flush;
    testStore(); out << "store done\n" << Qt::flush;
    testAutoStart(); out << "autostart done\n" << Qt::flush;
    out << (g_failures == 0 ? "ALL TESTS PASSED" : "TESTS FAILED") << " checks=" << g_checks << " failures=" << g_failures << Qt::endl;
    return g_failures == 0 ? 0 : 1;
}
