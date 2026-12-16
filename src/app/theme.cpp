#include "theme.h"

#include <QApplication>
#include <QFontDatabase>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPixmapCache>
#include <QStyle>
#include <QStyleFactory>
#include <QWidget>

namespace Theme {

QString uiFontFamily() {
    static const QString family = [] {
        const QStringList families = QFontDatabase::families();
        for (const QString &candidate : {QStringLiteral("Microsoft YaHei UI"), QStringLiteral("Microsoft YaHei"), QStringLiteral("Segoe UI")}) {
            if (families.contains(candidate)) return candidate;
        }
        return QStringLiteral("Segoe UI");
    }();
    return family;
}

QFont font(int pixelSize, int weight) {
    QFont f(uiFontFamily());
    f.setPixelSize(pixelSize);
    f.setWeight(static_cast<QFont::Weight>(weight));
    return f;
}

QColor levelColor(lw::ScanLevel level) {
    switch (level) {
    case lw::ScanLevel::Safe: return safe();
    case lw::ScanLevel::Caution: return warn();
    case lw::ScanLevel::Blocked: return danger();
    default: return muted();
    }
}
QColor levelBackground(lw::ScanLevel level) {
    switch (level) {
    case lw::ScanLevel::Safe: return QColor(0x12, 0x33, 0x2C);
    case lw::ScanLevel::Caution: return QColor(0x36, 0x2A, 0x16);
    case lw::ScanLevel::Blocked: return QColor(0x3A, 0x1D, 0x1F);
    default: return QColor(0x1B, 0x27, 0x24);
    }
}
QColor kindColor(lw::WallpaperKind kind) {
    switch (kind) {
    case lw::WallpaperKind::Scene: return QColor(0x71, 0xE5, 0xC5);
    case lw::WallpaperKind::Video: return QColor(0x80, 0xBD, 0xFF);
    case lw::WallpaperKind::Web: return QColor(0xC0, 0x9B, 0xFF);
    case lw::WallpaperKind::Gif: return QColor(0xFF, 0xC7, 0x6C);
    case lw::WallpaperKind::Image: return QColor(0x7D, 0xE0, 0x9B);
    case lw::WallpaperKind::Application: return QColor(0xFF, 0x80, 0x80);
    default: return QColor(0x8F, 0xA6, 0x9F);
    }
}

QString styleSheet() {
    return QStringLiteral(R"QSS(
    * { font-family: "Microsoft YaHei UI", "Segoe UI"; color: #ECF5F1; }
    QWidget#root { background-color: #0A0F0E; }
    QFrame[panel="true"] { background-color: #101817; border: 1px solid #1D2B27; border-radius: 18px; }
    QFrame[inset="true"] { background-color: #0D1513; border: 1px solid #1B2A26; border-radius: 13px; }
    QLabel { background: transparent; border: none; }
    QLabel[role="muted"] { color: #82978F; font-size: 12px; }
    QLabel[role="caption"] { color: #768A84; font-size: 12px; }
    QLabel[role="section"] { color: #F1F8F5; font-size: 15px; font-weight: 700; }
    QLabel[role="cardTitle"] { color: #F2F9F6; font-size: 13px; font-weight: 600; }
    QLabel[role="bigTitle"] { color: #F4FAF8; font-size: 22px; font-weight: 700; }
    QToolTip { background-color: #17231F; color: #EDF6F2; border: 1px solid #2B433B; padding: 6px 9px; border-radius: 6px; font-size: 12px; }
    QPushButton { background-color: #14211E; color: #E7F3EE; border: 1px solid #283D36; border-radius: 10px; padding: 8px 14px; font-size: 13px; font-weight: 600; outline: none; }
    QPushButton:hover { background-color: #1A2C27; border-color: #3B5A50; }
    QPushButton:pressed { background-color: #0F1B18; }
    QPushButton:focus { border-color: #5EDFC0; }
    QPushButton:disabled { color: #5F746D; background-color: #101917; border-color: #1B2925; }
    QPushButton[variant="primary"] { background-color: #65E3C3; color: #06221B; border: 1px solid #65E3C3; font-weight: 700; }
    QPushButton[variant="primary"]:hover { background-color: #83EED3; border-color: #83EED3; }
    QPushButton[variant="primary"]:pressed { background-color: #43C6A8; }
    QPushButton[variant="primary"]:disabled { background-color: #223A33; border-color: #2A443C; color: #7E9B92; }
    QPushButton[variant="ghost"] { background-color: transparent; border-color: transparent; color: #A9BDB6; padding: 6px 10px; font-weight: 500; }
    QPushButton[variant="ghost"]:hover { background-color: #15221F; color: #F1F8F5; border-color: transparent; }
    QPushButton[variant="danger"] { background-color: #361B1D; color: #FF9B9B; border-color: #5B2B2F; }
    QPushButton[variant="small"] { padding: 5px 10px; font-size: 12px; border-radius: 8px; }
    QPushButton[variant="chip"] { background-color: transparent; color: #8FA69E; border: 1px solid transparent; border-radius: 13px; padding: 4px 10px; font-size: 12px; font-weight: 500; }
    QPushButton[variant="chip"]:hover { color: #EAF5F0; background-color: #15221F; }
    QPushButton[variant="chip"]:checked { color: #A5F6E2; background-color: #17342D; border-color: #2B6656; font-weight: 600; }
    QLineEdit { background-color: #0C1412; border: 1px solid #1D2E29; border-radius: 10px; padding: 8px 12px; color: #EEF6F3; selection-background-color: #2A6657; selection-color: #FFFFFF; font-size: 13px; }
    QLineEdit:focus { border: 1px solid #4BC6AB; background-color: #0B1513; }
    QLineEdit::placeholder { color: #62766F; }
    QSpinBox { background-color: #0C1412; border: 1px solid #223630; border-radius: 9px; padding: 5px 8px; color: #F1F8F5; font-size: 13px; font-weight: 600; selection-background-color: #2A6657; }
    QSpinBox:focus { border-color: #4BC6AB; }
    QPushButton[variant="step"] { background-color: #13201D; border: 1px solid #223630; border-radius: 8px; padding: 0px; font-size: 17px; font-weight: 500; color: #C9DBD5; }
    QPushButton[variant="step"]:hover { background-color: #1C2D28; border-color: #36564C; color: #F1F8F5; }
    QScrollArea { background: transparent; border: none; }
    QScrollArea > QWidget > QWidget { background: transparent; }
    QScrollBar:vertical { background: transparent; width: 8px; margin: 2px 0; }
    QScrollBar::handle:vertical { background-color: #22352F; border-radius: 4px; min-height: 32px; }
    QScrollBar::handle:vertical:hover { background-color: #36594F; }
    QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; background: transparent; }
    QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }
    QMenu { background-color: #111B19; border: 1px solid #2A4038; border-radius: 9px; padding: 6px; }
    QMenu::item { padding: 8px 22px 8px 12px; border-radius: 6px; color: #E8F3EF; font-size: 13px; }
    QMenu::item:selected { background-color: #1C332C; }
    QMenu::separator { height: 1px; background: #21342E; margin: 5px 8px; }
    )QSS");
}

void apply(QApplication &app) {
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    // Wallpaper covers are cached as exact-size thumbnails; keep the bitmap cache bounded so browsing a large library cannot grow it without limit.
    QPixmapCache::setCacheLimit(6 * 1024);
    QPalette pal;
    pal.setColor(QPalette::Window, bg());
    pal.setColor(QPalette::WindowText, text());
    pal.setColor(QPalette::Base, panelAlt());
    pal.setColor(QPalette::AlternateBase, panel());
    pal.setColor(QPalette::Text, text());
    pal.setColor(QPalette::Button, raised());
    pal.setColor(QPalette::ButtonText, text());
    pal.setColor(QPalette::Highlight, QColor(0x2C, 0x6B, 0x5B));
    pal.setColor(QPalette::HighlightedText, Qt::white);
    pal.setColor(QPalette::ToolTipBase, raised());
    pal.setColor(QPalette::ToolTipText, text());
    app.setPalette(pal);
    app.setFont(font(13, 400));
    app.setStyleSheet(styleSheet());
    app.setWindowIcon(appIcon());
}

void repolish(QWidget *w) {
    if (!w) return;
    w->style()->unpolish(w);
    w->style()->polish(w);
    w->update();
}

QPixmap logoPixmap(int size) {
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const qreal s = size;
    QPainterPath bgPath;
    bgPath.addRoundedRect(QRectF(0.5, 0.5, s - 1.0, s - 1.0), s * 0.27, s * 0.27);
    QLinearGradient grad(0, 0, s, s);
    grad.setColorAt(0.0, QColor(0x87, 0xF3, 0xD9));
    grad.setColorAt(0.55, QColor(0x5B, 0xDD, 0xBB));
    grad.setColorAt(1.0, QColor(0x2E, 0xB5, 0xA8));
    p.fillPath(bgPath, grad);
    // A minimal window with a play notch: reads clearly even at 16px.
    const QColor ink(0x08, 0x27, 0x21);
    p.setPen(Qt::NoPen);
    p.setBrush(ink);
    const QRectF screen(s * 0.23, s * 0.26, s * 0.54, s * 0.42);
    p.drawRoundedRect(screen, s * 0.085, s * 0.085);
    p.setBrush(QColor(0x7D, 0xEF, 0xD4));
    QPainterPath tri;
    tri.moveTo(s * 0.43, s * 0.35);
    tri.lineTo(s * 0.62, s * 0.47);
    tri.lineTo(s * 0.43, s * 0.59);
    tri.closeSubpath();
    p.drawPath(tri);
    p.setBrush(ink);
    p.drawRoundedRect(QRectF(s * 0.35, s * 0.74, s * 0.30, s * 0.065), s * 0.03, s * 0.03);
    return pm;
}

QIcon appIcon() {
    static QIcon icon;
    if (icon.isNull()) {
        for (int sz : {16, 20, 24, 32, 48, 64, 128, 256}) icon.addPixmap(logoPixmap(sz));
    }
    return icon;
}

} // namespace Theme
