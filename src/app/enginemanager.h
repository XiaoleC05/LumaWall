#pragma once

#include "core/models.h"

#include <QList>
#include <QObject>
#include <QProcess>
#include <QString>

namespace lw {

struct ProcessMemoryUsage {
    quint64 selfPrivateWorkingSet = 0;
    quint64 workerTreePrivateWorkingSet = 0;
};
// One system process snapshot yields both the LumaWall UI footprint and the
// worker process tree footprint. workerPid == 0 skips the tree lookup.
ProcessMemoryUsage sampleProcessMemory(quint64 selfPid, quint64 workerPid = 0);
// True when the foreground window is another process covering its entire monitor.
bool foregroundIsFullscreen(quint32 *pidOut = nullptr);

// Owns hidden frame-tools workers. A replacement worker is launched hidden with a named
// ready event and the old wallpaper stays visible until the first frame is ready; retirement
// is asynchronous so switching never blocks the UI thread or exposes the Windows wallpaper.
class EngineManager : public QObject {
    Q_OBJECT
public:
    explicit EngineManager(const QString &engineDir, const QString &logDir, QObject *parent = nullptr);
    ~EngineManager() override;

    QString engineDir() const { return m_engineDir; }
    QString workerPath() const;
    QString libmpvPath() const;
    bool workerAvailable(QString *why = nullptr) const;

    void start(const WallpaperItem &item, int fps = 30);
    void stop(bool restoreHost = true);
    bool isActive() const;
    qint64 workerPid() const;
    // Key of the wallpaper currently visible on the desktop (not a pending replacement).
    QString activeKey() const;
    QString lastOutput() const { return m_tail; }

signals:
    void started();
    void failed(const QString &reason);
    void unexpectedExit(const QString &reason);

private:
    struct Worker;

    Worker *createWorker(const WallpaperItem &item, int fps);
    void launchPreparedWorker(const WallpaperItem &item, int fps, const QString &stagedPath);
    void promoteWorker(Worker *worker);
    void cancelWorker(Worker *worker);
    void retireWorker(Worker *worker, bool restoreOnHardKill);
    void onWorkerStarted(Worker *worker);
    void onWorkerReady(Worker *worker);
    void onWorkerReadyTimeout(Worker *worker);
    void onWorkerStopTimeout(Worker *worker);
    void onWorkerReadyRead(Worker *worker);
    void onWorkerFinished(Worker *worker, int exitCode, QProcess::ExitStatus status);
    void onWorkerError(Worker *worker, QProcess::ProcessError error);
    void closeWorkerReadyEvent(Worker *worker);
    void attachJob(Worker *worker);
    void closeJob(Worker *worker);
    void shutdownAll();
    void appendLog(const QString &text);
    static bool sendGracefulBreak(qint64 pid);
    static void refreshDesktop();

    QString m_engineDir;
    QString m_logDir;
    QString m_compatDir;
    QList<Worker *> m_workers;
    Worker *m_active = nullptr;   // visible, ready worker (the one on the desktop)
    Worker *m_pending = nullptr;  // newest launch request, not yet ready
    QString m_tail;
    QString m_logFile;
    quint64 m_readyEventSeq = 0;
    quint64 m_launchSeq = 0;
    bool m_shuttingDown = false;
};

} // namespace lw
