#pragma once

#include "core/models.h"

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
    QString lastOutput() const { return m_tail; }

signals:
    void started();
    void failed(const QString &reason);
    void unexpectedExit(const QString &reason);

private:
    void onReadyRead();
    void onFinished(int exitCode, QProcess::ExitStatus status);
    void onError(QProcess::ProcessError error);
    void appendLog(const QString &text);
    void attachJob();
    void closeJob();
    static bool sendGracefulBreak(qint64 pid);
    static void refreshDesktop();

    QString m_engineDir;
    QString m_logDir;
    QProcess *m_proc = nullptr;
    void *m_job = nullptr;
    bool m_stopping = false;
    bool m_failed = false;
    QString m_tail;
    QString m_logFile;
    qint64 m_pid = 0;
};

} // namespace lw
