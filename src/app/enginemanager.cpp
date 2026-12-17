#include "enginemanager.h"
#include "core/workerarguments.h"
#include "core/scenecompat.h"

#include <QCoreApplication>
#include <QByteArray>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QPointer>
#include <QSet>
#include <QTextStream>
#include <QTimer>
#include <QVector>
#include <QtConcurrent>
#include <cstring>

#ifdef Q_OS_WIN
#include <QWinEventNotifier>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dwmapi.h>
#include <psapi.h>
#include <shellapi.h>
#endif

namespace lw {

#ifdef Q_OS_WIN
typedef LONG (WINAPI *NtQuerySystemInformationFn)(ULONG, PVOID, ULONG, PULONG);
struct SystemProcessInfoLite {
    ULONG NextEntryOffset;
    ULONG NumberOfThreads;
    LARGE_INTEGER WorkingSetPrivateSize;
};
namespace {
struct ProcessEntry {
    quint64 pid = 0;
    quint64 parent = 0;
    quint64 privateWs = 0;
};

QVector<ProcessEntry> snapshotProcesses() {
    QVector<ProcessEntry> entries;
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (!ntdll) return entries;
    auto query = reinterpret_cast<NtQuerySystemInformationFn>(reinterpret_cast<void *>(GetProcAddress(ntdll, "NtQuerySystemInformation")));
    if (!query) return entries;
    constexpr ULONG kSystemProcessInformation = 5;
    ULONG needed = 0;
    query(kSystemProcessInformation, nullptr, 0, &needed);
    if (needed < 64 * 1024) needed = 1024 * 1024;
    QByteArray buffer;
    LONG status = -1;
    for (int attempt = 0; attempt < 4; ++attempt) {
        buffer.resize(static_cast<int>(needed + 64 * 1024));
        ULONG returned = 0;
        status = query(kSystemProcessInformation, buffer.data(), static_cast<ULONG>(buffer.size()), &returned);
        if (status == 0) break;
        needed = qMax<ULONG>(needed * 2, 1024 * 1024);
    }
    if (status != 0) return entries;
    const char *p = buffer.constData();
    const char *end = p + buffer.size();
    while (p + 96 <= end) {
        const auto *info = reinterpret_cast<const SystemProcessInfoLite *>(p);
        ProcessEntry e;
        std::memcpy(&e.pid, p + 80, sizeof(e.pid));
        std::memcpy(&e.parent, p + 88, sizeof(e.parent));
        e.privateWs = static_cast<quint64>(info->WorkingSetPrivateSize.QuadPart);
        entries.append(e);
        if (info->NextEntryOffset == 0) break;
        const char *next = p + info->NextEntryOffset;
        if (next <= p || next > end) break;
        p = next;
    }
    return entries;
}

quint64 fallbackPrivateUsage(quint64 pid) {
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, static_cast<DWORD>(pid));
    if (!h) return 0;
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    pmc.cb = sizeof(pmc);
    const BOOL ok = GetProcessMemoryInfo(h, reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&pmc), sizeof(pmc));
    CloseHandle(h);
    return ok ? static_cast<quint64>(pmc.PrivateUsage) : 0;
}

QString windowProcessBaseName(DWORD pid) {
    HANDLE hp = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hp) return QString();
    wchar_t path[1024] = {0};
    DWORD len = 1024;
    const BOOL ok = QueryFullProcessImageNameW(hp, 0, path, &len);
    CloseHandle(hp);
    if (!ok) return QString();
    const QString full = QString::fromWCharArray(path, static_cast<int>(len));
    const int slash = full.lastIndexOf(QLatin1Char('\\'));
    return (slash >= 0 ? full.mid(slash + 1) : full).toLower();
}

bool isTransientCaptureProcess(const QString &exe) {
    static const QSet<QString> names = {
        QStringLiteral("snippingtool.exe"), QStringLiteral("screenclippinghost.exe"),
        QStringLiteral("snipaste.exe"), QStringLiteral("pixpin.exe"), QStringLiteral("sharex.exe"),
        QStringLiteral("greenshot.exe"), QStringLiteral("flameshot.exe"), QStringLiteral("lightshot.exe"),
        QStringLiteral("fscapture.exe"), QStringLiteral("picpick.exe"), QStringLiteral("screenshot.exe"),
        // These communication clients own the screenshot selection overlay on common CN setups.
        QStringLiteral("qq.exe"), QStringLiteral("qqbrowser.exe"), QStringLiteral("weixin.exe"),
        QStringLiteral("wechatappex.exe"), QStringLiteral("wecom.exe"), QStringLiteral("wxwork.exe"),
        QStringLiteral("tim.exe")
    };
    return names.contains(exe);
}

bool isWindowCloaked(HWND hwnd) {
    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked)))) return cloaked != 0;
    return false;
}
} // namespace
#endif

ProcessMemoryUsage sampleProcessMemory(quint64 selfPid, quint64 workerPid) {
    ProcessMemoryUsage out;
#ifdef Q_OS_WIN
    const QVector<ProcessEntry> entries = snapshotProcesses();
    if (entries.isEmpty()) {
        out.selfPrivateWorkingSet = fallbackPrivateUsage(selfPid);
        out.workerTreePrivateWorkingSet = workerPid ? fallbackPrivateUsage(workerPid) : 0;
        return out;
    }
    bool selfFound = false;
    for (const ProcessEntry &e : entries) {
        if (e.pid == selfPid) { out.selfPrivateWorkingSet = e.privateWs; selfFound = true; break; }
    }
    if (!selfFound) out.selfPrivateWorkingSet = fallbackPrivateUsage(selfPid);
    if (workerPid != 0) {
        QSet<quint64> included;
        included.insert(workerPid);
        bool changed = true;
        while (changed) {
            changed = false;
            for (const ProcessEntry &e : entries) {
                if (!included.contains(e.pid) && included.contains(e.parent)) { included.insert(e.pid); changed = true; }
            }
        }
        quint64 total = 0;
        for (const ProcessEntry &e : entries) if (included.contains(e.pid)) total += e.privateWs;
        out.workerTreePrivateWorkingSet = total;
    }
#else
    Q_UNUSED(selfPid);
    Q_UNUSED(workerPid);
#endif
    return out;
}

bool foregroundIsFullscreen(quint32 *pidOut) {
#ifdef Q_OS_WIN
    HWND fg = GetForegroundWindow();
    if (!fg || !IsWindowVisible(fg) || IsIconic(fg)) return false;
    if (isWindowCloaked(fg)) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    if (pid == 0 || pid == GetCurrentProcessId()) return false;
    wchar_t cls[128] = {0};
    GetClassNameW(fg, cls, 127);
    const QString klass = QString::fromWCharArray(cls);
    if (klass == QLatin1String("Progman") || klass == QLatin1String("WorkerW") ||
        klass == QLatin1String("Shell_TrayWnd") || klass == QLatin1String("Shell_SecondaryTrayWnd") ||
        klass == QLatin1String("ApplicationManager_DesktopShellWindow"))
        return false;
    const LONG_PTR exStyle = GetWindowLongPtrW(fg, GWL_EXSTYLE);
    const LONG_PTR style = GetWindowLongPtrW(fg, GWL_STYLE);
    // Screenshot/selection overlays are transparent, non-activating, owned tool popups. They are
    // not full-screen applications for pause purposes; treating one as such stops the worker and
    // briefly reveals the Windows wallpaper every time the user takes a screenshot.
    const bool overlayStyle = (exStyle & (WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE)) != 0;
    const bool disabled = (style & WS_DISABLED) != 0;
    const QString exe = windowProcessBaseName(pid);
    const QString lowerClass = klass.toLower();
    const bool captureClass = lowerClass.contains(QStringLiteral("screenclip"))
        || lowerClass.contains(QStringLiteral("snipping")) || lowerClass.contains(QStringLiteral("snipaste"))
        || lowerClass.contains(QStringLiteral("pixpin")) || lowerClass.contains(QStringLiteral("captureoverlay"));
    if (overlayStyle || disabled || captureClass || isTransientCaptureProcess(exe)) return false;
    RECT wr{};
    // Prefer DWM's visible frame: GetWindowRect includes invisible resize borders on maximized apps.
    if (FAILED(DwmGetWindowAttribute(fg, DWMWA_EXTENDED_FRAME_BOUNDS, &wr, sizeof(wr))) && !GetWindowRect(fg, &wr)) return false;
    HMONITOR mon = MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{}; mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi)) return false;
    const RECT &mr = mi.rcMonitor;
    const int w = wr.right - wr.left;
    const int h = wr.bottom - wr.top;
    const int mw = mr.right - mr.left;
    const int mh = mr.bottom - mr.top;
    const bool covers = wr.left <= mr.left + 1 && wr.top <= mr.top + 1 &&
                        wr.right >= mr.right - 1 && wr.bottom >= mr.bottom - 1;
    if (!covers) return false;
    // Ignore tiny or clearly non-covering windows; a real fullscreen window matches the monitor.
    if (w < mw - 2 || h < mh - 2) return false;
    if (pidOut) *pidOut = pid;
    return true;
#else
    Q_UNUSED(pidOut);
    return false;
#endif
}

namespace {

constexpr int kStopTimeoutMs = 1500;
// Long enough for cold scene/WebView2 startup on slow machines. The previous wallpaper stays
// visible throughout, and another start() supersedes this pending request immediately.
constexpr int kReadyTimeoutMs = 60000;
// frame-tools signals ready after the first rendered frame for scenes, but for video/web/image
// it signals right after creating the player/view. Keep the old wallpaper underneath a little
// longer so those first frames land before its window is retired.
constexpr int kMediaSettleMs = 350;

struct CompatPreparation {
    QString stagedPath;
    QString error;
};

QString outputDetail(const QString &tail) {
    QString detail = tail.trimmed();
    const QStringList lines = detail.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (int i = lines.size() - 1; i >= 0; --i) {
        const QString line = lines.at(i).trimmed();
        if (!line.isEmpty()) detail = line;
        if (detail.size() <= 180) break;
        detail = detail.left(179) + QStringLiteral("…");
        return detail;
    }
    if (detail.size() > 180) detail = detail.left(179) + QStringLiteral("…");
    return detail;
}

QString exitStatusName(QProcess::ExitStatus status) {
    return status == QProcess::NormalExit ? QStringLiteral("normal") : QStringLiteral("crash");
}

QString nowIso() {
    return QDateTime::currentDateTime().toString(Qt::ISODate);
}

} // namespace

struct EngineManager::Worker : QObject {
    explicit Worker(QObject *parent = nullptr) : QObject(parent) {}
    ~Worker() override {
        if (readyTimer) readyTimer->stop();
        if (stopTimer) stopTimer->stop();
#ifdef Q_OS_WIN
        if (readyNotifier) {
            readyNotifier->setEnabled(false);
            delete readyNotifier;
            readyNotifier = nullptr;
        }
        if (readyEvent) { CloseHandle(readyEvent); readyEvent = nullptr; }
        if (job) { CloseHandle(job); job = nullptr; }
#endif
    }

    QProcess *proc = nullptr;
    QTimer *readyTimer = nullptr;
    QTimer *stopTimer = nullptr;
    QTimer *settleTimer = nullptr;
    qint64 pid = 0;
    void *job = nullptr;
    bool ready = false;
    bool readySignaled = false;
    bool stopping = false;
    bool usesReadyEvent = false;
    bool restoreOnHardKill = false;
    QString key;
    QString targetPath;
    QString tail;
    QString readyEventName;
    WallpaperKind kind = WallpaperKind::Unsupported;
#ifdef Q_OS_WIN
    HANDLE readyEvent = nullptr;
    QWinEventNotifier *readyNotifier = nullptr;
#endif
};

EngineManager::EngineManager(const QString &engineDir, const QString &logDir, QObject *parent)
    : QObject(parent), m_engineDir(QDir::cleanPath(engineDir)), m_logDir(QDir::cleanPath(logDir)) {
    QDir().mkpath(m_logDir);
    m_logFile = QDir(m_logDir).filePath(QStringLiteral("engine.log"));
    m_compatDir = QDir::cleanPath(QDir(m_logDir).absoluteFilePath(QStringLiteral("../scene-compat")));
}

EngineManager::~EngineManager() {
    shutdownAll();
}

QString EngineManager::workerPath() const { return QDir(m_engineDir).filePath(QStringLiteral("frame-tools.exe")); }
QString EngineManager::libmpvPath() const { return QDir(m_engineDir).filePath(QStringLiteral("libmpv-2.dll")); }

bool EngineManager::workerAvailable(QString *why) const {
    if (!QFileInfo(workerPath()).isFile()) {
        if (why) *why = QStringLiteral("缺少播放内核：%1").arg(QDir::toNativeSeparators(workerPath()));
        return false;
    }
    if (!QFileInfo(libmpvPath()).isFile()) {
        if (why) *why = QStringLiteral("缺少视频解码组件：%1").arg(QDir::toNativeSeparators(libmpvPath()));
        return false;
    }
    return true;
}

bool EngineManager::isActive() const {
    return m_active != nullptr || (m_pending != nullptr && !m_pending->stopping);
}

qint64 EngineManager::workerPid() const {
    if (m_active && m_active->pid > 0) return m_active->pid;
    if (m_pending && !m_pending->stopping && m_pending->pid > 0) return m_pending->pid;
    return 0;
}

QString EngineManager::activeKey() const {
    return m_active ? m_active->key : QString();
}

void EngineManager::start(const WallpaperItem &item, int fps) {
    if (m_shuttingDown) return;
    // Validate the new request before touching the visible wallpaper. A bad request keeps the
    // current worker (and the desktop) untouched.
    if (!item.canApply()) {
        emit failed(QStringLiteral("安全检查未通过或类型不受支持，已拒绝启动。"));
        return;
    }
    QString why;
    if (!workerAvailable(&why)) { emit failed(why); return; }

    if (m_pending) {
        Worker *superseded = m_pending;
        m_pending = nullptr;
        appendLog(QStringLiteral("[%1] SUPERSEDED %2 pid=%3\n").arg(nowIso(), superseded->key).arg(superseded->pid));
        cancelWorker(superseded);
    }
    const quint64 seq = ++m_launchSeq;
    m_tail.clear();

    if (item.kind == WallpaperKind::Scene) {
        // Scene JSON parsing/extraction can take ~100ms on first use. Keep it off the UI thread
        // and launch the candidate later only if this request is still the newest one.
        auto *watcher = new QFutureWatcher<CompatPreparation>(this);
        connect(watcher, &QFutureWatcher<CompatPreparation>::finished, this,
                [this, watcher, item, fps, seq]() {
            const CompatPreparation out = watcher->result();
            watcher->deleteLater();
            if (m_shuttingDown || seq != m_launchSeq) return;
            if (!out.stagedPath.isEmpty()) {
                appendLog(QStringLiteral("[%1] COMPAT %2 -> %3\n").arg(nowIso(), item.key, out.stagedPath));
            } else if (!out.error.isEmpty()) {
                appendLog(QStringLiteral("[%1] COMPAT-WARN %2 %3\n").arg(nowIso(), item.key, out.error));
            }
            launchPreparedWorker(item, fps, out.stagedPath);
        });
        const QString cacheDir = m_compatDir;
        watcher->setFuture(QtConcurrent::run([item, cacheDir]() {
            CompatPreparation out;
            out.stagedPath = prepareSceneCompatibility(item, cacheDir, &out.error);
            return out;
        }));
        return;
    }
    launchPreparedWorker(item, fps, QString());
}

void EngineManager::launchPreparedWorker(const WallpaperItem &item, int fps, const QString &stagedPath) {
    if (m_shuttingDown) return;
    WallpaperItem launchItem = item;
    if (!stagedPath.isEmpty()) launchItem.targetPath = stagedPath;
    Worker *worker = createWorker(launchItem, fps);
    if (!worker) {
        emit failed(QStringLiteral("无法创建播放内核进程。"));
        return;
    }
    worker->targetPath = item.targetPath;
    // Keep m_active alive on purpose: the old wallpaper stays visible and its window stays on
    // top until this candidate reports its first frame through --ready-event.
    m_pending = worker;
    worker->proc->start();
}

EngineManager::Worker *EngineManager::createWorker(const WallpaperItem &item, int fps) {
    auto *worker = new Worker(this);
    worker->key = item.key;
    worker->targetPath = item.targetPath;
    worker->kind = item.kind;
    worker->proc = new QProcess(worker);
    worker->proc->setWorkingDirectory(m_engineDir);
    worker->proc->setProgram(workerPath());
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("PATH"), m_engineDir + QLatin1Char(';') + env.value(QStringLiteral("PATH")));
    worker->proc->setProcessEnvironment(env);
#ifdef Q_OS_WIN
    // A dedicated process group lets us deliver CTRL_BREAK to frame-tools only (never to LumaWall).
    worker->proc->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *args) {
        args->flags |= CREATE_NEW_PROCESS_GROUP | CREATE_NO_WINDOW;
    });
#endif

    QString readyEventName;
#ifdef Q_OS_WIN
    // OpenEventW is called by the worker, so the event must exist before the process starts.
    // Each attempt gets a fresh manual-reset event to avoid inheriting a stale signaled state.
    ++m_readyEventSeq;
    readyEventName = QStringLiteral("Local\\LumaWallWorkerReady.%1.%2")
                         .arg(QCoreApplication::applicationPid())
                         .arg(m_readyEventSeq);
    HANDLE ev = CreateEventW(nullptr, TRUE, FALSE, reinterpret_cast<LPCWSTR>(readyEventName.utf16()));
    if (ev) {
        worker->readyEvent = ev;
        worker->usesReadyEvent = true;
        worker->readyEventName = readyEventName;
    } else {
        appendLog(QStringLiteral("[%1] WARN ready-event creation failed error=%2\n")
                      .arg(nowIso()).arg(static_cast<qulonglong>(GetLastError())));
    }
#endif

    worker->proc->setArguments(buildWorkerArguments(item, fps, worker->usesReadyEvent ? readyEventName : QString()));

    worker->readyTimer = new QTimer(worker);
    worker->readyTimer->setSingleShot(true);
    worker->readyTimer->setInterval(kReadyTimeoutMs);
    connect(worker->readyTimer, &QTimer::timeout, this, [this, worker]() { onWorkerReadyTimeout(worker); });

    worker->stopTimer = new QTimer(worker);
    worker->stopTimer->setSingleShot(true);
    worker->stopTimer->setInterval(kStopTimeoutMs);
    connect(worker->stopTimer, &QTimer::timeout, this, [this, worker]() { onWorkerStopTimeout(worker); });

    worker->settleTimer = new QTimer(worker);
    worker->settleTimer->setSingleShot(true);
    worker->settleTimer->setInterval(kMediaSettleMs);
    connect(worker->settleTimer, &QTimer::timeout, this, [this, worker]() { promoteWorker(worker); });

    connect(worker->proc, &QProcess::started, this, [this, worker]() { onWorkerStarted(worker); });
    connect(worker->proc, &QProcess::readyReadStandardOutput, this, [this, worker]() { onWorkerReadyRead(worker); });
    connect(worker->proc, &QProcess::readyReadStandardError, this, [this, worker]() { onWorkerReadyRead(worker); });
    connect(worker->proc, &QProcess::finished, this, [this, worker](int exitCode, QProcess::ExitStatus status) {
        onWorkerFinished(worker, exitCode, status);
    });
    connect(worker->proc, &QProcess::errorOccurred, this, [this, worker](QProcess::ProcessError error) {
        onWorkerError(worker, error);
    });

#ifdef Q_OS_WIN
    if (worker->readyEvent) {
        worker->readyNotifier = new QWinEventNotifier(worker->readyEvent, worker);
        connect(worker->readyNotifier, &QWinEventNotifier::activated, this,
                [this, worker](Qt::HANDLE) { onWorkerReady(worker); });
        worker->readyTimer->start();
    }
#endif

    m_workers.append(worker);
    return worker;
}

void EngineManager::onWorkerStarted(Worker *worker) {
    if (!worker || !m_workers.contains(worker)) return;
    if (worker->stopping || m_shuttingDown) {
        if (worker->proc && worker->proc->state() != QProcess::NotRunning) worker->proc->kill();
        return;
    }
    worker->pid = worker->proc ? worker->proc->processId() : 0;
    attachJob(worker);
    appendLog(QStringLiteral("[%1] START %2 -> %3 (pid=%4)\n").arg(nowIso(), worker->key, worker->targetPath).arg(worker->pid));
#ifdef Q_OS_WIN
    if (worker->usesReadyEvent) {
        appendLog(QStringLiteral("[%1] WAIT-READY %2 pid=%3 event=%4\n")
                      .arg(nowIso(), worker->key).arg(worker->pid).arg(worker->readyEventName));
    }
#endif
    // Without a ready event (creation failure or non-Windows build) preserve the old behaviour:
    // the worker window is visible immediately, so treat process start as ready.
    if (!worker->usesReadyEvent) promoteWorker(worker);
}

void EngineManager::onWorkerReady(Worker *worker) {
    if (!worker || worker->stopping || worker->ready || worker->readySignaled || worker != m_pending) return;
    worker->readySignaled = true;
    closeWorkerReadyEvent(worker);
    if (worker->readyTimer) worker->readyTimer->stop();
    if (m_active && worker->kind != WallpaperKind::Scene) {
        appendLog(QStringLiteral("[%1] SETTLE %2 pid=%3 ms=%4\n")
                      .arg(nowIso(), worker->key).arg(worker->pid).arg(kMediaSettleMs));
        worker->settleTimer->start();
        return;
    }
    promoteWorker(worker);
}

void EngineManager::promoteWorker(Worker *worker) {
    if (!worker || worker->stopping || worker->ready || worker != m_pending) return;
    worker->ready = true;
    worker->readySignaled = true;
    closeWorkerReadyEvent(worker);
    if (worker->readyTimer) worker->readyTimer->stop();
    if (worker->settleTimer) worker->settleTimer->stop();
    Worker *old = m_active;
    m_pending = nullptr;
    m_active = worker;
    m_tail = worker->tail;
    appendLog(QStringLiteral("[%1] READY %2 pid=%3\n").arg(nowIso(), worker->key).arg(worker->pid));
    emit started();
    if (old && old != worker) {
        appendLog(QStringLiteral("[%1] RETIRE %2 pid=%3 reason=replaced\n")
                      .arg(nowIso(), old->key).arg(old->pid));
        // Do not send CTRL_BREAK to a replaced worker: its DesktopHost::drop() would invalidate
        // Progman after painting (and can flash the desktop). Closing its own Job terminates the
        // old process tree silently underneath the already-visible replacement window.
        cancelWorker(old);
    }
}

void EngineManager::cancelWorker(Worker *worker) {
    if (!worker) return;
    worker->stopping = true;
    worker->restoreOnHardKill = false;
    if (worker->readyTimer) worker->readyTimer->stop();
    if (worker->settleTimer) worker->settleTimer->stop();
    closeWorkerReadyEvent(worker);
    if (worker == m_pending) m_pending = nullptr;
    if (worker == m_active) m_active = nullptr;
    if (worker->proc && worker->proc->state() != QProcess::NotRunning) {
        closeJob(worker);  // KILL_ON_JOB_CLOSE also reaps WebView2 children.
        if (worker->proc->state() != QProcess::NotRunning) worker->proc->kill();
        if (worker->stopTimer) worker->stopTimer->start();
    }
}

void EngineManager::retireWorker(Worker *worker, bool restoreOnHardKill) {
    if (!worker || worker->stopping) return;
    worker->stopping = true;
    worker->restoreOnHardKill = restoreOnHardKill;
    if (worker->readyTimer) worker->readyTimer->stop();
    if (worker->settleTimer) worker->settleTimer->stop();
    closeWorkerReadyEvent(worker);
    if (worker->proc && worker->proc->state() != QProcess::NotRunning) {
        if (worker->pid <= 0) worker->pid = worker->proc->processId();
        const bool sent = worker->pid > 0 && sendGracefulBreak(worker->pid);
        appendLog(QStringLiteral("[%1] STOP %2 pid=%3 graceful=%4\n")
                      .arg(nowIso(), worker->key).arg(worker->pid).arg(sent ? QStringLiteral("sent") : QStringLiteral("failed")));
        if (worker->stopTimer) worker->stopTimer->start();
    }
}

void EngineManager::stop(bool restoreHost) {
    if (m_shuttingDown) return;
    ++m_launchSeq;
    if (m_pending) {
        Worker *pending = m_pending;
        m_pending = nullptr;
        cancelWorker(pending);
    }
    if (m_active) {
        Worker *active = m_active;
        m_active = nullptr;
        retireWorker(active, restoreHost);
    }
}

void EngineManager::onWorkerReadyTimeout(Worker *worker) {
    if (!worker || worker->ready || worker->stopping || worker != m_pending) return;
    const QString reason = QStringLiteral("播放内核在 %1 秒内未完成首帧渲染，已取消本次切换。")
                               .arg(kReadyTimeoutMs / 1000);
    appendLog(QStringLiteral("[%1] READY-TIMEOUT %2 pid=%3\n").arg(nowIso(), worker->key).arg(worker->pid));
    m_pending = nullptr;
    cancelWorker(worker);
    emit failed(reason);
}

void EngineManager::onWorkerStopTimeout(Worker *worker) {
    if (!worker || !m_workers.contains(worker)) return;
    appendLog(QStringLiteral("[%1] STOP-TIMEOUT %2 pid=%3; terminating worker tree\n")
                  .arg(nowIso(), worker->key).arg(worker->pid));
    closeJob(worker);
    if (worker->proc && worker->proc->state() != QProcess::NotRunning) worker->proc->kill();
    // Only restore the registry wallpaper when the user really stopped playback and there is no
    // replacement. A retiring worker under a freshly painted replacement must never SPI-reset it.
    if (worker->restoreOnHardKill && !m_active && !m_pending) {
        refreshDesktop();
        worker->restoreOnHardKill = false;
    }
}

void EngineManager::onWorkerReadyRead(Worker *worker) {
    if (!worker || !worker->proc) return;
    const QString chunk = QString::fromUtf8(worker->proc->readAllStandardOutput() + worker->proc->readAllStandardError());
    if (chunk.isEmpty()) return;
    worker->tail += chunk;
    if (worker->tail.size() > 12000) worker->tail = worker->tail.right(10000);
    m_tail = worker->tail;
    appendLog(chunk);
}

void EngineManager::onWorkerFinished(Worker *worker, int exitCode, QProcess::ExitStatus status) {
    if (!worker || !m_workers.contains(worker)) return;
    const bool wasStopping = worker->stopping;
    const bool wasPending = worker == m_pending;
    const bool wasActive = worker == m_active;
    const bool wasReady = worker->ready;
    const QString key = worker->key;
    const qint64 pid = worker->pid;
    QProcess *proc = worker->proc;

    if (proc) {
        const QString chunk = QString::fromUtf8(proc->readAllStandardOutput() + proc->readAllStandardError());
        if (!chunk.isEmpty()) {
            worker->tail += chunk;
            if (worker->tail.size() > 12000) worker->tail = worker->tail.right(10000);
            appendLog(chunk);
        }
        m_tail = worker->tail;
    }
    appendLog(QStringLiteral("[%1] EXIT code=%2 status=%3 stopping=%4 key=%5 pid=%6\n")
                  .arg(nowIso()).arg(exitCode).arg(exitStatusName(status))
                  .arg(wasStopping ? QStringLiteral("yes") : QStringLiteral("no"), key).arg(pid));

    if (wasPending) m_pending = nullptr;
    if (wasActive) m_active = nullptr;

    const QString detail = outputDetail(worker->tail);
    if (worker->readyTimer) worker->readyTimer->stop();
    if (worker->stopTimer) worker->stopTimer->stop();
    if (worker->settleTimer) worker->settleTimer->stop();
    closeWorkerReadyEvent(worker);
    if (proc) proc->disconnect(this);
    closeJob(worker);
    m_workers.removeOne(worker);
    worker->deleteLater();

    if (wasStopping) return;
    if (wasPending && !wasReady) {
        emit failed(detail.isEmpty() ? QStringLiteral("播放内核已退出（代码 %1）").arg(exitCode) : detail);
    } else if (wasActive) {
        if (m_pending) {
            // Old wallpaper crashed while its replacement was still loading: let the candidate
            // finish instead of turning its successful handoff into a bogus failure.
            appendLog(QStringLiteral("[%1] ACTIVE-EXIT waiting for pending %2\n")
                          .arg(nowIso(), m_pending->key));
            return;
        }
        emit unexpectedExit(detail.isEmpty() ? QStringLiteral("播放内核已退出（代码 %1）").arg(exitCode) : detail);
    }
}

void EngineManager::onWorkerError(Worker *worker, QProcess::ProcessError error) {
    if (!worker || !m_workers.contains(worker)) return;
    if (error != QProcess::FailedToStart) return;
    const bool wasStopping = worker->stopping;
    const bool wasPending = worker == m_pending;
    const bool wasActive = worker == m_active;
    const QString why = worker->proc ? worker->proc->errorString() : QStringLiteral("未知错误");
    appendLog(QStringLiteral("[%1] START-FAILED %2 pid=%3 error=%4\n").arg(nowIso(), worker->key).arg(worker->pid).arg(why));
    if (wasPending) m_pending = nullptr;
    if (wasActive) m_active = nullptr;
    if (worker->readyTimer) worker->readyTimer->stop();
    if (worker->stopTimer) worker->stopTimer->stop();
    if (worker->settleTimer) worker->settleTimer->stop();
    closeWorkerReadyEvent(worker);
    if (worker->proc) worker->proc->disconnect(this);
    closeJob(worker);
    m_workers.removeOne(worker);
    worker->deleteLater();
    if (!wasStopping) emit failed(QStringLiteral("无法启动播放内核：%1").arg(why));
}

void EngineManager::closeWorkerReadyEvent(Worker *worker) {
    if (!worker) return;
#ifdef Q_OS_WIN
    if (worker->readyNotifier) {
        worker->readyNotifier->setEnabled(false);
        worker->readyNotifier->deleteLater();
        worker->readyNotifier = nullptr;
    }
    if (worker->readyEvent) { CloseHandle(worker->readyEvent); worker->readyEvent = nullptr; }
#endif
}

void EngineManager::attachJob(Worker *worker) {
#ifdef Q_OS_WIN
    if (!worker || worker->pid <= 0 || worker->job) return;
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (!job) {
        appendLog(QStringLiteral("[%1] WARN CreateJobObject failed pid=%2 error=%3\n")
                      .arg(nowIso()).arg(worker->pid).arg(static_cast<qulonglong>(GetLastError())));
        return;
    }
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
    info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &info, sizeof(info))) {
        appendLog(QStringLiteral("[%1] WARN SetInformationJobObject failed pid=%2 error=%3\n")
                      .arg(nowIso()).arg(worker->pid).arg(static_cast<qulonglong>(GetLastError())));
        CloseHandle(job);
        return;
    }
    HANDLE hp = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE, static_cast<DWORD>(worker->pid));
    if (!hp) {
        appendLog(QStringLiteral("[%1] WARN OpenProcess failed pid=%2 error=%3\n")
                      .arg(nowIso()).arg(worker->pid).arg(static_cast<qulonglong>(GetLastError())));
        CloseHandle(job);
        return;
    }
    const BOOL attached = AssignProcessToJobObject(job, hp);
    CloseHandle(hp);
    if (!attached) {
        appendLog(QStringLiteral("[%1] WARN AssignProcessToJobObject failed pid=%2 error=%3\n")
                      .arg(nowIso()).arg(worker->pid).arg(static_cast<qulonglong>(GetLastError())));
        CloseHandle(job);
        return;
    }
    worker->job = job;
#else
    Q_UNUSED(worker);
#endif
}

void EngineManager::closeJob(Worker *worker) {
#ifdef Q_OS_WIN
    if (!worker || !worker->job) return;
    CloseHandle(static_cast<HANDLE>(worker->job));
    worker->job = nullptr;
#else
    Q_UNUSED(worker);
#endif
}

void EngineManager::shutdownAll() {
    if (m_shuttingDown) return;
    m_shuttingDown = true;
    ++m_launchSeq;
    const QList<Worker *> workers = m_workers;
    m_workers.clear();
    m_active = nullptr;
    m_pending = nullptr;

    for (Worker *worker : workers) {
        if (worker->readyTimer) worker->readyTimer->stop();
        if (worker->stopTimer) worker->stopTimer->stop();
        if (worker->settleTimer) worker->settleTimer->stop();
        closeWorkerReadyEvent(worker);
        const bool wasStopping = worker->stopping;
        worker->stopping = true;
        worker->restoreOnHardKill = false;
        if (worker->proc) worker->proc->disconnect(this);
        if (worker->proc && worker->proc->state() != QProcess::NotRunning && !wasStopping) {
            if (worker->pid <= 0) worker->pid = worker->proc->processId();
            if (worker->pid > 0) sendGracefulBreak(worker->pid);
        } else if (worker->proc && worker->proc->state() != QProcess::NotRunning) {
            // A superseded/replaced worker was already requested to exit. Give it the same
            // bounded drain below, then kill it if it did not obey.
        }
    }

    QElapsedTimer timer;
    timer.start();
    for (Worker *worker : workers) {
        if (!worker->proc || worker->proc->state() == QProcess::NotRunning) continue;
        const int remaining = static_cast<int>(qMax<qint64>(0, kStopTimeoutMs - timer.elapsed()));
        if (remaining > 0) worker->proc->waitForFinished(remaining);
    }
    for (Worker *worker : workers) {
        QProcess *proc = worker->proc;
        if (proc && proc->state() != QProcess::NotRunning) {
            closeJob(worker);
            if (proc->state() != QProcess::NotRunning) proc->kill();
            proc->waitForFinished(500);
        }
        if (proc) {
            const QString chunk = QString::fromUtf8(proc->readAllStandardOutput() + proc->readAllStandardError());
            if (!chunk.isEmpty()) appendLog(chunk);
            appendLog(QStringLiteral("[%1] EXIT code=%2 status=%3 stopping=yes key=%4 pid=%5\n")
                          .arg(nowIso()).arg(proc->exitCode()).arg(exitStatusName(proc->exitStatus()), worker->key).arg(worker->pid));
        }
        closeJob(worker);
        delete worker;
    }
}

void EngineManager::appendLog(const QString &text) {
    if (m_logFile.isEmpty()) return;
    QFile f(m_logFile);
    if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        f.write(text.toUtf8());
        if (!text.endsWith(QLatin1Char('\n'))) f.write("\n");
    }
}

bool EngineManager::sendGracefulBreak(qint64 pid) {
#ifdef Q_OS_WIN
    // frame-tools is a console program created without a visible console window. Attach to that
    // hidden console and send CTRL_BREAK so it can close its embedded window and repaint Explorer.
    FreeConsole();
    if (!AttachConsole(static_cast<DWORD>(pid))) return false;
    SetConsoleCtrlHandler(nullptr, TRUE);
    const BOOL sent = GenerateConsoleCtrlEvent(CTRL_BREAK_EVENT, static_cast<DWORD>(pid));
    Sleep(30);
    FreeConsole();
    SetConsoleCtrlHandler(nullptr, FALSE);
    return sent != FALSE;
#else
    Q_UNUSED(pid);
    return false;
#endif
}

void EngineManager::refreshDesktop() {
#ifdef Q_OS_WIN
    wchar_t path[MAX_PATH * 4] = {0};
    DWORD pathSize = sizeof(path);
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", 0, KEY_READ, &key) == ERROR_SUCCESS) {
        RegQueryValueExW(key, L"Wallpaper", nullptr, nullptr, reinterpret_cast<BYTE *>(path), &pathSize);
        RegCloseKey(key);
    }
    if (path[0]) {
        SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, static_cast<void *>(path), SPIF_UPDATEINIFILE | SPIF_SENDWININICHANGE);
    } else {
        wchar_t empty[1] = {0};
        SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, static_cast<void *>(empty), SPIF_UPDATEINIFILE | SPIF_SENDWININICHANGE);
    }
    if (HWND progman = FindWindowW(L"Progman", nullptr)) RedrawWindow(progman, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW | RDW_ERASE);
#endif
}

} // namespace lw
