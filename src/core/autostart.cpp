#include "autostart.h"

#include <QDir>
#include <QFileInfo>
#include <QSettings>

namespace lw {
namespace {
QString runKeyPath() { return QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"); }
} // namespace

QString autoStartCommand(const QString &exePath) {
    const QString trimmed = exePath.trimmed();
    if (trimmed.isEmpty() || trimmed.contains(QLatin1Char('"'))) return QString();
    const QString native = QDir::toNativeSeparators(QFileInfo(trimmed).absoluteFilePath());
    if (native.isEmpty()) return QString();
    return QStringLiteral("\"%1\" --autostart").arg(native);
}

bool autoStartEnabled(const QString &valueName) {
#ifdef Q_OS_WIN
    QSettings reg(runKeyPath(), QSettings::NativeFormat);
    return reg.contains(valueName) && !reg.value(valueName).toString().trimmed().isEmpty();
#else
    Q_UNUSED(valueName);
    return false;
#endif
}

bool setAutoStartEnabled(bool enabled, const QString &exePath, QString *error, const QString &valueName) {
#ifdef Q_OS_WIN
    const QString command = enabled ? autoStartCommand(exePath) : QString();
    if (enabled && command.isEmpty()) {
        if (error) *error = QStringLiteral("无法确定当前程序路径");
        return false;
    }
    QSettings reg(runKeyPath(), QSettings::NativeFormat);
    if (enabled) reg.setValue(valueName, command);
    else reg.remove(valueName);
    reg.sync();
    if (reg.status() != QSettings::NoError) {
        if (error) *error = QStringLiteral("无法写入当前用户的启动项注册表");
        return false;
    }
    QSettings verify(runKeyPath(), QSettings::NativeFormat);
    const bool ok = enabled ? verify.value(valueName).toString() == command : !verify.contains(valueName);
    if (!ok) {
        if (error) *error = QStringLiteral("启动项写入后校验失败");
        return false;
    }
    return true;
#else
    Q_UNUSED(enabled); Q_UNUSED(exePath); Q_UNUSED(valueName);
    if (error) *error = QStringLiteral("仅支持 Windows 开机自启动");
    return false;
#endif
}

} // namespace lw