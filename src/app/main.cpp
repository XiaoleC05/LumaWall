#include "mainwindow.h"
#include "theme.h"
#include "uiwidgets.h"
#include "core/settings.h"

#include <QApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QLocalServer>
#include <QLocalSocket>
#include <QMessageBox>
#include <QMetaObject>
#include <QPushButton>
#include <QStandardPaths>
#include <QStringList>
#include <QSystemTrayIcon>
#include <QTimer>
#include <functional>
#include <memory>

static QString argValue(const QStringList &args, const QString &flag) {
    const int i = args.indexOf(flag);
    return (i >= 0 && i + 1 < args.size()) ? args.at(i + 1) : QString();
}

// Developer benchmark: drives real slots on the shown window and reports timings as JSON.
static void runUiBenchmark(MainWindow &window, QApplication &app, const QString &outPath) {
    QTimer::singleShot(600, &window, [&window, &app, outPath]() {
        auto settle = [&window]() {
            for (int i = 0; i < 3; ++i) {
                QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
                QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            }
        };
        auto search = [&window](const QString &text) {
            QMetaObject::invokeMethod(&window, "onSearchChanged", Q_ARG(QString, text));
        };
        auto summarize = [](QList<double> values, const QString &prefix, QJsonObject &out) {
            if (values.isEmpty()) return;
            double total = 0, worst = 0;
            for (double v : values) { total += v; worst = qMax(worst, v); }
            out.insert(prefix + QStringLiteral("_avg_ms"), total / values.size());
            out.insert(prefix + QStringLiteral("_max_ms"), worst);
            out.insert(prefix + QStringLiteral("_runs"), values.size());
        };
        settle();
        search(QStringLiteral("warm")); settle();
        search(QString()); settle();

        QJsonObject out;
        QList<double> searchMs;
        QList<double> searchSlotMs;
        const QStringList queries{QStringLiteral("2"), QStringLiteral("20"), QStringLiteral("207"), QStringLiteral("2077"), QString(),
                                  QStringLiteral("天"), QStringLiteral("天气"), QStringLiteral("天气之子"), QString(),
                                  QStringLiteral("4"), QStringLiteral("4K"), QStringLiteral("4K "), QString(),
                                  QStringLiteral("the"), QStringLiteral("the "), QString(),
                                  QStringLiteral("夏"), QStringLiteral("夏日"), QStringLiteral("夏 seaside"), QString()};
        for (const QString &q : queries) {
            QElapsedTimer t; t.start();
            search(q);
            const double slotMs = t.nsecsElapsed() / 1e6;
            settle();
            searchSlotMs.append(slotMs);
            searchMs.append(t.nsecsElapsed() / 1e6);
        }
        summarize(searchMs, QStringLiteral("search"), out);
        summarize(searchSlotMs, QStringLiteral("search_slot"), out);

        QList<double> filterMs;
        QList<double> filterSlotMs;
        for (int id : {1, 2, 3, 4, 5, 0}) {
            QElapsedTimer t; t.start();
            QMetaObject::invokeMethod(&window, "onFilterChanged", Q_ARG(int, id));
            const double slotMs = t.nsecsElapsed() / 1e6;
            settle();
            filterSlotMs.append(slotMs);
            filterMs.append(t.nsecsElapsed() / 1e6);
        }
        summarize(filterMs, QStringLiteral("filter"), out);
        summarize(filterSlotMs, QStringLiteral("filter_slot"), out);

        QList<double> selectMs;
        int selected = 0;
        const QList<WallpaperCard *> cards = window.findChildren<WallpaperCard *>();
        for (WallpaperCard *card : cards) {
            if (selected >= 8) break;
            if (!card->isVisibleTo(&window)) continue;
            QElapsedTimer t; t.start();
            QMetaObject::invokeMethod(&window, "onCardClicked", Q_ARG(QString, card->key()));
            settle();
            selectMs.append(t.nsecsElapsed() / 1e6);
            ++selected;
        }
        summarize(selectMs, QStringLiteral("select"), out);

        QMetaObject::invokeMethod(&window, "onMemoryTick");
        QList<double> memoryMs;
        for (int i = 0; i < 10; ++i) {
            QElapsedTimer t; t.start();
            QMetaObject::invokeMethod(&window, "onMemoryTick");
            memoryMs.append(t.nsecsElapsed() / 1e6);
        }
        summarize(memoryMs, QStringLiteral("memory_tick"), out);

        QFile f(outPath);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            f.write(QJsonDocument(out).toJson(QJsonDocument::Indented));
            f.close();
        }
        QTimer::singleShot(0, &app, &QCoreApplication::quit);
    });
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

static QString singleInstanceName(const QString &dataDir) {
    const QString key = QDir::cleanPath(QFileInfo(dataDir).absoluteFilePath()).toCaseFolded();
    const QByteArray digest = QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha1).toHex().left(16);
    return QStringLiteral("LumaWall-") + QString::fromLatin1(digest);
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
    const bool autoQuit = args.contains(QStringLiteral("--auto-quit"));
    const bool autoTrayCycle = args.contains(QStringLiteral("--auto-tray-cycle"));
    const QString autoSearch = argValue(args, QStringLiteral("--auto-search"));
    const QString autoToggle = argValue(args, QStringLiteral("--auto-toggle"));
    const int autoNextDelay = argValue(args, QStringLiteral("--auto-next-delay")).toInt();
    if (exitAfter > 0) QTimer::singleShot(exitAfter, &app, &QCoreApplication::quit);
    const bool hasAction = autoImport || !autoKey.isEmpty() || autoApply || autoDefender || autoNext || autoPause || autoQuit || autoTrayCycle || !autoSearch.isEmpty() || !autoToggle.isEmpty();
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
    if (autoTrayCycle) {
        const QString cycleSearch = argValue(args, QStringLiteral("--auto-search"));
        QTimer::singleShot(500, &window, [&window, cycleSearch, finish]() {
            if (!cycleSearch.isEmpty()) {
                if (auto *edit = window.findChild<QLineEdit *>(QStringLiteral("searchEdit"))) edit->setText(cycleSearch);
            }
            QTimer::singleShot(500, &window, [&window, finish]() {
                window.close();
                QTimer::singleShot(500, &window, [&window, finish]() {
                    window.showAndActivate();
                    QTimer::singleShot(1400, &window, finish);
                });
            });
        });
        return;
    }
    *next = [&, autoKey, autoApply, autoDefender, autoNext, autoPause, autoQuit, autoSearch, autoToggle, autoNextDelay, finish, beginDefenderPoll]() {
        if (!autoKey.isEmpty()) QMetaObject::invokeMethod(&window, "onCardClicked", Q_ARG(QString, autoKey));
        if (autoQuit) {
            QTimer::singleShot(350, &window, [&window]() { window.quitApplication(); });
            return;
        }
        if (!autoToggle.isEmpty()) {
            QTimer::singleShot(300, &window, [&window, autoToggle, finish]() {
                const QList<ToggleSwitch *> toggles = window.findChildren<ToggleSwitch *>();
                for (ToggleSwitch *toggle : toggles) {
                    if (toggle->objectName() == autoToggle) { toggle->click(); break; }
                }
                QTimer::singleShot(600, &window, finish);
            });
            return;
        }
        if (!autoSearch.isEmpty()) {
            QTimer::singleShot(350, &window, [&window, autoSearch, finish]() {
                if (auto *edit = window.findChild<QLineEdit *>(QStringLiteral("searchEdit"))) edit->setText(autoSearch);
                else QMetaObject::invokeMethod(&window, "onSearchChanged", Q_ARG(QString, autoSearch));
                QTimer::singleShot(900, &window, finish);
            });
            return;
        }
        if (autoNext) {
            // Optional delay lets automated checks wait until the current wallpaper has painted
            // its first frame before exercising a real visible hotswap.
            QTimer::singleShot(autoNextDelay > 0 ? autoNextDelay : 350, &window, [&window, finish]() {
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
    QCoreApplication::setApplicationVersion(QStringLiteral("1.1.1"));
    QCoreApplication::setOrganizationName(QStringLiteral("LumaWall"));
    Theme::apply(app);

    const QStringList args = app.arguments();
    if (args.contains(QStringLiteral("--version"))) {
        QMessageBox::information(nullptr, QStringLiteral("LumaWall"), QStringLiteral("LumaWall 1.1.1"));
        return 0;
    }
    const QString dataDir = argValue(args, QStringLiteral("--data-dir")).isEmpty()
        ? lw::defaultDataDir() : QDir::cleanPath(argValue(args, QStringLiteral("--data-dir")));
    const QString engineDir = locateEngineDir(argValue(args, QStringLiteral("--engine-dir")));

    const bool startHidden = (args.contains(QStringLiteral("--autostart")) || args.contains(QStringLiteral("--tray")))
        && QSystemTrayIcon::isSystemTrayAvailable();

    // One process per data directory: a second launch wakes the existing window instead of
    // duplicating the tray icon and playback worker. --autostart never steals focus.
    const QString instanceName = singleInstanceName(dataDir);
    QLocalSocket probe;
    probe.connectToServer(instanceName);
    if (probe.waitForConnected(300)) {
        probe.write(startHidden ? "autostart\n" : "show\n");
        probe.waitForBytesWritten(500);
        probe.disconnectFromServer();
        return 0;
    }
    QLocalServer server;
    QLocalServer::removeServer(instanceName);
    const bool serverListening = server.listen(instanceName);

    QApplication::setQuitOnLastWindowClosed(false);
    MainWindow window(dataDir, engineDir);
    if (serverListening) {
        auto handleRequest = [&window](QLocalSocket *socket) {
            const QByteArray request = socket->readAll();
            if (request.contains("show")) window.showAndActivate();
        };
        QObject::connect(&server, &QLocalServer::newConnection, &window, [&server, &window, handleRequest]() {
            while (QLocalSocket *socket = server.nextPendingConnection()) {
                QObject::connect(socket, &QLocalSocket::readyRead, &window, [socket, handleRequest]() {
                    handleRequest(socket);
                    socket->disconnectFromServer();
                });
                QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
                if (socket->bytesAvailable() > 0) handleRequest(socket);
            }
        });
    }
    if (!startHidden) window.showAndActivate();
    const QString benchPath = argValue(args, QStringLiteral("--bench-ui"));
    if (!benchPath.isEmpty()) {
        runUiBenchmark(window, app, benchPath);
        return app.exec();
    }
    runAutomation(window, app, args);
    return app.exec();
}
