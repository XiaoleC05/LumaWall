#pragma once

#include "core/models.h"

#include <QColor>
#include <QFont>
#include <QIcon>
#include <QPixmap>
#include <QString>

class QApplication;
class QWidget;

namespace Theme {

inline QColor bg() { return QColor(0x0A, 0x0F, 0x0E); }
inline QColor panel() { return QColor(0x10, 0x18, 0x17); }
inline QColor panelAlt() { return QColor(0x0D, 0x15, 0x13); }
inline QColor raised() { return QColor(0x15, 0x21, 0x1E); }
inline QColor border() { return QColor(0x1D, 0x2B, 0x27); }
inline QColor borderStrong() { return QColor(0x2B, 0x43, 0x3C); }
inline QColor text() { return QColor(0xF0, 0xF7, 0xF4); }
inline QColor secondary() { return QColor(0xA6, 0xB9, 0xB2); }
inline QColor muted() { return QColor(0x7D, 0x92, 0x8B); }
inline QColor accent() { return QColor(0x65, 0xE3, 0xC3); }
inline QColor accentInk() { return QColor(0x05, 0x22, 0x1B); }
inline QColor safe() { return QColor(0x66, 0xE3, 0xC3); }
inline QColor warn() { return QColor(0xFF, 0xBE, 0x63); }
inline QColor danger() { return QColor(0xFF, 0x76, 0x76); }

QColor levelColor(lw::ScanLevel level);
QColor levelBackground(lw::ScanLevel level);
QColor kindColor(lw::WallpaperKind kind);
QFont font(int pixelSize, int weight = 400);
QString uiFontFamily();

QString styleSheet();
void apply(QApplication &app);
void repolish(QWidget *w);
QIcon appIcon();
QPixmap logoPixmap(int size);

} // namespace Theme

