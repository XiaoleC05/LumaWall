#pragma once

#include "core/models.h"

#include <QAbstractButton>
#include <QColor>
#include <QIcon>
#include <QPixmap>
#include <QPropertyAnimation>
#include <QString>
#include <QWidget>

class QLabel;
class QTimer;

enum class LineIcon { Search, Shield, Folder, Play, Next, Timer, Lock, Mute, App, Check, Alert, Plus };
QPixmap lineIconPixmap(LineIcon icon, const QColor &color, int size = 18);
QIcon lineIcon(LineIcon icon, const QColor &color, int size = 18);
QPixmap coverPixmap(const QString &path, const QSize &target, bool exactTarget = true);

class ToggleSwitch : public QAbstractButton {
    Q_OBJECT
    Q_PROPERTY(qreal knob READ knob WRITE setKnob)
public:
    explicit ToggleSwitch(QWidget *parent = nullptr);
    qreal knob() const { return m_knob; }
    void setKnob(qreal v);
    QSize sizeHint() const override { return QSize(46, 26); }
protected:
    void paintEvent(QPaintEvent *) override;
    void checkStateSet() override;
    void nextCheckState() override;
private:
    qreal m_knob = 0.0;
    QPropertyAnimation m_anim;
};

class WallpaperCard : public QWidget {
    Q_OBJECT
public:
    explicit WallpaperCard(const lw::WallpaperItem &item, QWidget *parent = nullptr);
    QString key() const { return m_key; }
    void setSelected(bool selected);
    QSize sizeHint() const override { return QSize(210, 150); }
    QSize minimumSizeHint() const override { return QSize(156, 150); }
signals:
    void clicked(const QString &key);
protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void enterEvent(QEnterEvent *e) override;
    void leaveEvent(QEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void focusInEvent(QFocusEvent *e) override;
    void focusOutEvent(QFocusEvent *e) override;
private:
    // Only the fields paintEvent needs: full scan reports are expensive to copy per card.
    QString m_key;
    QString m_title;
    QString m_previewPath;
    lw::WallpaperKind m_kind = lw::WallpaperKind::Unsupported;
    lw::ScanLevel m_level = lw::ScanLevel::Unscanned;
    bool m_selected = false;
    bool m_hovered = false;
    bool m_pressed = false;
};

class PreviewWidget : public QWidget {
    Q_OBJECT
public:
    explicit PreviewWidget(QWidget *parent = nullptr);
    void setItem(const lw::WallpaperItem *item);
    QSize sizeHint() const override { return QSize(460, 250); }
    QSize minimumSizeHint() const override { return QSize(280, 210); }
protected:
    void paintEvent(QPaintEvent *) override;
private:
    QString m_previewPath;
    QString m_typeLabel;
    lw::WallpaperKind m_kind = lw::WallpaperKind::Unsupported;
    lw::ScanLevel m_level = lw::ScanLevel::Unscanned;
    bool m_hasItem = false;
};

class SpinnerWidget : public QWidget {
    Q_OBJECT
public:
    explicit SpinnerWidget(QWidget *parent = nullptr);
    QSize sizeHint() const override { return QSize(42, 42); }
protected:
    void paintEvent(QPaintEvent *) override;
    void showEvent(QShowEvent *e) override;
    void hideEvent(QHideEvent *e) override;
private:
    QTimer *m_timer = nullptr;
    int m_angle = 0;
};

class BusyOverlay : public QWidget {
    Q_OBJECT
public:
    explicit BusyOverlay(QWidget *parent = nullptr);
    void setMessage(const QString &title, const QString &subtitle);
    void showOverlay(const QString &title, const QString &subtitle);
    void hideOverlay();
protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
private:
    SpinnerWidget *m_spinner = nullptr;
    QLabel *m_title = nullptr;
    QLabel *m_subtitle = nullptr;
};
