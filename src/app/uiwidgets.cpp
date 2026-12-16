#include "uiwidgets.h"

#include "theme.h"

#include <QEnterEvent>
#include <QFileInfo>
#include <QFontMetrics>
#include <QHash>
#include <QImageReader>
#include <QKeyEvent>
#include <QLabel>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmapCache>
#include <QRadialGradient>
#include <QTextLayout>
#include <QTimer>
#include <QVBoxLayout>
#include <cmath>

namespace {

QPixmap rawCover(const QString &path, const QSize &target) {
    if (path.isEmpty() || target.width() <= 0 || target.height() <= 0) return QPixmap();
    QFileInfo fi(path);
    if (!fi.isFile()) return QPixmap();
    const QString cacheKey = QStringLiteral("lw-cover:%1:%2:%3:%4x%5").arg(path).arg(fi.size()).arg(fi.lastModified().toMSecsSinceEpoch()).arg(target.width()).arg(target.height());
    QPixmap cached;
    if (QPixmapCache::find(cacheKey, &cached)) return cached;
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QSize orig = reader.size();
    if (orig.isValid() && !orig.isEmpty()) {
        const QSize scaled = orig.scaled(target * 1.35, Qt::KeepAspectRatioByExpanding);
        reader.setScaledSize(scaled);
    }
    QImage img = reader.read();
    if (img.isNull()) return QPixmap();
    // Cache at the exact painted pixel size: decoding at 1.35× and keeping that bitmap wasted ~45% of the cache.
    if (img.size() != target) {
        img = img.scaled(target, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        if (img.size() != target) {
            const int x = qMax(0, (img.width() - target.width()) / 2);
            const int y = qMax(0, (img.height() - target.height()) / 2);
            img = img.copy(x, y, target.width(), target.height());
        }
    }
    QPixmap pm = QPixmap::fromImage(img);
    QPixmapCache::insert(cacheKey, pm);
    return pm;
}

void drawCover(QPainter &p, const QRectF &target, const QPixmap &pm) {
    if (pm.isNull()) return;
    const qreal srcAspect = qreal(pm.width()) / qreal(pm.height());
    const qreal dstAspect = target.width() / target.height();
    QRectF src(0, 0, pm.width(), pm.height());
    if (srcAspect > dstAspect) {
        const qreal w = pm.height() * dstAspect;
        src.setLeft((pm.width() - w) / 2.0);
        src.setWidth(w);
    } else {
        const qreal h = pm.width() / dstAspect;
        src.setTop((pm.height() - h) / 2.0);
        src.setHeight(h);
    }
    p.drawPixmap(target, pm, src);
}

void drawElidedLines(QPainter &p, const QRectF &rect, const QString &text, const QFont &font, const QColor &color, int maxLines) {
    p.save();
    p.setFont(font);
    p.setPen(color);
    QTextLayout layout(text, font);
    QTextOption opt;
    opt.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    layout.setTextOption(opt);
    const QFontMetrics fm(font);
    const qreal lineH = fm.height() + 1.0;
    layout.beginLayout();
    QStringList kept;
    qreal y = rect.top();
    int lines = 0;
    while (true) {
        QTextLine line = layout.createLine();
        if (!line.isValid()) break;
        ++lines;
        if (lines == maxLines) {
            // Check whether a further line would exist; elide this line if so.
            QTextLine probe = layout.createLine();
            const bool more = probe.isValid();
            if (more) { layout.endLayout(); QTextLayout relayout(text, font); relayout.setTextOption(opt); relayout.beginLayout();
                QTextLine l; qreal yy = rect.top();
                for (int i = 0; i < maxLines; ++i) { l = relayout.createLine(); if (!l.isValid()) break; l.setLineWidth(rect.width());
                    const int start = l.textStart(); int len = (i == maxLines - 1) ? text.size() - start : l.textLength();
                    QString s = text.mid(start, len); if (i == maxLines - 1) s = fm.elidedText(s, Qt::ElideRight, int(rect.width()));
                    p.drawText(QPointF(rect.left(), yy + fm.ascent()), s); yy += lineH; }
                relayout.endLayout(); p.restore(); return; }
            layout.endLayout();
            // No extra lines: draw normally below.
            QTextLayout normal(text, font); normal.setTextOption(opt); normal.beginLayout(); QTextLine nl; qreal ny = rect.top();
            while ((nl = normal.createLine()).isValid()) { nl.setLineWidth(rect.width()); const QString s = text.mid(nl.textStart(), nl.textLength()); p.drawText(QPointF(rect.left() + nl.cursorToX(0), ny + fm.ascent()), s); ny += lineH; }
            normal.endLayout(); p.restore(); return;
        }
        line.setLineWidth(rect.width());
        const QString s = text.mid(line.textStart(), line.textLength());
        p.drawText(QPointF(rect.left() + line.cursorToX(0), y + fm.ascent()), s);
        y += lineH;
    }
    layout.endLayout();
    p.restore();
}

void drawPill(QPainter &p, const QPointF &topLeft, const QString &text, const QColor &fg, const QColor &bg, int fontPx = 11, int height = 22) {
    QFont f = Theme::font(fontPx, 600);
    const QFontMetrics fm(f);
    const qreal w = fm.horizontalAdvance(text) + 18;
    const QRectF r(topLeft.x(), topLeft.y(), w, height);
    p.setPen(Qt::NoPen);
    p.setBrush(bg);
    p.drawRoundedRect(r, 7, 7);
    p.setFont(f);
    p.setPen(fg);
    p.drawText(r, Qt::AlignCenter, text);
}

} // namespace

QPixmap coverPixmap(const QString &path, const QSize &target, bool exactTarget) {
    if (target.width() <= 0 || target.height() <= 0) return QPixmap();
    QPixmap pm = rawCover(path, target);
    if (pm.isNull() || !exactTarget) return pm;
    return pm;
}

QPixmap lineIconPixmap(LineIcon icon, const QColor &color, int size) {
    static QHash<QString, QPixmap> cache;
    const QString cacheKey = QStringLiteral("%1|%2|%3").arg(static_cast<int>(icon)).arg(color.rgba(), 8, 16, QLatin1Char('0')).arg(size);
    const auto hit = cache.constFind(cacheKey);
    if (hit != cache.constEnd()) return hit.value();
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    QPen pen(color, qMax(1.35, size / 11.0), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    const qreal s = size;
    auto L = [&](qreal x1, qreal y1, qreal x2, qreal y2) { p.drawLine(QPointF(x1 * s, y1 * s), QPointF(x2 * s, y2 * s)); };
    switch (icon) {
    case LineIcon::Search: {
        p.drawEllipse(QPointF(0.43 * s, 0.43 * s), 0.25 * s, 0.25 * s);
        L(0.62, 0.62, 0.84, 0.84);
        break;
    }
    case LineIcon::Shield: {
        QPainterPath path;
        path.moveTo(0.50 * s, 0.10 * s);
        path.lineTo(0.82 * s, 0.22 * s);
        path.lineTo(0.82 * s, 0.50 * s);
        path.cubicTo(0.82 * s, 0.72 * s, 0.65 * s, 0.86 * s, 0.50 * s, 0.92 * s);
        path.cubicTo(0.35 * s, 0.86 * s, 0.18 * s, 0.72 * s, 0.18 * s, 0.50 * s);
        path.lineTo(0.18 * s, 0.22 * s);
        path.closeSubpath();
        p.drawPath(path);
        L(0.34, 0.50, 0.46, 0.62);
        L(0.46, 0.62, 0.67, 0.39);
        break;
    }
    case LineIcon::Folder: {
        QPainterPath path;
        path.moveTo(0.10 * s, 0.28 * s); path.lineTo(0.38 * s, 0.28 * s); path.lineTo(0.46 * s, 0.38 * s);
        path.lineTo(0.90 * s, 0.38 * s); path.lineTo(0.90 * s, 0.80 * s); path.lineTo(0.10 * s, 0.80 * s); path.closeSubpath();
        p.drawPath(path);
        break;
    }
    case LineIcon::Play: {
        QPainterPath path; path.moveTo(0.34 * s, 0.22 * s); path.lineTo(0.78 * s, 0.50 * s); path.lineTo(0.34 * s, 0.78 * s); path.closeSubpath();
        p.setBrush(color); p.setPen(Qt::NoPen); p.drawPath(path);
        break;
    }
    case LineIcon::Next: {
        QPainterPath path; path.moveTo(0.18 * s, 0.25 * s); path.lineTo(0.50 * s, 0.50 * s); path.lineTo(0.18 * s, 0.75 * s); path.closeSubpath();
        path.moveTo(0.50 * s, 0.25 * s); path.lineTo(0.82 * s, 0.50 * s); path.lineTo(0.50 * s, 0.75 * s); path.closeSubpath();
        p.setBrush(color); p.setPen(Qt::NoPen); p.drawPath(path);
        break;
    }
    case LineIcon::Timer: {
        p.drawEllipse(QPointF(0.50 * s, 0.54 * s), 0.33 * s, 0.33 * s);
        L(0.50, 0.54, 0.50, 0.34); L(0.50, 0.54, 0.64, 0.62); L(0.38, 0.12, 0.62, 0.12);
        break;
    }
    case LineIcon::Lock: {
        p.drawRoundedRect(QRectF(0.22 * s, 0.44 * s, 0.56 * s, 0.42 * s), 0.08 * s, 0.08 * s);
        QPainterPath arc; arc.moveTo(0.34 * s, 0.44 * s); arc.lineTo(0.34 * s, 0.32 * s);
        arc.cubicTo(0.34 * s, 0.13 * s, 0.66 * s, 0.13 * s, 0.66 * s, 0.32 * s); arc.lineTo(0.66 * s, 0.44 * s);
        p.drawPath(arc);
        break;
    }
    case LineIcon::Mute: {
        QPainterPath path; path.moveTo(0.12 * s, 0.40 * s); path.lineTo(0.30 * s, 0.40 * s); path.lineTo(0.50 * s, 0.22 * s); path.lineTo(0.50 * s, 0.78 * s); path.lineTo(0.30 * s, 0.60 * s); path.lineTo(0.12 * s, 0.60 * s); path.closeSubpath();
        p.setBrush(color); p.setPen(Qt::NoPen); p.drawPath(path);
        p.setPen(pen); L(0.64, 0.38, 0.86, 0.62); L(0.86, 0.38, 0.64, 0.62);
        break;
    }
    case LineIcon::App: {
        p.drawRoundedRect(QRectF(0.16 * s, 0.20 * s, 0.68 * s, 0.60 * s), 0.08 * s, 0.08 * s);
        p.setBrush(color); p.setPen(Qt::NoPen); p.drawEllipse(QPointF(0.34 * s, 0.36 * s), 0.055 * s, 0.055 * s); p.drawEllipse(QPointF(0.50 * s, 0.36 * s), 0.055 * s, 0.055 * s);
        break;
    }
    case LineIcon::Check: { L(0.18, 0.52, 0.42, 0.76); L(0.42, 0.76, 0.84, 0.26); break; }
    case LineIcon::Alert: { L(0.50, 0.18, 0.50, 0.56); p.setBrush(color); p.setPen(Qt::NoPen); p.drawEllipse(QPointF(0.50 * s, 0.78 * s), 0.045 * s, 0.045 * s); p.setPen(pen); break; }
    case LineIcon::Plus: { L(0.50, 0.20, 0.50, 0.80); L(0.20, 0.50, 0.80, 0.50); break; }
    }
    if (cache.size() >= 128) cache.clear();
    cache.insert(cacheKey, pm);
    return pm;
}

QIcon lineIcon(LineIcon icon, const QColor &color, int size) { return QIcon(lineIconPixmap(icon, color, size)); }

// ---------------- ToggleSwitch ----------------
ToggleSwitch::ToggleSwitch(QWidget *parent) : QAbstractButton(parent), m_anim(this, "knob") {
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
    setFixedSize(46, 26);
    setFocusPolicy(Qt::StrongFocus);
    m_anim.setDuration(140);
    m_anim.setEasingCurve(QEasingCurve::OutCubic);
    connect(this, &QAbstractButton::toggled, this, [this](bool on) {
        m_anim.stop();
        m_anim.setStartValue(m_knob);
        m_anim.setEndValue(on ? 1.0 : 0.0);
        m_anim.start();
    });
}
void ToggleSwitch::setKnob(qreal v) { m_knob = v; update(); }
void ToggleSwitch::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QRectF track(1, 2, width() - 2, height() - 4);
    const QColor off(0x23, 0x36, 0x31), on = Theme::accent();
    QColor c(int(off.red() + (on.red() - off.red()) * m_knob), int(off.green() + (on.green() - off.green()) * m_knob), int(off.blue() + (on.blue() - off.blue()) * m_knob));
    p.setPen(hasFocus() ? QPen(QColor(0xBD, 0xFF, 0xF0), 1.2) : Qt::NoPen);
    p.setBrush(c);
    p.drawRoundedRect(track, track.height() / 2, track.height() / 2);
    const qreal d = height() - 10;
    const qreal x = 5 + m_knob * (width() - 10 - d);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, 55));
    p.drawEllipse(QRectF(x, 5, d, d).translated(0, 1));
    p.setBrush(m_knob > 0.5 ? QColor(0x07, 0x26, 0x1F) : QColor(0xC9, 0xD9, 0xD4));
    p.drawEllipse(QRectF(x, 5, d, d));
}
void ToggleSwitch::checkStateSet() {
    QAbstractButton::checkStateSet();
    m_knob = isChecked() ? 1.0 : 0.0; update();
}
void ToggleSwitch::nextCheckState() { QAbstractButton::nextCheckState(); }

// ---------------- WallpaperCard ----------------
WallpaperCard::WallpaperCard(const lw::WallpaperItem &item, QWidget *parent)
    : QWidget(parent), m_key(item.key), m_title(item.title), m_previewPath(item.previewPath),
      m_kind(item.kind), m_level(item.report.level) {
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setFixedHeight(150);
    setToolTip(m_title);
    setAccessibleName(QStringLiteral("%1，%2，%3").arg(m_title, lw::kindLabel(m_kind), lw::scanLevelLabel(m_level)));
    setAccessibleDescription(QStringLiteral("选择壁纸以查看详情"));
}
void WallpaperCard::setSelected(bool selected) { if (m_selected == selected) return; m_selected = selected; setAccessibleDescription(selected ? QStringLiteral("当前选中") : QStringLiteral("选择壁纸以查看详情")); update(); }
void WallpaperCard::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    const QRectF card = QRectF(rect()).adjusted(0.75, 0.75, -0.75, -0.75);
    QPainterPath cardPath; cardPath.addRoundedRect(card, 14, 14);
    QColor bg = m_selected ? QColor(0x13, 0x28, 0x23) : (m_hovered ? QColor(0x13, 0x20, 0x1D) : QColor(0x0E, 0x16, 0x14));
    if (m_pressed && !m_selected) bg = QColor(0x0C, 0x16, 0x13);
    p.fillPath(cardPath, bg);
    QColor bcol = m_selected ? Theme::accent() : (hasFocus() ? QColor(0x4C, 0xA7, 0x92) : (m_hovered ? Theme::borderStrong() : Theme::border()));
    p.setPen(QPen(bcol, m_selected ? 1.4 : 1.0));
    p.setBrush(Qt::NoBrush);
    p.drawPath(cardPath);

    const qreal pad = 7;
    const QRectF thumb(pad, pad, width() - pad * 2, 88);
    QPainterPath thumbPath; thumbPath.addRoundedRect(thumb, 10, 10);
    p.save();
    p.setClipPath(thumbPath);
    const QPixmap pm = coverPixmap(m_previewPath, QSize(int(thumb.width() * devicePixelRatioF()), int(thumb.height() * devicePixelRatioF())));
    if (!pm.isNull()) {
        QPixmap logical = pm; logical.setDevicePixelRatio(devicePixelRatioF());
        drawCover(p, thumb, logical);
    } else {
        const QColor kc = Theme::kindColor(m_kind);
        QLinearGradient grad(thumb.topLeft(), thumb.bottomRight());
        grad.setColorAt(0.0, QColor(kc.red() / 4 + 0x0A, kc.green() / 4 + 0x12, kc.blue() / 4 + 0x10));
        grad.setColorAt(1.0, QColor(0x0B, 0x14, 0x12));
        p.fillRect(thumb, grad);
        QRadialGradient glow(QPointF(thumb.center().x() + thumb.width() * 0.22, thumb.center().y() - 8), thumb.height() * 0.65);
        QColor gc = kc; gc.setAlpha(66); glow.setColorAt(0, gc); gc.setAlpha(0); glow.setColorAt(1, gc);
        p.setBrush(glow); p.setPen(Qt::NoPen); p.drawEllipse(thumb.adjusted(-20, -20, 20, 20));
        p.setFont(Theme::font(24, 700));
        QColor kc2 = kc; kc2.setAlpha(185); p.setPen(kc2);
        p.drawText(thumb, Qt::AlignCenter, lw::kindShortLabel(m_kind));
    }
    // Soft bottom shade keeps overlays readable over bright previews.
    QLinearGradient shade(thumb.topLeft(), thumb.bottomLeft());
    shade.setColorAt(0.45, QColor(0, 0, 0, 0)); shade.setColorAt(1.0, QColor(0, 0, 0, 95));
    p.fillRect(thumb, shade);
    p.restore();

    const QColor kc = Theme::kindColor(m_kind);
    drawPill(p, QPointF(thumb.left() + 7, thumb.top() + 7), lw::kindShortLabel(m_kind), Theme::accentInk(), kc, 10, 20);
    if (m_level == lw::ScanLevel::Blocked) {
        drawPill(p, QPointF(thumb.right() - 58, thumb.top() + 7), QStringLiteral("已阻止"), QColor(0xFF, 0xE9, 0xE9), QColor(0xC7, 0x3D, 0x46, 235), 10, 20);
    } else {
        const QColor sc = Theme::levelColor(m_level);
        const QPointF c(thumb.right() - 15, thumb.top() + 16);
        p.setPen(Qt::NoPen); p.setBrush(QColor(7, 16, 14, 190)); p.drawEllipse(c, 8, 8);
        p.setBrush(sc); p.drawEllipse(c, 4, 4);
    }

    const QRectF titleRect(pad + 3, thumb.bottom() + 9, width() - pad * 2 - 6, 36);
    const QColor titleColor = m_level == lw::ScanLevel::Blocked ? QColor(0xE0, 0xA9, 0xA9) : (m_selected ? Theme::text() : QColor(0xDC, 0xE9, 0xE4));
    drawElidedLines(p, titleRect, m_title, Theme::font(12, m_selected ? 600 : 500), titleColor, 2);
}
void WallpaperCard::mousePressEvent(QMouseEvent *e) { if (e->button() == Qt::LeftButton) { m_pressed = true; update(); e->accept(); } else QWidget::mousePressEvent(e); }
void WallpaperCard::mouseReleaseEvent(QMouseEvent *e) {
    if (e->button() == Qt::LeftButton) {
        const bool was = m_pressed; m_pressed = false; update();
        if (was && rect().contains(e->position().toPoint())) emit clicked(m_key);
        e->accept(); return;
    }
    QWidget::mouseReleaseEvent(e);
}
void WallpaperCard::enterEvent(QEnterEvent *e) { m_hovered = true; update(); QWidget::enterEvent(e); }
void WallpaperCard::leaveEvent(QEvent *e) { m_hovered = false; m_pressed = false; update(); QWidget::leaveEvent(e); }
void WallpaperCard::keyPressEvent(QKeyEvent *e) { if (e->key() == Qt::Key_Space || e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) { emit clicked(m_key); e->accept(); return; } QWidget::keyPressEvent(e); }
void WallpaperCard::focusInEvent(QFocusEvent *e) { QWidget::focusInEvent(e); update(); }
void WallpaperCard::focusOutEvent(QFocusEvent *e) { QWidget::focusOutEvent(e); update(); }

// ---------------- PreviewWidget ----------------
PreviewWidget::PreviewWidget(QWidget *parent) : QWidget(parent) {
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setFixedHeight(244);
    setAccessibleName(QStringLiteral("壁纸预览"));
}
void PreviewWidget::setItem(const lw::WallpaperItem *item) {
    if (item) {
        m_previewPath = item->previewPath;
        m_typeLabel = item->typeLabel();
        m_kind = item->kind;
        m_level = item->report.level;
        m_hasItem = true;
    } else {
        m_previewPath.clear();
        m_typeLabel.clear();
        m_kind = lw::WallpaperKind::Unsupported;
        m_level = lw::ScanLevel::Unscanned;
        m_hasItem = false;
    }
    update();
}
void PreviewWidget::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    QPainterPath clip; clip.addRoundedRect(r, 15, 15);
    p.save(); p.setClipPath(clip);
    p.fillRect(r, QColor(0x0B, 0x14, 0x12));
    if (!m_hasItem) {
        QLinearGradient g(r.topLeft(), r.bottomRight());
        g.setColorAt(0, QColor(0x10, 0x2A, 0x25)); g.setColorAt(0.55, QColor(0x0D, 0x1B, 0x18)); g.setColorAt(1, QColor(0x09, 0x11, 0x10));
        p.fillRect(r, g);
        QRadialGradient rg(QPointF(r.left() + r.width() * 0.72, r.top() + r.height() * 0.2), r.width() * 0.65);
        rg.setColorAt(0, QColor(0x5D, 0xDD, 0xBC, 52)); rg.setColorAt(1, QColor(0x5D, 0xDD, 0xBC, 0));
        p.fillRect(r, rg);
        p.setFont(Theme::font(18, 700)); p.setPen(QColor(0xD7, 0xE8, 0xE2));
        p.drawText(QRectF(22, r.center().y() - 26, r.width() - 44, 30), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("选择一张壁纸"));
        p.setFont(Theme::font(12, 400)); p.setPen(QColor(0x86, 0x9C, 0x95));
        p.drawText(QRectF(22, r.center().y() + 6, r.width() - 44, 24), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("在左侧浏览，或导入 Steam 订阅库"));
        p.restore();
        p.setPen(QPen(Theme::border(), 1)); p.setBrush(Qt::NoBrush); p.drawPath(clip);
        return;
    }
    const QSize target(int(r.width() * devicePixelRatioF()), int(r.height() * devicePixelRatioF()));
    QPixmap pm = coverPixmap(m_previewPath, target);
    pm.setDevicePixelRatio(devicePixelRatioF());
    if (!pm.isNull()) {
        drawCover(p, r, pm);
    } else {
        const QColor kc = Theme::kindColor(m_kind);
        QLinearGradient g(r.topLeft(), r.bottomRight());
        g.setColorAt(0, QColor(kc.red() / 3 + 0x08, kc.green() / 3 + 0x14, kc.blue() / 3 + 0x12)); g.setColorAt(1, QColor(0x09, 0x12, 0x10));
        p.fillRect(r, g);
        QRadialGradient rg(QPointF(r.center().x(), r.center().y()), r.width() * 0.48);
        QColor c1 = kc; c1.setAlpha(65); rg.setColorAt(0, c1); c1.setAlpha(0); rg.setColorAt(1, c1);
        p.fillRect(r, rg);
        p.setFont(Theme::font(34, 700)); QColor c2 = kc; c2.setAlpha(195); p.setPen(c2);
        p.drawText(r.adjusted(0, -12, 0, -12), Qt::AlignCenter, lw::kindShortLabel(m_kind));
        p.setFont(Theme::font(12, 400)); p.setPen(QColor(0x87, 0x9D, 0x95));
        p.drawText(r.adjusted(0, 44, 0, 0), Qt::AlignCenter, QStringLiteral("此项目没有预览图"));
    }
    QLinearGradient shade(r.topLeft(), r.bottomLeft());
    shade.setColorAt(0.55, QColor(0, 0, 0, 0)); shade.setColorAt(1, QColor(0, 0, 0, 65));
    p.fillRect(r, shade);
    p.restore();
    p.setPen(QPen(QColor(255, 255, 255, 22), 1)); p.setBrush(Qt::NoBrush); p.drawPath(clip);
    const QColor kc = Theme::kindColor(m_kind);
    drawPill(p, QPointF(r.left() + 14, r.top() + 14), m_typeLabel, Theme::accentInk(), kc, 11, 24);
    if (m_level == lw::ScanLevel::Blocked) {
        drawPill(p, QPointF(r.right() - 82, r.top() + 14), QStringLiteral("已阻止"), QColor(0xFF, 0xEA, 0xEA), QColor(0xBC, 0x36, 0x40, 240), 11, 24);
    }
}

// ---------------- SpinnerWidget ----------------
SpinnerWidget::SpinnerWidget(QWidget *parent) : QWidget(parent), m_timer(new QTimer(this)) {
    setFixedSize(44, 44);
    m_timer->setInterval(16);
    connect(m_timer, &QTimer::timeout, this, [this]() { m_angle = (m_angle + 6) % 360; update(); });
}
void SpinnerWidget::showEvent(QShowEvent *e) { QWidget::showEvent(e); m_timer->start(); }
void SpinnerWidget::hideEvent(QHideEvent *e) { m_timer->stop(); QWidget::hideEvent(e); }
void SpinnerWidget::paintEvent(QPaintEvent *) {
    QPainter p(this); p.setRenderHint(QPainter::Antialiasing, true);
    const QRectF r = QRectF(rect()).adjusted(5, 5, -5, -5);
    p.setPen(QPen(QColor(0x28, 0x46, 0x3E), 4, Qt::SolidLine, Qt::RoundCap));
    p.drawEllipse(r);
    QPen pen(Theme::accent(), 4, Qt::SolidLine, Qt::RoundCap);
    p.setPen(pen);
    p.drawArc(r, -m_angle * 16, 105 * 16);
}

// ---------------- BusyOverlay ----------------
BusyOverlay::BusyOverlay(QWidget *parent) : QWidget(parent) {
    setAttribute(Qt::WA_StyledBackground, false);
    setAutoFillBackground(false);
    setFocusPolicy(Qt::StrongFocus);
    auto *outer = new QVBoxLayout(this);
    outer->setAlignment(Qt::AlignCenter);
    auto *card = new QFrame(this);
    card->setObjectName(QStringLiteral("busyCard"));
    card->setFixedWidth(420);
    card->setStyleSheet(QStringLiteral("QFrame#busyCard { background-color: #111C19; border: 1px solid #2A423A; border-radius: 18px; }"));
    auto *lay = new QVBoxLayout(card);
    lay->setContentsMargins(28, 24, 28, 24);
    lay->setSpacing(6);
    m_spinner = new SpinnerWidget(card);
    lay->addWidget(m_spinner, 0, Qt::AlignHCenter);
    lay->addSpacing(8);
    m_title = new QLabel(card);
    m_title->setAlignment(Qt::AlignCenter);
    m_title->setFont(Theme::font(16, 700));
    m_title->setStyleSheet(QStringLiteral("color: #F2FAF7;"));
    lay->addWidget(m_title);
    m_subtitle = new QLabel(card);
    m_subtitle->setAlignment(Qt::AlignCenter);
    m_subtitle->setWordWrap(true);
    m_subtitle->setFont(Theme::font(12, 400));
    m_subtitle->setStyleSheet(QStringLiteral("color: #8CA39B;"));
    lay->addWidget(m_subtitle);
    outer->addWidget(card);
    hide();
}
void BusyOverlay::setMessage(const QString &title, const QString &subtitle) { m_title->setText(title); m_subtitle->setText(subtitle); }
void BusyOverlay::showOverlay(const QString &title, const QString &subtitle) { setMessage(title, subtitle); show(); raise(); setFocus(); }
void BusyOverlay::hideOverlay() { hide(); }
void BusyOverlay::paintEvent(QPaintEvent *) { QPainter p(this); p.fillRect(rect(), QColor(4, 8, 7, 220)); }
void BusyOverlay::mousePressEvent(QMouseEvent *e) { e->accept(); }
void BusyOverlay::mouseReleaseEvent(QMouseEvent *e) { e->accept(); }
