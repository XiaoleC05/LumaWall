#include "enginemanager.h"

#include <QCoreApplication>
#include <QByteArray>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QTextStream>
#include <QTimer>
#include <QSet>
#include <QVector>
#include <cstring>

#ifdef Q_OS_WIN
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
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
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    if (pid == 0 || pid == GetCurrentProcessId()) return false;
    wchar_t cls[128] = {0};
    GetClassNameW(fg, cls, 127);
    const QString klass = QString::fromWCharArray(cls);
    if (klass == QLatin1String("Progman") || klass == QLatin1String("WorkerW") ||
        klass == QLatin1String("Shell_TrayWnd") || klass == QLatin1String("Shell_SecondaryTrayWnd"))
        return false;
    RECT wr{};
    if (!GetWindowRect(fg, &wr)) return false;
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

EngineManager::EngineManager(const QString &engineDir, const QString &logDir, QObject *parent)
    : QObject(parent), m_engineDir(QDir::cleanPath(engineDir)), m_logDir(QDir::cleanPath(logDir)) {
#ifdef Q_OS_WIN
    m_job = CreateJobObjectW(nullptr, nullptr);
    if (m_job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
        info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(static_cast<HANDLE>(m_job), JobObjectExtendedLimitInformation, &info, sizeof(info));
    }
#endif
    QDir().mkpath(m_logDir);
    m_logFile = QDir(m_logDir).filePath(QStringLiteral("engine.log"));
}

EngineManager::~EngineManager() {
    stop(false);
    closeJob();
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
    return m_proc && m_proc->state() != QProcess::NotRunning;
}
qint64 EngineManager::workerPid() const { return isActive() ? m_pid : 0; }

void EngineManager::start(const WallpaperItem &item, int fps) {
    if (isActive()) stop(true);
    m_tail.clear();
    m_failed = false;
    m_stopping = false;
    m_pid = 0;
    if (!item.canApply()) {
        emit failed(QStringLiteral("安全检查未通过或类型不受支持，已拒绝启动。"));
        return;
    }
    QString why;
    if (!workerAvailable(&why)) { emit failed(why); return; }

    m_proc = new QProcess(this);
    m_proc->setWorkingDirectory(m_engineDir);
    m_proc->setProgram(workerPath());
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("PATH"), m_engineDir + QLatin1Char(';') + env.value(QStringLiteral("PATH")));
    m_proc->setProcessEnvironment(env);
#ifdef Q_OS_WIN
    // A dedicated process group lets us deliver CTRL_BREAK to frame-tools only (never to LumaWall).
    m_proc->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *args) {
        args->flags |= CREATE_NEW_PROCESS_GROUP | CREATE_NO_WINDOW;
    });
#endif
    QStringList args;
    args << QStringLiteral("run-wallpaper") << item.targetPath
         << QStringLiteral("--no-pause") << QStringLiteral("--no-tray")
         << QStringLiteral("--mute") << QStringLiteral("--fps") << QString::number(qBound(10, fps, 60))
         << QStringLiteral("--volume") << QStringLiteral("0");
    m_proc->setArguments(args);
    connect(m_proc, &QProcess::started, this, [this, item]() {
        m_pid = m_proc ? m_proc->processId() : 0;
        attachJob();
        appendLog(QStringLiteral("[%1] START %2 -> %3\n").arg(QDateTime::currentDateTime().toString(Qt::ISODate), item.key, item.targetPath));
        emit started();
    });
    connect(m_proc, &QProcess::readyReadStandardOutput, this, &EngineManager::onReadyRead);
    connect(m_proc, &QProcess::readyReadStandardError, this, &EngineManager::onReadyRead);
    connect(m_proc, &QProcess::finished, this, &EngineManager::onFinished);
    connect(m_proc, &QProcess::errorOccurred, this, &EngineManager::onError);
    m_proc->start();
}

void EngineManager::onReadyRead() {
    if (!m_proc) return;
    const QString chunk = QString::fromUtf8(m_proc->readAllStandardOutput() + m_proc->readAllStandardError());
    if (chunk.isEmpty()) return;
    m_tail += chunk;
    if (m_tail.size() > 12000) m_tail = m_tail.right(10000);
    appendLog(chunk);
}

void EngineManager::appendLog(const QString &text) {
    if (m_logFile.isEmpty()) return;
    QFile f(m_logFile);
    if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        f.write(text.toUtf8());
        if (!text.endsWith(QLatin1Char('\n'))) f.write("\n");
    }
}

void EngineManager::attachJob() {
#ifdef Q_OS_WIN
    if (!m_job || m_pid <= 0) return;
    HANDLE hp = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE, static_cast<DWORD>(m_pid));
    if (hp) {
        AssignProcessToJobObject(static_cast<HANDLE>(m_job), hp);
        CloseHandle(hp);
    }
#endif
}

void EngineManager::closeJob() {
#ifdef Q_OS_WIN
    if (m_job) { CloseHandle(static_cast<HANDLE>(m_job)); m_job = nullptr; }
#endif
}

void EngineManager::onError(QProcess::ProcessError error) {
    if (error == QProcess::FailedToStart && !m_stopping) {
        m_failed = true;
        const QString why = m_proc ? m_proc->errorString() : QStringLiteral("未知错误");
        if (m_proc) { m_proc->deleteLater(); m_proc = nullptr; }
        emit failed(QStringLiteral("无法启动播放内核：%1").arg(why));
    }
}

void EngineManager::onFinished(int exitCode, QProcess::ExitStatus status) {
    QProcess *proc = m_proc;
    m_proc = nullptr;
    m_pid = 0;
    if (proc) {
        m_tail += QString::fromUtf8(proc->readAllStandardOutput() + proc->readAllStandardError());
        proc->deleteLater();
    }
    appendLog(QStringLiteral("[%1] EXIT code=%2 status=%3 stopping=%4\n").arg(QDateTime::currentDateTime().toString(Qt::ISODate)).arg(exitCode).arg(status == QProcess::NormalExit ? QStringLiteral("normal") : QStringLiteral("crash")).arg(m_stopping ? QStringLiteral("yes") : QStringLiteral("no")));
    if (m_stopping) return;
    QString detail = m_tail.trimmed();
    const QStringList lines = detail.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    if (!lines.isEmpty()) detail = lines.last().trimmed();
    if (detail.size() > 180) detail = detail.left(179) + QStringLiteral("…");
    if (!m_failed) {
        m_failed = true;
        emit unexpectedExit(detail.isEmpty() ? QStringLiteral("播放内核已退出（代码 %1）").arg(exitCode) : detail);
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

void EngineManager::stop(bool restoreHost) {
    if (!m_proc) return;
    m_stopping = true;
    QPointer<QProcess> guard(m_proc);
    const qint64 pid = m_pid;
    bool hardKilled = false;
    if (guard && pid > 0 && guard->state() != QProcess::NotRunning) {
        sendGracefulBreak(pid);
        if (!guard->waitForFinished(1500)) {
            if (guard) guard->kill();
            hardKilled = true;
            if (guard) guard->waitForFinished(1500);
        }
    }
    m_proc = nullptr;
    m_pid = 0;
    if (guard) {
        guard->disconnect(this);
        if (guard->state() != QProcess::NotRunning) { guard->kill(); guard->waitForFinished(800); }
        guard->deleteLater();
    }
    // Close and recreate the job so any WebView2 child processes are cleaned up before the next run.
    closeJob();
#ifdef Q_OS_WIN
    m_job = CreateJobObjectW(nullptr, nullptr);
    if (m_job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
        info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(static_cast<HANDLE>(m_job), JobObjectExtendedLimitInformation, &info, sizeof(info));
    }
#endif
    if (restoreHost) {
        if (hardKilled) refreshDesktop();
    }
}

} // namespace lw
