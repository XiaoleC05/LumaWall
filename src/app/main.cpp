#include "mainwindow.h"
#include "theme.h"
#include "uiwidgets.h"
#include "core/settings.h"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QFontDatabase>
#include <QMessageBox>
#include <QMetaObject>
#include <QPushButton>
#include <QStandardPaths>
#include <QStringList>
#include <QTimer>
#include <functional>
#include <memory>

static QString argValue(const QStringList &args, const QString &flag) {
    const int i = args.indexOf(flag);
    return (i >= 0 && i + 1 < args.size()) ? args.at(i + 1) : QString();
}

static QString locateEngineDir(const QString &explicitDir) {
    QStringList candidates;
    if (!explicitDir.isEmpty()) candidates << explicitDir;
    const QString env = qEnvironmentVariable("LUMAWALL_ENGINE_DIR");
    if (!env.isEmpty()) candidates << env;
    const QDir appDir(QCoreApplication::applicationDirPath());
    candidates << appDir.filePath(QStringLiteral("engine"));
    candidates << appDir.filePath(QStringLiteral("../engine"));
    candidates << appDir.filePath(QStringLiteral("../third_party/frame-rust/bin"));
    candidates << appDir.filePath(QStringLiteral("../frame-rust/bin"));
#ifdef LUMAWALL_SOURCE_DIR
    candidates << QDir(QStringLiteral(LUMAWALL_SOURCE_DIR)).filePath(QStringLiteral("third_party/frame-rust/bin"));
#endif
    for (const QString &c : candidates) {
        if (c.isEmpty()) continue;
        const QDir d(c);
        if (QFileInfo(d.filePath(QStringLiteral("frame-tools.exe"))).isFile()) return d.absolutePath();
    }
    return candidates.isEmpty() ? QString() : QDir(candidates.first()).absolutePath();
}

// Developer automation: invokes the same controller slots as real clicks; grabs only this window.
static void runAutomation(MainWindow &window, QApplication &app, const QStringList &args) {
    const QString capturePath = argValue(args, QStringLiteral("--capture"));
    const int captureDelay = argValue(args, QStringLiteral("--capture-delay")).toInt();
    const int exitAfter = argValue(args, QStringLiteral("--exit-after")).toInt();
    const bool autoImport = args.contains(QStringLiteral("--auto-import"));
    const QString autoKey = argValue(args, QStringLiteral("--auto-key"));
    const bool autoApply = args.contains(QStringLiteral("--auto-apply"));
    const bool autoDefender = args.contains(QStringLiteral("--auto-defender"));
    const bool autoNext = args.contains(QStringLiteral("--auto-next"));
    const bool autoPause = args.contains(QStringLiteral("--auto-pause"));
    if (exitAfter > 0) QTimer::singleShot(exitAfter, &app, &QCoreApplication::quit);
    const bool hasAction = autoImport || !autoKey.isEmpty() || autoApply || autoDefender || autoNext || autoPause;
    if (capturePath.isEmpty() && !hasAction) return;

    auto overlay = [&window]() -> BusyOverlay * { return window.findChild<BusyOverlay *>(); };
    auto finish = [&, capturePath, captureDelay]() {
        QTimer::singleShot(qMax(300, captureDelay), &window, [&, capturePath]() {
            if (!capturePath.isEmpty()) {
                const QPixmap pm = window.grab();
                QDir().mkpath(QFileInfo(capturePath).absolutePath());
                pm.save(capturePath, "PNG");
                QTimer::singleShot(160, &app, &QCoreApplication::quit);
            }
        });
    };
    auto beginDefenderPoll = [&]() {
        QMetaObject::invokeMethod(&window, "onDefenderScan");
        auto *btn = window.findChild<QPushButton *>(QStringLiteral("defenderButton"));
        auto *poll = new QTimer(&window);
        auto *started = new QElapsedTimer(); started->start();
        QObject::connect(poll, &QTimer::timeout, &window, [btn, poll, started, finish]() {
            if ((btn && !btn->text().contains(QStringLiteral("复核中"))) || started->elapsed() > 60000) {
                poll->stop(); poll->deleteLater(); delete started; finish();
            }
        });
        poll->start(200);
    };
    auto next = std::make_shared<std::function<void()>>();
    *next = [&, autoKey, autoApply, autoDefender, autoNext, autoPause, finish, beginDefenderPoll]() {
        if (!autoKey.isEmpty()) QMetaObject::invokeMethod(&window, "onCardClicked", Q_ARG(QString, autoKey));
        if (autoNext) {
            QTimer::singleShot(350, &window, [&window, finish]() {
                QMetaObject::invokeMethod(&window, "onNextClicked");
                QTimer::singleShot(2400, &window, finish);
            });
            return;
        }
        if (autoPause) {
            QTimer::singleShot(350, &window, [&window, finish]() {
                QMetaObject::invokeMethod(&window, "onPlaybackToggled", Q_ARG(bool, false));
                QTimer::singleShot(1500, &window, finish);
            });
            return;
        }
        if (autoApply) {
            QTimer::singleShot(200, &window, [&window, autoDefender, finish, beginDefenderPoll]() {
                QMetaObject::invokeMethod(&window, "onApplyClicked");
                if (autoDefender) QTimer::singleShot(450, &window, beginDefenderPoll);
                else QTimer::singleShot(1800, &window, finish);
            });
            return;
        }
        if (autoDefender) { QTimer::singleShot(200, &window, beginDefenderPoll); return; }
        finish();
    };

    QTimer::singleShot(500, &window, [&, autoImport, next, overlay]() {
        if (!autoImport) { (*next)(); return; }
        QMetaObject::invokeMethod(&window, "onImportSteam");
        auto *poll = new QTimer(&window);
        auto *started = new QElapsedTimer(); started->start();
        QObject::connect(poll, &QTimer::timeout, &window, [poll, started, overlay, next]() {
            BusyOverlay *ov = overlay();
            const bool done = (!ov || !ov->isVisible()) && started->elapsed() > 500;
            if (done || started->elapsed() > 90000) {
                poll->stop(); poll->deleteLater(); delete started;
                QTimer::singleShot(300, QCoreApplication::instance(), [next]() { (*next)(); });
            }
        });
        poll->start(200);
    });
}

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("LumaWall"));
    QCoreApplication::setApplicationVersion(QStringLiteral("1.0.0"));
    QCoreApplication::setOrganizationName(QStringLiteral("LumaWall"));
    Theme::apply(app);

    const QStringList args = app.arguments();
    if (args.contains(QStringLiteral("--version"))) {
        QMessageBox::information(nullptr, QStringLiteral("LumaWall"), QStringLiteral("LumaWall 1.0.0"));
        return 0;
    }
    const QString dataDir = argValue(args, QStringLiteral("--data-dir")).isEmpty()
        ? lw::defaultDataDir() : QDir::cleanPath(argValue(args, QStringLiteral("--data-dir")));
    const QString engineDir = locateEngineDir(argValue(args, QStringLiteral("--engine-dir")));

    MainWindow window(dataDir, engineDir);
    window.show();
    runAutomation(window, app, args);
    return app.exec();
}
