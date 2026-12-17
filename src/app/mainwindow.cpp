#include "mainwindow.h"

#include "enginemanager.h"
#include "theme.h"
#include "uiwidgets.h"
#include "core/autostart.h"
#include "core/rotation.h"
#include "core/securityscanner.h"
#include "core/steamimporter.h"

#include <QAction>
#include <QApplication>
#include <QButtonGroup>
#include <QCloseEvent>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetrics>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QProcess>
#include <QPixmapCache>
#include <QPushButton>
#include <QRandomGenerator>
#include <QResizeEvent>
#include <QScrollBar>
#include <QScrollArea>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrent>
#include <algorithm>

#ifdef Q_OS_WIN
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dwmapi.h>
#include <shellapi.h>
#endif

using lw::EngineManager;
using lw::foregroundIsFullscreen;

namespace {

constexpr int kIntervalValues[] = {15, 30, 60, 120};
constexpr int kFilterAll = 0, kFilterScene = 1, kFilterVideo = 2, kFilterWeb = 3, kFilterImage = 4, kFilterBlocked = 5;
// Fullscreen must remain foreground for three 750ms ticks before pausing. Brief fullscreen
// transitions (alt-tab, screenshot overlay, task switcher) no longer stop the wallpaper.
constexpr int kFullscreenConfirmTicks = 3;

QString elapsedText(qint64 ms) {
    const qint64 secs = qMax<qint64>(0, (ms + 999) / 1000);
    const qint64 m = secs / 60;
    const qint64 s = secs % 60;
    if (m >= 60) return QStringLiteral("%1:%2:%3").arg(m / 60).arg((m % 60), 2, 10, QLatin1Char('0')).arg(s, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1:%2").arg(m, 2, 10, QLatin1Char('0')).arg(s, 2, 10, QLatin1Char('0'));
}
QString mbText(quint64 bytes) {
    if (bytes == 0) return QStringLiteral("— MB");
    const double mb = double(bytes) / (1024.0 * 1024.0);
    return QStringLiteral("%1 MB").arg(mb, 0, 'f', mb < 10.0 ? 1 : 0);
}
QString shortTitle(const QString &s, int maxChars = 16) {
    const QString t = s.simplified();
    return t.size() > maxChars ? t.left(maxChars - 1) + QStringLiteral("…") : t;
}

} // namespace

MainWindow::MainWindow(const QString &dataDir, const QString &engineDir, QWidget *parent)
    : QMainWindow(parent), m_store(dataDir) {
    setWindowTitle(QStringLiteral("LumaWall 轻壁"));
    setWindowIcon(Theme::appIcon());
    resize(1320, 850);
    setMinimumSize(1200, 790);

    m_engine = new EngineManager(engineDir, m_store.logDir(), this);
    connect(m_engine, &EngineManager::started, this, &MainWindow::onEngineStarted);
    connect(m_engine, &EngineManager::failed, this, &MainWindow::onEngineFailed);
    connect(m_engine, &EngineManager::unexpectedExit, this, &MainWindow::onEngineUnexpectedExit);

    const lw::LoadResult loaded = m_store.load();
    m_settings = loaded.settings;
    m_items = loaded.library;
    sortLibrary();

    const int activeIdx = indexOfKey(m_settings.activeKey);
    if (activeIdx < 0 || !m_items.at(activeIdx).canApply()) {
        m_settings.activeKey.clear();
    }
    if (m_selectedKey.isEmpty()) {
        if (!m_settings.activeKey.isEmpty()) m_selectedKey = m_settings.activeKey;
        else {
            for (const lw::WallpaperItem &i : m_items) { if (i.canApply()) { m_selectedKey = i.key; break; } }
            if (m_selectedKey.isEmpty() && !m_items.isEmpty()) m_selectedKey = m_items.first().key;
        }
    }
    m_autoStartOn = lw::autoStartEnabled();

    m_playbackTimer = new QTimer(this);
    m_playbackTimer->setInterval(250);
    connect(m_playbackTimer, &QTimer::timeout, this, &MainWindow::onPlaybackTick);
    m_playbackTimer->start();

    m_fullscreenTimer = new QTimer(this);
    m_fullscreenTimer->setInterval(750);
    connect(m_fullscreenTimer, &QTimer::timeout, this, &MainWindow::onFullscreenTick);
    m_fullscreenTimer->start();

    m_memoryTimer = new QTimer(this);
    m_memoryTimer->setInterval(2000);
    connect(m_memoryTimer, &QTimer::timeout, this, &MainWindow::onMemoryTick);

    m_toastTimer = new QTimer(this);
    m_toastTimer->setSingleShot(true);
    m_toastTimer->setInterval(3600);
    connect(m_toastTimer, &QTimer::timeout, this, [this]() { if (m_toast) m_toast->hide(); });

    m_importWatcher = new QFutureWatcher<ImportOutcome>(this);
    connect(m_importWatcher, &QFutureWatcher<ImportOutcome>::finished, this, &MainWindow::onImportFinished);
    m_defenderWatcher = new QFutureWatcher<DefenderOutcome>(this);
    connect(m_defenderWatcher, &QFutureWatcher<DefenderOutcome>::finished, this, &MainWindow::onDefenderFinished);
    setupTray();

    QTimer::singleShot(380, this, [this, warnings = loaded.warnings]() {
        if (!warnings.isEmpty()) showToast(warnings.join(QStringLiteral("；")), QStringLiteral("warn"));
        const lw::WallpaperItem *active = activeItem();
        if (m_settings.playbackEnabled && active && active->canApply()) {
            QString why;
            if (!m_engine->workerAvailable(&why)) {
                m_engineFailed = true;
                showToast(why, QStringLiteral("error"));
                updateStatusUi();
                return;
            }
            if (m_settings.pauseOnFullscreen && foregroundIsFullscreen()) {
                m_pausedByFullscreen = true;
                m_fsRemainingMs = intervalMs();
                m_nextSwitchAtMs = 0;
            } else {
                m_fullscreenSightings = 0;
                startActiveEngine();
                resetRotationTimer();
            }
            updatePlaybackUi();
            updateStatusUi();
        }
        updateMemoryUi();
        if (!m_uiBuilt) trimWorkingSet();
    });
}

MainWindow::~MainWindow() {
    if (m_tray) m_tray->hide();
    if (m_engine) m_engine->stop(false);
}

QString MainWindow::dataDir() const { return m_store.dataDir(); }

void MainWindow::ensureUiBuilt() {
    if (m_uiBuilt) return;
    buildUi();
    m_uiBuilt = true;
    if (m_searchEdit && !m_searchText.isEmpty()) {
        QSignalBlocker block(m_searchEdit);
        m_searchEdit->setText(m_searchText);
    }
    if (m_filterGroup && m_filterGroup->button(m_filterId)) m_filterGroup->button(m_filterId)->setChecked(true);
    rebuildLibraryCards();
    if (m_memoryTimer && !m_memoryTimer->isActive()) m_memoryTimer->start();
    updatePlaybackUi();
    updateDetail();
    updateMemoryUi();
    updateStatusUi();
}

void MainWindow::tearDownUi() {
    if (m_memoryTimer) m_memoryTimer->stop();
    if (m_toastTimer) m_toastTimer->stop();
    m_cards.clear();
    m_cardsContent = nullptr;
    m_cardsGrid = nullptr;
    m_visibleCardCount = 0;
    m_gridRowStretch = -1;
    m_applyButtonSignature.clear();
    m_lastCountdown.clear();
    m_presetChips.clear();
    if (m_filterGroup) {
        delete m_filterGroup;
        m_filterGroup = nullptr;
    }
    QWidget *old = takeCentralWidget();
    m_uiBuilt = false;
    m_statusPill = nullptr; m_addBtn = nullptr; m_importBtn = nullptr;
    m_countLabel = nullptr; m_searchEdit = nullptr; m_libraryStack = nullptr; m_libraryScroll = nullptr;
    m_emptyPage = nullptr; m_emptyIcon = nullptr; m_emptyTitle = nullptr; m_emptyText = nullptr;
    m_emptyPrimary = nullptr; m_emptySecondary = nullptr;
    m_preview = nullptr; m_detailTitle = nullptr; m_detailMeta = nullptr;
    m_securityBox = nullptr; m_secBadge = nullptr; m_secSummary = nullptr; m_findingsLayout = nullptr;
    m_secFoot = nullptr; m_defenderBtn = nullptr; m_applyBtn = nullptr; m_openBtn = nullptr;
    m_playToggle = nullptr; m_autoToggle = nullptr; m_shuffleToggle = nullptr; m_fullscreenToggle = nullptr;
    m_trayToggle = nullptr; m_autoStartToggle = nullptr;
    m_nowTitle = nullptr; m_nowStatus = nullptr; m_nowDot = nullptr; m_nextBtn = nullptr;
    m_intervalSpin = nullptr; m_memTotal = nullptr; m_memBreakdown = nullptr;
    m_busyOverlay = nullptr; m_toast = nullptr;
    m_hwndStyled = false;
    if (old) {
        old->hide();
        delete old;
    }
    QPixmapCache::clear();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    trimWorkingSet();
}

void MainWindow::trimWorkingSet() {
#ifdef Q_OS_WIN
    // UI is hidden: hand its physical pages back to Windows until the window is reopened.
    SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));
#endif
}

void MainWindow::showAndActivate() {
    ensureUiBuilt();
    if (isMinimized()) showNormal(); else show();
    raise();
    activateWindow();
    updatePlaybackUi();
    updateDetail();
    updateMemoryUi();
    updateStatusUi();
}

void MainWindow::quitApplication() {
    if (m_quitting) return;
    m_quitting = true;
    saveSettings();
    saveLibrary();
    if (m_engine) m_engine->stop(true);
    if (m_tray) m_tray->hide();
    close();
    QCoreApplication::quit();
}

void MainWindow::setupTray() {
    if (!QSystemTrayIcon::isSystemTrayAvailable()) return;
    m_tray = new QSystemTrayIcon(Theme::appIcon(), this);
    m_tray->setToolTip(QStringLiteral("LumaWall 轻壁"));
    m_trayMenu = new QMenu(this);
    QAction *openAction = m_trayMenu->addAction(QStringLiteral("打开 LumaWall"));
    connect(openAction, &QAction::triggered, this, &MainWindow::showAndActivate);
    m_trayMenu->addSeparator();
    QAction *quitAction = m_trayMenu->addAction(QStringLiteral("退出 LumaWall"));
    connect(quitAction, &QAction::triggered, this, &MainWindow::quitApplication);
    m_tray->setContextMenu(m_trayMenu);
    connect(m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) showAndActivate();
    });
    m_tray->show();
}

void MainWindow::hideToTray() {
    saveSettings();
    saveLibrary();
    hide();
    tearDownUi();
    showTrayHintOnce();
}

void MainWindow::showTrayHintOnce() {
    if (m_trayHintShown || !m_tray) return;
    m_trayHintShown = true;
    m_tray->showMessage(QStringLiteral("LumaWall 仍在运行"), QStringLiteral("壁纸会继续播放；右键托盘图标可打开或退出。"), QSystemTrayIcon::Information, 3500);
}

void MainWindow::applyHwndTheme() {
#ifdef Q_OS_WIN
    const HWND hwnd = reinterpret_cast<HWND>(winId());
    if (!hwnd) return;
    const BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark));
    const COLORREF caption = RGB(10, 15, 14);
    const COLORREF textColor = RGB(240, 247, 244);
    DwmSetWindowAttribute(hwnd, 35, &caption, sizeof(caption));
    DwmSetWindowAttribute(hwnd, 36, &textColor, sizeof(textColor));
#endif
}

void MainWindow::showEvent(QShowEvent *event) {
    QMainWindow::showEvent(event);
    if (!m_hwndStyled) { m_hwndStyled = true; applyHwndTheme(); }
    positionOverlays();
}

void MainWindow::resizeEvent(QResizeEvent *event) {
    QMainWindow::resizeEvent(event);
    positionOverlays();
}

void MainWindow::positionOverlays() {
    QWidget *root = centralWidget();
    if (!root) return;
    if (m_busyOverlay) m_busyOverlay->setGeometry(root->rect());
    if (m_toast && m_toast->isVisible()) {
        m_toast->adjustSize();
        m_toast->move((root->width() - m_toast->width()) / 2, root->height() - m_toast->height() - 18);
    }
}

void MainWindow::buildUi() {
    auto *root = new QWidget(this);
    root->setObjectName(QStringLiteral("root"));
    setCentralWidget(root);
    auto *main = new QVBoxLayout(root);
    main->setContentsMargins(22, 14, 22, 18);
    main->setSpacing(12);
    main->addWidget(buildHeader());
    auto *body = new QHBoxLayout();
    body->setSpacing(16);
    body->addWidget(buildLibraryPanel(), 0);
    body->addWidget(buildDetailPanel(), 1);
    body->addWidget(buildControlPanel(), 0);
    main->addLayout(body, 1);

    m_busyOverlay = new BusyOverlay(root);
    m_busyOverlay->setGeometry(root->rect());
    m_busyOverlay->hide();

    m_toast = new QLabel(root);
    m_toast->setAlignment(Qt::AlignCenter);
    m_toast->setFont(Theme::font(12, 600));
    m_toast->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    m_toast->hide();
}

QWidget *MainWindow::buildHeader() {
    auto *w = new QWidget(this);
    w->setFixedHeight(58);
    auto *lay = new QHBoxLayout(w);
    lay->setContentsMargins(2, 0, 2, 0);
    lay->setSpacing(11);

    auto *logo = new QLabel(w);
    logo->setPixmap(Theme::logoPixmap(36));
    logo->setFixedSize(36, 36);
    lay->addWidget(logo);

    auto *brand = new QVBoxLayout();
    brand->setSpacing(0);
    brand->setContentsMargins(0, 0, 0, 0);
    auto *brandTitle = new QLabel(QStringLiteral("LumaWall"), w);
    QFont bf(QStringLiteral("Segoe UI"));
    bf.setPixelSize(21); bf.setWeight(QFont::Bold); bf.setLetterSpacing(QFont::AbsoluteSpacing, 0.2);
    brandTitle->setFont(bf);
    brandTitle->setStyleSheet(QStringLiteral("color: #F3FAF7;"));
    auto *tagline = new QLabel(QStringLiteral("轻壁 · 本地动态桌面"), w);
    tagline->setProperty("role", "caption");
    tagline->setFont(Theme::font(11, 400));
    brand->addWidget(brandTitle);
    brand->addWidget(tagline);
    lay->addLayout(brand);
    lay->addStretch(1);

    m_statusPill = new QLabel(QStringLiteral("● 空闲"), w);
    m_statusPill->setObjectName(QStringLiteral("statusPill"));
    m_statusPill->setAlignment(Qt::AlignCenter);
    m_statusPill->setFixedHeight(30);
    m_statusPill->setFont(Theme::font(12, 600));
    m_statusPill->setStyleSheet(QStringLiteral("QLabel#statusPill { background-color: #14201D; color: #A4BAB2; border: 1px solid #243A33; border-radius: 15px; padding: 0 13px; }"));
    lay->addWidget(m_statusPill);

    m_addBtn = new QPushButton(QStringLiteral("添加本地"), w);
    m_addBtn->setObjectName(QStringLiteral("addLocalButton"));
    m_addBtn->setIcon(lineIcon(LineIcon::Plus, Theme::text(), 16));
    m_addBtn->setIconSize(QSize(16, 16));
    m_addBtn->setCursor(Qt::PointingHandCursor);
    m_addBtn->setFixedHeight(36);
    m_addBtn->setToolTip(QStringLiteral("添加本地图片、GIF、视频、网页或场景文件夹"));
    m_addBtn->setAccessibleName(QStringLiteral("添加本地壁纸"));
    lay->addWidget(m_addBtn);

    m_importBtn = new QPushButton(QStringLiteral("一键导入 Steam 订阅"), w);
    m_importBtn->setObjectName(QStringLiteral("importSteamButton"));
    m_importBtn->setProperty("variant", "primary");
    m_importBtn->setIcon(lineIcon(LineIcon::Folder, Theme::accentInk(), 17));
    m_importBtn->setIconSize(QSize(17, 17));
    m_importBtn->setCursor(Qt::PointingHandCursor);
    m_importBtn->setFixedHeight(36);
    m_importBtn->setToolTip(QStringLiteral("读取本机已下载的 Wallpaper Engine 创意工坊订阅，自动做安全检查后导入"));
    m_importBtn->setAccessibleName(QStringLiteral("一键导入 Steam 已订阅壁纸"));
    lay->addWidget(m_importBtn);

    connect(m_addBtn, &QPushButton::clicked, this, [this]() {
        QMenu menu(this);
        QAction *files = menu.addAction(lineIcon(LineIcon::Plus, Theme::secondary(), 15), QStringLiteral("添加壁纸文件…"));
        QAction *folder = menu.addAction(lineIcon(LineIcon::Folder, Theme::secondary(), 15), QStringLiteral("添加壁纸文件夹…"));
        QAction *chosen = menu.exec(m_addBtn->mapToGlobal(QPoint(0, m_addBtn->height() + 6)));
        if (chosen == files) onAddFiles();
        else if (chosen == folder) onAddFolder();
    });
    connect(m_importBtn, &QPushButton::clicked, this, &MainWindow::onImportSteam);
    return w;
}

QWidget *MainWindow::buildLibraryPanel() {
    auto *panel = new QFrame(this);
    panel->setProperty("panel", true);
    panel->setFixedWidth(438);
    auto *lay = new QVBoxLayout(panel);
    lay->setContentsMargins(16, 14, 12, 12);
    lay->setSpacing(9);

    auto *head = new QHBoxLayout();
    head->setSpacing(8);
    auto *title = new QLabel(QStringLiteral("我的壁纸"), panel);
    title->setProperty("role", "section");
    title->setFont(Theme::font(17, 700));
    m_countLabel = new QLabel(QStringLiteral("0 张"), panel);
    m_countLabel->setProperty("role", "caption");
    m_countLabel->setFont(Theme::font(12, 500));
    head->addWidget(title);
    head->addWidget(m_countLabel);
    head->addStretch(1);
    lay->addLayout(head);

    m_searchEdit = new QLineEdit(panel);
    m_searchEdit->setObjectName(QStringLiteral("searchEdit"));
    m_searchEdit->setPlaceholderText(QStringLiteral("搜索壁纸名称或工坊 ID"));
    m_searchEdit->setClearButtonEnabled(true);
    m_searchEdit->setFixedHeight(36);
    m_searchEdit->setAccessibleName(QStringLiteral("搜索壁纸"));
    m_searchEdit->addAction(lineIcon(LineIcon::Search, Theme::muted(), 16), QLineEdit::LeadingPosition);
    connect(m_searchEdit, &QLineEdit::textChanged, this, &MainWindow::onSearchChanged);
    lay->addWidget(m_searchEdit);

    auto *filters = new QHBoxLayout();
    filters->setSpacing(2);
    m_filterGroup = new QButtonGroup(this);
    m_filterGroup->setExclusive(true);
    const QStringList filterNames{QStringLiteral("全部"), QStringLiteral("场景"), QStringLiteral("视频"), QStringLiteral("网页"), QStringLiteral("图片/GIF"), QStringLiteral("已阻止")};
    for (int i = 0; i < filterNames.size(); ++i) {
        auto *chip = new QPushButton(filterNames.at(i), panel);
        chip->setProperty("variant", "chip");
        chip->setCheckable(true);
        chip->setCursor(Qt::PointingHandCursor);
        chip->setFont(Theme::font(12, 500));
        chip->setMinimumHeight(28);
        chip->setAccessibleName(QStringLiteral("筛选：%1").arg(filterNames.at(i)));
        chip->setObjectName(QStringLiteral("filterChip_%1").arg(i));
        m_filterGroup->addButton(chip, i);
        filters->addWidget(chip);
        if (i == kFilterAll) chip->setChecked(true);
    }
    filters->addStretch(1);
    lay->addLayout(filters);
    connect(m_filterGroup, &QButtonGroup::idClicked, this, &MainWindow::onFilterChanged);

    m_libraryStack = new QStackedWidget(panel);
    m_libraryStack->setStyleSheet(QStringLiteral("QStackedWidget { background: transparent; border: none; }"));
    m_libraryScroll = new QScrollArea(m_libraryStack);
    m_libraryScroll->setObjectName(QStringLiteral("libraryScroll"));
    m_libraryScroll->setWidgetResizable(true);
    m_libraryScroll->setFrameShape(QFrame::NoFrame);
    m_libraryScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_libraryScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_libraryScroll->viewport()->setStyleSheet(QStringLiteral("background: transparent;"));
    m_libraryStack->addWidget(m_libraryScroll);
    m_emptyPage = buildEmptyLibraryPage();
    m_libraryStack->addWidget(m_emptyPage);
    lay->addWidget(m_libraryStack, 1);

    auto *emptyOuter = qobject_cast<QVBoxLayout *>(m_emptyPage->layout());
    m_emptyPrimary = new QPushButton(QStringLiteral("一键导入 Steam 订阅"), m_emptyPage);
    m_emptyPrimary->setObjectName(QStringLiteral("emptyPrimaryButton"));
    m_emptyPrimary->setProperty("variant", "primary");
    m_emptyPrimary->setCursor(Qt::PointingHandCursor);
    m_emptyPrimary->setFixedHeight(38);
    m_emptyPrimary->setIcon(lineIcon(LineIcon::Folder, Theme::accentInk(), 16));
    m_emptyPrimary->setIconSize(QSize(16, 16));
    if (emptyOuter) { emptyOuter->addWidget(m_emptyPrimary, 0, Qt::AlignHCenter); emptyOuter->addSpacing(4); }
    m_emptySecondary = new QPushButton(QStringLiteral("添加本地文件"), m_emptyPage);
    m_emptySecondary->setObjectName(QStringLiteral("emptySecondaryButton"));
    m_emptySecondary->setCursor(Qt::PointingHandCursor);
    m_emptySecondary->setFixedHeight(36);
    m_emptySecondary->setIcon(lineIcon(LineIcon::Plus, Theme::text(), 15));
    m_emptySecondary->setIconSize(QSize(15, 15));
    if (emptyOuter) { emptyOuter->addWidget(m_emptySecondary, 0, Qt::AlignHCenter); emptyOuter->addStretch(2); }
    connect(m_emptyPrimary, &QPushButton::clicked, this, [this]() {
        if (m_items.isEmpty()) onImportSteam();
        else {
            if (m_searchEdit) m_searchEdit->clear();
            if (m_filterGroup && m_filterGroup->button(kFilterAll)) m_filterGroup->button(kFilterAll)->setChecked(true);
            m_filterId = kFilterAll; m_searchText.clear(); applyLibraryFilter();
        }
    });
    connect(m_emptySecondary, &QPushButton::clicked, this, &MainWindow::onAddFiles);
    return panel;
}

QWidget *MainWindow::buildEmptyLibraryPage() {
    auto *page = new QWidget(this);
    auto *outer = new QVBoxLayout(page);
    outer->setContentsMargins(18, 0, 18, 0);
    outer->setSpacing(9);
    outer->addStretch(2);
    auto *iconWrap = new QWidget(page);
    iconWrap->setFixedSize(72, 72);
    iconWrap->setStyleSheet(QStringLiteral("background-color: #12231F; border: 1px solid #234038; border-radius: 24px;"));
    auto *iconLay = new QVBoxLayout(iconWrap);
    iconLay->setContentsMargins(0, 0, 0, 0);
    m_emptyIcon = new QLabel(iconWrap);
    m_emptyIcon->setAlignment(Qt::AlignCenter);
    m_emptyIcon->setPixmap(lineIconPixmap(LineIcon::Folder, Theme::accent(), 30));
    iconLay->addWidget(m_emptyIcon);
    outer->addWidget(iconWrap, 0, Qt::AlignHCenter);
    outer->addSpacing(4);
    m_emptyTitle = new QLabel(QStringLiteral("还没有壁纸"), page);
    m_emptyTitle->setAlignment(Qt::AlignCenter);
    m_emptyTitle->setFont(Theme::font(16, 700));
    m_emptyTitle->setStyleSheet(QStringLiteral("color: #EDF6F2;"));
    outer->addWidget(m_emptyTitle);
    m_emptyText = new QLabel(page);
    m_emptyText->setAlignment(Qt::AlignCenter);
    m_emptyText->setWordWrap(true);
    m_emptyText->setFont(Theme::font(12, 400));
    m_emptyText->setStyleSheet(QStringLiteral("color: #80968E; line-height: 150%;"));
    outer->addWidget(m_emptyText);
    outer->addSpacing(10);
    return page;
}

QWidget *MainWindow::buildDetailPanel() {
    auto *panel = new QFrame(this);
    panel->setProperty("panel", true);
    auto *lay = new QVBoxLayout(panel);
    lay->setContentsMargins(16, 14, 16, 14);
    lay->setSpacing(9);

    m_preview = new PreviewWidget(panel);
    lay->addWidget(m_preview);

    m_detailTitle = new QLabel(QStringLiteral("从左侧选择一张壁纸"), panel);
    m_detailTitle->setObjectName(QStringLiteral("detailTitle"));
    m_detailTitle->setFont(Theme::font(21, 700));
    m_detailTitle->setWordWrap(true);
    m_detailTitle->setStyleSheet(QStringLiteral("color: #F3FAF7;"));
    m_detailTitle->setMinimumHeight(30);
    m_detailTitle->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    lay->addWidget(m_detailTitle);

    m_detailMeta = new QLabel(panel);
    m_detailMeta->setObjectName(QStringLiteral("detailMeta"));
    m_detailMeta->setProperty("role", "caption");
    m_detailMeta->setFont(Theme::font(12, 500));
    m_detailMeta->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    lay->addWidget(m_detailMeta);

    m_securityBox = new QFrame(panel);
    m_securityBox->setObjectName(QStringLiteral("securityBox"));
    auto *sec = new QVBoxLayout(m_securityBox);
    sec->setContentsMargins(13, 11, 13, 10);
    sec->setSpacing(6);

    auto *secHead = new QHBoxLayout();
    secHead->setSpacing(6);
    auto *shield = new QLabel(m_securityBox);
    shield->setPixmap(lineIconPixmap(LineIcon::Shield, Theme::accent(), 18));
    shield->setFixedSize(18, 18);
    auto *secTitle = new QLabel(QStringLiteral("安全检查"), m_securityBox);
    secTitle->setFont(Theme::font(13, 700));
    secTitle->setStyleSheet(QStringLiteral("color: #E9F4F0;"));
    m_secBadge = new QLabel(m_securityBox);
    m_secBadge->setObjectName(QStringLiteral("securityBadge"));
    m_secBadge->setAlignment(Qt::AlignCenter);
    m_secBadge->setFont(Theme::font(11, 600));
    m_secBadge->setFixedHeight(22);
    secHead->addWidget(shield);
    secHead->addWidget(secTitle);
    secHead->addStretch(1);
    secHead->addWidget(m_secBadge);
    sec->addLayout(secHead);

    m_secSummary = new QLabel(m_securityBox);
    m_secSummary->setObjectName(QStringLiteral("securitySummary"));
    m_secSummary->setFont(Theme::font(13, 600));
    m_secSummary->setStyleSheet(QStringLiteral("color: #EFF8F5;"));
    m_secSummary->setWordWrap(true);
    m_secSummary->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    sec->addWidget(m_secSummary);

    m_findingsLayout = new QVBoxLayout();
    m_findingsLayout->setContentsMargins(0, 1, 0, 1);
    m_findingsLayout->setSpacing(4);
    sec->addLayout(m_findingsLayout);

    auto *secFootRow = new QHBoxLayout();
    secFootRow->setSpacing(8);
    m_secFoot = new QLabel(m_securityBox);
    m_secFoot->setObjectName(QStringLiteral("securityFoot"));
    m_secFoot->setProperty("role", "caption");
    m_secFoot->setFont(Theme::font(11, 400));
    m_secFoot->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_defenderBtn = new QPushButton(QStringLiteral("Defender 复核"), m_securityBox);
    m_defenderBtn->setObjectName(QStringLiteral("defenderButton"));
    m_defenderBtn->setProperty("variant", "small");
    m_defenderBtn->setCursor(Qt::PointingHandCursor);
    m_defenderBtn->setFixedHeight(28);
    m_defenderBtn->setToolTip(QStringLiteral("调用本机 Windows Defender 做自定义扫描；不会上传文件"));
    m_defenderBtn->setAccessibleName(QStringLiteral("使用 Windows Defender 复核当前壁纸"));
    m_defenderBtn->setIcon(lineIcon(LineIcon::Shield, Theme::secondary(), 14));
    m_defenderBtn->setIconSize(QSize(14, 14));
    secFootRow->addWidget(m_secFoot, 1);
    secFootRow->addWidget(m_defenderBtn, 0, Qt::AlignRight);
    sec->addLayout(secFootRow);
    lay->addWidget(m_securityBox);
    lay->addStretch(1);

    auto *actions = new QHBoxLayout();
    actions->setSpacing(8);
    m_applyBtn = new QPushButton(QStringLiteral("设为桌面壁纸"), panel);
    m_applyBtn->setObjectName(QStringLiteral("applyButton"));
    m_applyBtn->setProperty("variant", "primary");
    m_applyBtn->setCursor(Qt::PointingHandCursor);
    m_applyBtn->setFixedHeight(42);
    m_applyBtn->setIcon(lineIcon(LineIcon::Play, Theme::accentInk(), 16));
    m_applyBtn->setIconSize(QSize(16, 16));
    m_applyBtn->setAccessibleName(QStringLiteral("设为桌面壁纸"));
    m_applyBtn->setFont(Theme::font(13, 700));
    actions->addWidget(m_applyBtn, 1);
    m_openBtn = new QPushButton(QStringLiteral("打开位置"), panel);
    m_openBtn->setObjectName(QStringLiteral("openLocationButton"));
    m_openBtn->setCursor(Qt::PointingHandCursor);
    m_openBtn->setFixedHeight(42);
    m_openBtn->setIcon(lineIcon(LineIcon::Folder, Theme::text(), 16));
    m_openBtn->setIconSize(QSize(16, 16));
    m_openBtn->setAccessibleName(QStringLiteral("打开壁纸位置"));
    actions->addWidget(m_openBtn);
    lay->addLayout(actions);

    connect(m_applyBtn, &QPushButton::clicked, this, &MainWindow::onApplyClicked);
    connect(m_openBtn, &QPushButton::clicked, this, &MainWindow::onOpenLocation);
    connect(m_defenderBtn, &QPushButton::clicked, this, &MainWindow::onDefenderScan);
    return panel;
}

QWidget *MainWindow::makeToggleRow(const QString &title, const QString &caption, ToggleSwitch *toggle) {
    auto *row = new QWidget(this);
    auto *h = new QHBoxLayout(row);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(8);
    auto *col = new QVBoxLayout();
    col->setContentsMargins(0, 0, 0, 0);
    col->setSpacing(1);
    auto *t = new QLabel(title, row);
    t->setFont(Theme::font(13, 600));
    t->setStyleSheet(QStringLiteral("color: #EAF4F0;"));
    auto *c = new QLabel(caption, row);
    c->setProperty("role", "caption");
    c->setFont(Theme::font(11, 400));
    col->addWidget(t);
    col->addWidget(c);
    h->addLayout(col, 1);
    toggle->setAccessibleName(title);
    toggle->setToolTip(title);
    h->addWidget(toggle, 0, Qt::AlignVCenter);
    row->setFixedHeight(42);
    return row;
}

QWidget *MainWindow::buildControlPanel() {
    auto *panel = new QFrame(this);
    panel->setProperty("panel", true);
    panel->setFixedWidth(306);
    auto *lay = new QVBoxLayout(panel);
    lay->setContentsMargins(17, 14, 17, 13);
    lay->setSpacing(7);

    auto *head = new QHBoxLayout();
    auto *title = new QLabel(QStringLiteral("播放控制"), panel);
    title->setProperty("role", "section");
    title->setFont(Theme::font(17, 700));
    auto *mutePill = new QLabel(QStringLiteral("全局静音"), panel);
    mutePill->setFont(Theme::font(11, 600));
    mutePill->setStyleSheet(QStringLiteral("background-color: #142E28; color: #A4F3DF; border: 1px solid #275349; border-radius: 11px; padding: 3px 9px;"));
    head->addWidget(title);
    head->addStretch(1);
    head->addWidget(mutePill);
    lay->addLayout(head);

    m_playToggle = new ToggleSwitch(panel);
    m_playToggle->setObjectName(QStringLiteral("playbackToggle"));
    lay->addWidget(makeToggleRow(QStringLiteral("桌面壁纸"), QStringLiteral("关闭后恢复 Windows 原壁纸"), m_playToggle));

    auto *nowCard = new QFrame(panel);
    nowCard->setProperty("inset", true);
    auto *nowLay = new QHBoxLayout(nowCard);
    nowLay->setContentsMargins(11, 9, 11, 9);
    nowLay->setSpacing(8);
    m_nowDot = new QLabel(QStringLiteral("●"), nowCard);
    m_nowDot->setFont(Theme::font(11, 700));
    m_nowDot->setStyleSheet(QStringLiteral("color: #6C837B;"));
    m_nowDot->setFixedWidth(12);
    auto *nowCol = new QVBoxLayout();
    nowCol->setContentsMargins(0, 0, 0, 0);
    nowCol->setSpacing(2);
    m_nowTitle = new QLabel(QStringLiteral("尚未应用壁纸"), nowCard);
    m_nowTitle->setObjectName(QStringLiteral("nowTitle"));
    m_nowTitle->setFont(Theme::font(12, 600));
    m_nowTitle->setStyleSheet(QStringLiteral("color: #ECF5F1;"));
    m_nowTitle->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_nowStatus = new QLabel(QStringLiteral("选择壁纸后点击“设为桌面壁纸”"), nowCard);
    m_nowStatus->setObjectName(QStringLiteral("nowStatus"));
    m_nowStatus->setProperty("role", "caption");
    m_nowStatus->setFont(Theme::font(11, 400));
    m_nowStatus->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    nowCol->addWidget(m_nowTitle);
    nowCol->addWidget(m_nowStatus);
    nowLay->addWidget(m_nowDot, 0, Qt::AlignTop);
    nowLay->addLayout(nowCol, 1);
    lay->addWidget(nowCard);

    m_nextBtn = new QPushButton(QStringLiteral("下一张"), panel);
    m_nextBtn->setObjectName(QStringLiteral("nextButton"));
    m_nextBtn->setCursor(Qt::PointingHandCursor);
    m_nextBtn->setFixedHeight(35);
    m_nextBtn->setIcon(lineIcon(LineIcon::Next, Theme::text(), 15));
    m_nextBtn->setIconSize(QSize(15, 15));
    m_nextBtn->setToolTip(QStringLiteral("立即切换到下一张可播放的壁纸，并重新开始计时"));
    m_nextBtn->setAccessibleName(QStringLiteral("下一张壁纸"));
    lay->addWidget(m_nextBtn);
    lay->addSpacing(6);

    auto addDivider = [&]() {
        auto *d = new QFrame(panel);
        d->setFixedHeight(1);
        d->setStyleSheet(QStringLiteral("background-color: #1B2A26; border: none;"));
        lay->addWidget(d);
    };
    addDivider();
    lay->addSpacing(4);

    m_autoToggle = new ToggleSwitch(panel);
    m_autoToggle->setObjectName(QStringLiteral("autoRotateToggle"));
    lay->addWidget(makeToggleRow(QStringLiteral("自动轮播"), QStringLiteral("到点自动换下一张，暂停时不计时"), m_autoToggle));

    auto *intervalRow = new QHBoxLayout();
    intervalRow->setSpacing(8);
    auto *intervalLabel = new QLabel(QStringLiteral("切换间隔"), panel);
    intervalLabel->setFont(Theme::font(12, 500));
    intervalLabel->setStyleSheet(QStringLiteral("color: #A9BEB6;"));
    m_intervalSpin = new QSpinBox(panel);
    m_intervalSpin->setObjectName(QStringLiteral("intervalSpin"));
    m_intervalSpin->setRange(1, 1440);
    m_intervalSpin->setSuffix(QStringLiteral(" 分钟"));
    m_intervalSpin->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_intervalSpin->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_intervalSpin->setFixedWidth(92);
    m_intervalSpin->setFixedHeight(33);
    m_intervalSpin->setAccelerated(true);
    m_intervalSpin->setAccessibleName(QStringLiteral("轮播间隔（分钟）"));
    auto *minusBtn = new QPushButton(QStringLiteral("−"), panel);
    minusBtn->setProperty("variant", "step");
    minusBtn->setFixedSize(31, 33);
    minusBtn->setCursor(Qt::PointingHandCursor);
    minusBtn->setToolTip(QStringLiteral("间隔减少 1 分钟"));
    minusBtn->setAccessibleName(QStringLiteral("减少轮播间隔"));
    auto *plusBtn = new QPushButton(QStringLiteral("+"), panel);
    plusBtn->setProperty("variant", "step");
    plusBtn->setFixedSize(31, 33);
    plusBtn->setCursor(Qt::PointingHandCursor);
    plusBtn->setToolTip(QStringLiteral("间隔增加 1 分钟"));
    plusBtn->setAccessibleName(QStringLiteral("增加轮播间隔"));
    connect(minusBtn, &QPushButton::clicked, this, [this]() { if (m_intervalSpin) m_intervalSpin->setValue(m_intervalSpin->value() - 1); });
    connect(plusBtn, &QPushButton::clicked, this, [this]() { if (m_intervalSpin) m_intervalSpin->setValue(m_intervalSpin->value() + 1); });
    intervalRow->addWidget(intervalLabel);
    intervalRow->addStretch(1);
    intervalRow->addWidget(minusBtn);
    intervalRow->addWidget(m_intervalSpin);
    intervalRow->addWidget(plusBtn);
    lay->addLayout(intervalRow);

    auto *chips = new QHBoxLayout();
    chips->setSpacing(3);
    const QStringList chipNames{QStringLiteral("15 分钟"), QStringLiteral("30 分钟"), QStringLiteral("1 小时"), QStringLiteral("2 小时")};
    for (int i = 0; i < 4; ++i) {
        auto *chip = new QPushButton(chipNames.at(i), panel);
        chip->setProperty("variant", "chip");
        chip->setCheckable(true);
        chip->setCursor(Qt::PointingHandCursor);
        chip->setFont(Theme::font(11, 500));
        chip->setFixedHeight(26);
        chip->setProperty("minutes", kIntervalValues[i]);
        chip->setObjectName(QStringLiteral("presetChip_%1").arg(kIntervalValues[i]));
        chip->setAccessibleName(QStringLiteral("轮播间隔 %1").arg(chipNames.at(i)));
        m_presetChips.append(chip);
        chips->addWidget(chip);
        connect(chip, &QPushButton::clicked, this, [this, i]() { if (m_intervalSpin) m_intervalSpin->setValue(kIntervalValues[i]); });
    }
    lay->addLayout(chips);
    lay->addSpacing(2);
    addDivider();
    lay->addSpacing(2);

    m_shuffleToggle = new ToggleSwitch(panel);
    m_shuffleToggle->setObjectName(QStringLiteral("shuffleToggle"));
    lay->addWidget(makeToggleRow(QStringLiteral("随机顺序"), QStringLiteral("关闭后按列表顺序依次轮播"), m_shuffleToggle));
    m_fullscreenToggle = new ToggleSwitch(panel);
    m_fullscreenToggle->setObjectName(QStringLiteral("fullscreenToggle"));
    lay->addWidget(makeToggleRow(QStringLiteral("全屏应用时暂停"), QStringLiteral("退出全屏后自动恢复并释放内存"), m_fullscreenToggle));
    m_trayToggle = new ToggleSwitch(panel);
    m_trayToggle->setObjectName(QStringLiteral("closeToTrayToggle"));
    lay->addWidget(makeToggleRow(QStringLiteral("关闭窗口后留在托盘"), QStringLiteral("壁纸继续播放，右键托盘图标可退出"), m_trayToggle));
    m_autoStartToggle = new ToggleSwitch(panel);
    m_autoStartToggle->setObjectName(QStringLiteral("autoStartToggle"));
    lay->addWidget(makeToggleRow(QStringLiteral("开机自启动"), QStringLiteral("登录 Windows 后自动在托盘运行"), m_autoStartToggle));
    lay->addSpacing(2);
    addDivider();
    lay->addSpacing(2);

    lay->addStretch(1);

    auto *memCard = new QFrame(panel);
    memCard->setProperty("inset", true);
    auto *memLay = new QHBoxLayout(memCard);
    memLay->setContentsMargins(12, 9, 12, 9);
    auto *memCol = new QVBoxLayout();
    memCol->setContentsMargins(0, 0, 0, 0);
    memCol->setSpacing(1);
    auto *memLabel = new QLabel(QStringLiteral("实时内存 · 专用工作集"), memCard);
    memLabel->setProperty("role", "caption");
    memLabel->setFont(Theme::font(11, 500));
    m_memTotal = new QLabel(QStringLiteral("— MB"), memCard);
    m_memTotal->setObjectName(QStringLiteral("memoryTotal"));
    m_memTotal->setFont(Theme::font(23, 700));
    m_memTotal->setStyleSheet(QStringLiteral("color: #B9F7E8;"));
    m_memBreakdown = new QLabel(QStringLiteral("界面 —  ·  渲染未启动"), memCard);
    m_memBreakdown->setObjectName(QStringLiteral("memoryBreakdown"));
    m_memBreakdown->setProperty("role", "caption");
    m_memBreakdown->setFont(Theme::font(11, 400));
    m_memBreakdown->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    memCol->addWidget(memLabel);
    memCol->addWidget(m_memTotal);
    memCol->addWidget(m_memBreakdown);
    memLay->addLayout(memCol, 1);
    auto *memIcon = new QLabel(memCard);
    memIcon->setPixmap(lineIconPixmap(LineIcon::Shield, Theme::accent(), 24));
    memIcon->setFixedSize(24, 24);
    memLay->addWidget(memIcon, 0, Qt::AlignTop);
    lay->addWidget(memCard);

    auto *foot = new QLabel(QStringLiteral("本地运行 · 不上传壁纸 · 无音频输出"), panel);
    foot->setAlignment(Qt::AlignCenter);
    foot->setProperty("role", "caption");
    foot->setFont(Theme::font(10, 400));
    lay->addWidget(foot);

    connect(m_playToggle, &ToggleSwitch::toggled, this, &MainWindow::onPlaybackToggled);
    connect(m_autoToggle, &ToggleSwitch::toggled, this, &MainWindow::onAutoRotateToggled);
    connect(m_shuffleToggle, &ToggleSwitch::toggled, this, &MainWindow::onShuffleToggled);
    connect(m_fullscreenToggle, &ToggleSwitch::toggled, this, &MainWindow::onFullscreenPauseToggled);
    connect(m_trayToggle, &ToggleSwitch::toggled, this, &MainWindow::onCloseToTrayToggled);
    connect(m_autoStartToggle, &ToggleSwitch::toggled, this, &MainWindow::onAutoStartToggled);
    connect(m_intervalSpin, qOverload<int>(&QSpinBox::valueChanged), this, &MainWindow::onIntervalChanged);
    connect(m_nextBtn, &QPushButton::clicked, this, &MainWindow::onNextClicked);
    return panel;
}

void MainWindow::sortLibrary() {
    std::sort(m_items.begin(), m_items.end(), [](const lw::WallpaperItem &a, const lw::WallpaperItem &b) {
        auto rank = [](const lw::WallpaperItem &i) {
            if (i.report.level == lw::ScanLevel::Blocked) return 2;
            if (!i.canApply()) return 1;
            return 0;
        };
        const int ra = rank(a), rb = rank(b);
        if (ra != rb) return ra < rb;
        const QString ta = a.title.toCaseFolded();
        const QString tb = b.title.toCaseFolded();
        if (ta != tb) return ta < tb;
        return a.key < b.key;
    });
}

int MainWindow::indexOfKey(const QString &key) const {
    for (int i = 0; i < m_items.size(); ++i) if (m_items.at(i).key == key) return i;
    return -1;
}
const lw::WallpaperItem *MainWindow::activeItem() const {
    const int i = indexOfKey(m_settings.activeKey);
    return i >= 0 ? &m_items.at(i) : nullptr;
}
lw::WallpaperItem *MainWindow::activeItem() {
    const int i = indexOfKey(m_settings.activeKey);
    return i >= 0 ? &m_items[i] : nullptr;
}
const lw::WallpaperItem *MainWindow::selectedItem() const {
    const int i = indexOfKey(m_selectedKey);
    return i >= 0 ? &m_items.at(i) : nullptr;
}
lw::WallpaperItem *MainWindow::selectedItem() {
    const int i = indexOfKey(m_selectedKey);
    return i >= 0 ? &m_items[i] : nullptr;
}

void MainWindow::rebuildLibraryCards() {
    if (!m_libraryScroll || !m_libraryStack || !m_emptyPage) return;
    // Library content or reports changed: drop the old card pool and build a fresh one.
    m_cards.clear();
    m_cardsGrid = nullptr;
    m_cardsContent = nullptr;
    m_visibleCardCount = 0;
    m_gridRowStretch = -1;
    if (QWidget *old = m_libraryScroll->takeWidget()) old->deleteLater();
    if (m_items.isEmpty()) {
        m_libraryStack->setCurrentWidget(m_emptyPage);
        updateEmptyLibrary();
        updateLibraryHeader();
        return;
    }
    auto *content = new QWidget();
    content->setObjectName(QStringLiteral("cardsContent"));
    content->setStyleSheet(QStringLiteral("QWidget#cardsContent { background: transparent; }"));
    auto *grid = new QGridLayout(content);
    grid->setContentsMargins(0, 0, 5, 2);
    grid->setHorizontalSpacing(9);
    grid->setVerticalSpacing(9);
    grid->setColumnStretch(0, 1);
    grid->setColumnStretch(1, 1);
    for (const lw::WallpaperItem &item : m_items) {
        auto *card = new WallpaperCard(item, content);
        connect(card, &WallpaperCard::clicked, this, &MainWindow::onCardClicked);
        m_cards.insert(item.key, card);
    }
    m_cardsContent = content;
    m_cardsGrid = grid;
    m_libraryScroll->setWidget(content);
    applyLibraryFilter();
}

void MainWindow::applyLibraryFilter() {
    if (!m_libraryStack || !m_emptyPage) return;
    if (!m_cardsGrid || !m_cardsContent) {
        m_libraryStack->setCurrentWidget(m_emptyPage);
        updateEmptyLibrary();
        updateLibraryHeader();
        return;
    }
    // Search/filter only reflows the existing cards: no widget destruction, no cover cache churn.
    while (QLayoutItem *li = m_cardsGrid->takeAt(0)) delete li;
    if (m_gridRowStretch >= 0) m_cardsGrid->setRowStretch(m_gridRowStretch, 0);
    m_gridRowStretch = -1;
    if (QScrollBar *bar = m_libraryScroll->verticalScrollBar()) bar->setValue(0);
    QList<const lw::WallpaperItem *> visible;
    const QString q = m_searchText.trimmed().toCaseFolded();
    for (const lw::WallpaperItem &item : m_items) {
        bool ok = true;
        switch (m_filterId) {
        case kFilterScene: ok = item.kind == lw::WallpaperKind::Scene; break;
        case kFilterVideo: ok = item.kind == lw::WallpaperKind::Video; break;
        case kFilterWeb: ok = item.kind == lw::WallpaperKind::Web; break;
        case kFilterImage: ok = item.kind == lw::WallpaperKind::Image || item.kind == lw::WallpaperKind::Gif; break;
        case kFilterBlocked: ok = item.report.level == lw::ScanLevel::Blocked; break;
        default: ok = true; break;
        }
        if (ok && !q.isEmpty()) {
            ok = item.title.toCaseFolded().contains(q) || item.workshopId.toCaseFolded().contains(q) ||
                 item.typeLabel().toCaseFolded().contains(q) || item.sourceLabel().toCaseFolded().contains(q);
        }
        if (ok) visible.append(&item);
    }
    for (auto it = m_cards.constBegin(); it != m_cards.constEnd(); ++it) it.value()->hide();
    m_visibleCardCount = visible.size();
    if (visible.isEmpty()) {
        m_libraryStack->setCurrentWidget(m_emptyPage);
        updateEmptyLibrary();
        updateLibraryHeader();
        return;
    }
    for (int i = 0; i < visible.size(); ++i) {
        WallpaperCard *card = m_cards.value(visible.at(i)->key, nullptr);
        if (!card) continue;
        m_cardsGrid->addWidget(card, i / 2, i % 2, Qt::AlignTop);
        card->show();
    }
    m_gridRowStretch = (visible.size() + 1) / 2;
    m_cardsGrid->setRowStretch(m_gridRowStretch, 1);
    m_cardsContent->updateGeometry();
    m_libraryStack->setCurrentWidget(m_libraryScroll);
    updateEmptyLibrary();
    updateSelectionVisuals();
    updateLibraryHeader();
}

void MainWindow::updateLibraryHeader() {
    if (!m_countLabel) return;
    const bool filtered = !m_searchText.trimmed().isEmpty() || m_filterId != kFilterAll;
    if (filtered) m_countLabel->setText(QStringLiteral("显示 %1 / %2 张").arg(m_visibleCardCount).arg(m_items.size()));
    else m_countLabel->setText(QStringLiteral("%1 张").arg(m_items.size()));
    m_countLabel->setToolTip(QStringLiteral("可播放 %1 张 · 需留意 %2 张 · 已阻止 %3 张")
        .arg(lw::playableCount(m_items))
        .arg([this]() { int n = 0; for (const auto &i : m_items) if (i.report.level == lw::ScanLevel::Caution) ++n; return n; }())
        .arg([this]() { int n = 0; for (const auto &i : m_items) if (i.report.level == lw::ScanLevel::Blocked) ++n; return n; }()));
}

void MainWindow::updateEmptyLibrary() {
    if (!m_emptyTitle) return;
    const bool empty = m_items.isEmpty();
    m_emptyIcon->setPixmap(lineIconPixmap(empty ? LineIcon::Folder : LineIcon::Search, Theme::accent(), 30));
    if (empty) {
        m_emptyTitle->setText(QStringLiteral("还没有壁纸"));
        m_emptyText->setText(QStringLiteral("从 Steam 一键导入已订阅的 Wallpaper Engine 壁纸，\n或添加本地的图片、GIF、视频、网页与场景。"));
        m_emptyPrimary->setText(QStringLiteral("一键导入 Steam 订阅"));
        m_emptyPrimary->setIcon(lineIcon(LineIcon::Folder, Theme::accentInk(), 16));
        m_emptyPrimary->setVisible(true);
        m_emptySecondary->setVisible(true);
    } else {
        m_emptyTitle->setText(QStringLiteral("没有匹配的壁纸"));
        m_emptyText->setText(QStringLiteral("换个关键词，或清除筛选条件后再试。"));
        m_emptyPrimary->setText(QStringLiteral("清除筛选"));
        m_emptyPrimary->setIcon(lineIcon(LineIcon::Search, Theme::accentInk(), 16));
        m_emptyPrimary->setVisible(true);
        m_emptySecondary->setVisible(false);
    }
}

void MainWindow::updateSelectionVisuals() {
    for (auto it = m_cards.constBegin(); it != m_cards.constEnd(); ++it) it.value()->setSelected(it.key() == m_selectedKey);
}

void MainWindow::updateDetail() {
    if (!m_preview || !m_detailTitle || !m_detailMeta) return;
    const lw::WallpaperItem *item = selectedItem();
    m_preview->setItem(item);
    if (!item) {
        m_detailTitle->setText(QStringLiteral("从左侧选择一张壁纸"));
        m_detailMeta->setText(QStringLiteral("导入 Steam 订阅或添加本地文件后，可在这里查看类型、预览与安全检查结果。"));
        m_detailMeta->setToolTip(QString());
        m_detailTitle->setToolTip(QString());
        updateSecurityBox();
        updateEngineButtons();
        return;
    }
    m_detailTitle->setText(item->title);
    m_detailTitle->setToolTip(item->title);
    QStringList metas;
    metas << item->sourceLabel();
    if (!item->workshopId.isEmpty()) metas << QStringLiteral("工坊 ID %1").arg(item->workshopId);
    metas << lw::formatBytes(item->sizeBytes);
    metas << QStringLiteral("%1 个文件").arg(item->fileCount);
    m_detailMeta->setText(metas.join(QStringLiteral("  ·  ")));
    m_detailMeta->setToolTip(QDir::toNativeSeparators(item->targetPath));
    updateSecurityBox();
    updateEngineButtons();
}

void MainWindow::updateSecurityBox() {
    if (!m_securityBox || !m_findingsLayout || !m_secBadge || !m_secSummary) return;
    // Clear old finding rows.
    while (QLayoutItem *li = m_findingsLayout->takeAt(0)) {
        if (QWidget *w = li->widget()) w->deleteLater();
        delete li;
    }
    const lw::WallpaperItem *item = selectedItem();
    auto addFindingRow = [this](const QString &severity, const QString &title, const QString &detail, const QString &tooltip) {
        auto *row = new QWidget(m_securityBox);
        auto *h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(6);
        auto *dot = new QLabel(QStringLiteral("●"), row);
        const QColor c = severity == QLatin1String("danger") ? Theme::danger() : (severity == QLatin1String("warn") ? Theme::warn() : QColor(0x78, 0xB7, 0xA7));
        dot->setStyleSheet(QStringLiteral("color: %1; font-size: 8px;").arg(c.name()));
        dot->setFixedWidth(9);
        dot->setAlignment(Qt::AlignTop | Qt::AlignHCenter);
        dot->setContentsMargins(0, 4, 0, 0);
        auto *text = new QLabel(row);
        text->setFont(Theme::font(12, 500));
        text->setStyleSheet(QStringLiteral("color: #C6D9D2;"));
        text->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        const QString plain = detail.isEmpty() ? title : title + QStringLiteral("：") + detail;
        const QFontMetrics fm(Theme::font(12, 500));
        text->setText(fm.elidedText(plain, Qt::ElideRight, 392));
        text->setToolTip(tooltip);
        h->addWidget(dot, 0, Qt::AlignTop);
        h->addWidget(text, 1);
        m_findingsLayout->addWidget(row);
    };
    if (!item) {
        m_securityBox->setStyleSheet(QStringLiteral("QFrame#securityBox { background-color: #0D1614; border: 1px solid #1D2D28; border-radius: 13px; }"));
        m_secBadge->setText(QStringLiteral("本地检查"));
        m_secBadge->setStyleSheet(QStringLiteral("QLabel#securityBadge { background-color: #182522; color: #94ACA4; border-radius: 8px; padding: 2px 8px; }"));
        m_secSummary->setText(QStringLiteral("程序类壁纸一律阻止，其余类型先检查再播放"));
        addFindingRow(QStringLiteral("info"), QStringLiteral("仅解码媒体、隔离渲染"), QStringLiteral("不执行壁纸目录里的程序"), QStringLiteral("视频、图片与场景由独立播放内核处理，不会运行 Wallpaper Engine 的应用类壁纸。"));
        addFindingRow(QStringLiteral("info"), QStringLiteral("导入时自动静态检查"), QStringLiteral("识别伪装可执行文件与可疑脚本"), QStringLiteral("静态检查覆盖可执行扩展名、PE 文件头、脚本危险调用与外部网络地址。"));
        addFindingRow(QStringLiteral("info"), QStringLiteral("可选 Defender 本地复核"), QStringLiteral("不上传壁纸与任何文件"), QStringLiteral("调用 Windows 安全中心的本机自定义扫描，作为静态规则之外的第二层检查。"));
        m_secFoot->setText(QStringLiteral("所有检查都在本机完成"));
        m_secFoot->setToolTip(QString());
        m_defenderBtn->setVisible(false);
        return;
    }
    const lw::ScanLevel level = item->report.level;
    QString bg = QStringLiteral("#0D1614"), bd = QStringLiteral("#1D2D28"), badgeBg = QStringLiteral("#182522"), badgeFg = QStringLiteral("#94ACA4");
    switch (level) {
    case lw::ScanLevel::Safe: bg = QStringLiteral("#0E1D19"); bd = QStringLiteral("#204137"); badgeBg = QStringLiteral("#13332B"); badgeFg = QStringLiteral("#8CF0D7"); break;
    case lw::ScanLevel::Caution: bg = QStringLiteral("#1E1B12"); bd = QStringLiteral("#4A3D22"); badgeBg = QStringLiteral("#3A2F19"); badgeFg = QStringLiteral("#FFD28B"); break;
    case lw::ScanLevel::Blocked: bg = QStringLiteral("#221517"); bd = QStringLiteral("#593036"); badgeBg = QStringLiteral("#3A1E22"); badgeFg = QStringLiteral("#FF9E9E"); break;
    default: break;
    }
    m_securityBox->setStyleSheet(QStringLiteral("QFrame#securityBox { background-color: %1; border: 1px solid %2; border-radius: 13px; }").arg(bg, bd));
    m_secBadge->setText(lw::scanLevelLabel(level));
    m_secBadge->setStyleSheet(QStringLiteral("QLabel#securityBadge { background-color: %1; color: %2; border-radius: 8px; padding: 2px 8px; }").arg(badgeBg, badgeFg));

    auto firstOf = [&](const QString &sev) -> const lw::Finding * {
        for (const lw::Finding &f : item->report.findings) if (f.severity == sev) return &f;
        return nullptr;
    };
    if (level == lw::ScanLevel::Safe) m_secSummary->setText(QStringLiteral("静态检查通过，未发现可疑文件或命令"));
    else if (level == lw::ScanLevel::Caution) {
        const lw::Finding *f = firstOf(QStringLiteral("warn"));
        m_secSummary->setText(QStringLiteral("需要留意：%1").arg(f ? f->title : QStringLiteral("发现可疑迹象")));
    } else if (level == lw::ScanLevel::Blocked) {
        const lw::Finding *f = firstOf(QStringLiteral("danger"));
        m_secSummary->setText(QStringLiteral("已阻止：%1").arg(f ? f->title : QStringLiteral("检测到高风险内容")));
    } else m_secSummary->setText(QStringLiteral("尚未完成静态检查，已禁止应用"));
    m_secSummary->setToolTip(m_secSummary->text());

    int rowCount = 0;
    QSet<QString> shownTitles;
    int distinctCount = 0;
    {
        QSet<QString> seen;
        for (const lw::Finding &f : item->report.findings) {
            const QString k = f.severity + QLatin1Char('|') + f.title;
            if (!seen.contains(k)) { seen.insert(k); ++distinctCount; }
        }
    }
    for (const lw::Finding &f : item->report.findings) {
        if (rowCount >= 3) break;
        const QString dedupeKey = f.severity + QLatin1Char('|') + f.title;
        if (shownTitles.contains(dedupeKey)) continue;
        shownTitles.insert(dedupeKey);
        QString tip = f.title;
        if (!f.detail.isEmpty()) tip += QLatin1Char('\n') + f.detail;
        if (!f.file.isEmpty()) tip += QStringLiteral("\n位置：") + f.file;
        addFindingRow(f.severity, f.title, f.detail, tip);
        ++rowCount;
    }
    if (distinctCount > rowCount) addFindingRow(QStringLiteral("info"), QStringLiteral("另有 %1 类检查记录").arg(distinctCount - rowCount), QStringLiteral("已写入本地扫描报告"), QStringLiteral("完整结果保存在数据目录的 security-report.json 中。"));

    const bool busy = m_defenderBusyAny;
    m_defenderBtn->setVisible(true);
    const bool available = lw::SecurityScanner::defenderAvailable();
    if (busy) { m_defenderBtn->setText(QStringLiteral("复核中…")); m_defenderBtn->setEnabled(false); }
    else if (!available) { m_defenderBtn->setText(QStringLiteral("Defender 不可用")); m_defenderBtn->setEnabled(false); }
    else { m_defenderBtn->setText(QStringLiteral("Defender 复核")); m_defenderBtn->setEnabled(true); }
    if (busy) {
        m_secFoot->setText(QStringLiteral("Windows Defender 正在本机扫描…"));
    } else {
        const QString at = lw::formatDateTime(item->report.scannedAt);
        QString foot = at.isEmpty() ? QStringLiteral("静态检查尚未完成") : QStringLiteral("静态检查 %1").arg(at);
        foot += QStringLiteral(" · ") + lw::defenderStateLabel(item->report.defender);
        m_secFoot->setText(foot);
        m_secFoot->setToolTip(item->report.defenderMessage);
    }
}

void MainWindow::updateEngineButtons() {
    const lw::WallpaperItem *item = selectedItem();
    if (!m_applyBtn) return;
    QString text, tip;
    LineIcon icon = LineIcon::Play;
    bool enabled = true;
    bool openEnabled = true;
    if (!item) {
        text = QStringLiteral("选择壁纸后应用");
        icon = LineIcon::Play;
        enabled = false;
        openEnabled = false;
    } else if (item->report.level == lw::ScanLevel::Blocked) {
        text = QStringLiteral("已阻止 · 无法设为壁纸");
        icon = LineIcon::Lock;
        enabled = false;
        tip = QStringLiteral("高风险内容不会交给播放内核；详细原因见上方安全检查。");
    } else if (item->report.level == lw::ScanLevel::Unscanned) {
        text = QStringLiteral("等待安全检查完成");
        icon = LineIcon::Timer;
        enabled = false;
    } else if (!item->isPlayableKind()) {
        text = QStringLiteral("此类型暂不支持播放");
        icon = LineIcon::Lock;
        enabled = false;
        tip = QStringLiteral("当前支持图片、GIF、视频、场景与网页壁纸；Live2D、预设或未知类型会被拦截。");
    } else if (item->key == m_settings.activeKey && m_engine->isActive() && !m_pausedByFullscreen) {
        text = QStringLiteral("正在桌面播放");
        icon = LineIcon::Check;
        tip = QStringLiteral("当前壁纸正在桌面循环播放；点击可重新启动。");
    } else if (item->key == m_settings.activeKey && m_engineFailed) {
        text = QStringLiteral("重试播放");
        icon = LineIcon::Play;
        tip = QStringLiteral("上一次启动失败，点击重试。");
    } else {
        text = QStringLiteral("设为桌面壁纸");
        icon = LineIcon::Play;
        tip = QStringLiteral("立即在桌面图标下方开始播放这张壁纸，并重新开始轮播计时。");
    }
    if (m_openBtn->isEnabled() != openEnabled) m_openBtn->setEnabled(openEnabled);
    const QString signature = QStringLiteral("%1|%2|%3|%4").arg(static_cast<int>(icon)).arg(enabled ? 1 : 0).arg(text, tip);
    if (signature == m_applyButtonSignature) return;
    m_applyButtonSignature = signature;
    m_applyBtn->setText(text);
    m_applyBtn->setIcon(lineIcon(icon, Theme::accentInk(), 16));
    m_applyBtn->setEnabled(enabled);
    m_applyBtn->setToolTip(tip);
}

qint64 MainWindow::intervalMs() const {
    return qint64(qBound(1, m_settings.intervalMinutes, 1440)) * 60LL * 1000LL;
}

QString MainWindow::countdownText() const {
    if (m_nextSwitchAtMs <= 0) return QString();
    return elapsedText(m_nextSwitchAtMs - QDateTime::currentMSecsSinceEpoch());
}

void MainWindow::updateStatusUi() {
    if (!m_statusPill || !m_nowDot || !m_nowTitle || !m_nowStatus || !m_nextBtn) return;
    const lw::WallpaperItem *active = activeItem();
    const bool engineActive = m_engine && m_engine->isActive();
    QString pill, pillBg = QStringLiteral("#14201D"), pillFg = QStringLiteral("#A4BAB2"), pillBd = QStringLiteral("#243A33");
    QString nowStatus; QString dotColor = QStringLiteral("#6C837B");
    QString nowTitleText = active ? active->title : QStringLiteral("尚未应用壁纸");
    if (!active) {
        pill = QStringLiteral("● 空闲");
        nowStatus = QStringLiteral("选择壁纸后点击“设为桌面壁纸”");
    } else if (!m_settings.playbackEnabled) {
        pill = QStringLiteral("● 已暂停");
        nowStatus = QStringLiteral("桌面壁纸已关闭 · 显示 Windows 原壁纸");
    } else if (m_pausedByFullscreen) {
        pill = QStringLiteral("● 全屏暂停"); pillBg = QStringLiteral("#2C2414"); pillFg = QStringLiteral("#FFD18B"); pillBd = QStringLiteral("#4A3B21"); dotColor = Theme::warn().name();
        const QString remaining = m_fsRemainingMs > 0 ? QStringLiteral(" · 剩余 ") + elapsedText(m_fsRemainingMs) : QString();
        nowStatus = QStringLiteral("全屏应用运行中，已暂停") + remaining;
    } else if (m_engineFailed) {
        pill = QStringLiteral("● 播放失败"); pillBg = QStringLiteral("#2C1719"); pillFg = QStringLiteral("#FFA2A2"); pillBd = QStringLiteral("#512B30"); dotColor = Theme::danger().name();
        nowStatus = QStringLiteral("启动失败 · 选择其他壁纸或重试");
    } else if (m_engineStartPending && !engineActive) {
        pill = QStringLiteral("● 正在启动");
        dotColor = Theme::accent().name();
        nowStatus = QStringLiteral("正在启动播放内核…");
    } else if (engineActive) {
        pillBg = QStringLiteral("#122C26"); pillFg = QStringLiteral("#9AF3DE"); pillBd = QStringLiteral("#275349"); dotColor = Theme::accent().name();
        const QString cd = countdownText();
        if (m_settings.autoRotate && !cd.isEmpty()) {
            pill = QStringLiteral("● 桌面播放中 · ") + cd + QStringLiteral(" 后切换");
            nowStatus = QStringLiteral("静音循环 · ") + cd + QStringLiteral(" 后切换");
        } else {
            pill = QStringLiteral("● 桌面播放中");
            nowStatus = QStringLiteral("静音循环 · 自动轮播") + (m_settings.autoRotate ? QStringLiteral("已开启") : QStringLiteral("已关闭"));
        }
    } else {
        pill = QStringLiteral("● 待命");
        nowStatus = QStringLiteral("壁纸已就绪 · 等待播放");
    }
    // The countdown refreshes once per second; only touch widgets whose value actually changed.
    if (m_statusPill->text() != pill) m_statusPill->setText(pill);
    const QString pillStyle = QStringLiteral("QLabel#statusPill { background-color: %1; color: %2; border: 1px solid %3; border-radius: 15px; padding: 0 13px; }").arg(pillBg, pillFg, pillBd);
    if (m_statusPill->styleSheet() != pillStyle) m_statusPill->setStyleSheet(pillStyle);
    const QString dotStyle = QStringLiteral("color: %1;").arg(dotColor);
    if (m_nowDot->styleSheet() != dotStyle) m_nowDot->setStyleSheet(dotStyle);
    const QString nowTitle = shortTitle(nowTitleText, 20);
    if (m_nowTitle->text() != nowTitle) m_nowTitle->setText(nowTitle);
    if (m_nowTitle->toolTip() != nowTitleText) m_nowTitle->setToolTip(nowTitleText);
    if (m_nowStatus->text() != nowStatus) m_nowStatus->setText(nowStatus);
    if (m_nowStatus->toolTip() != nowStatus) m_nowStatus->setToolTip(nowStatus);
    const int eligible = lw::playableCount(m_items);
    const bool hasActivePlayable = active && active->canApply();
    const bool nextEnabled = eligible > (hasActivePlayable ? 1 : 0);
    if (m_nextBtn->isEnabled() != nextEnabled) m_nextBtn->setEnabled(nextEnabled);
}

void MainWindow::updatePlaybackUi() {
    if (!m_playToggle) return;
    { QSignalBlocker b(m_playToggle); m_playToggle->setChecked(m_settings.playbackEnabled); }
    { QSignalBlocker b(m_autoToggle); m_autoToggle->setChecked(m_settings.autoRotate); }
    { QSignalBlocker b(m_shuffleToggle); m_shuffleToggle->setChecked(m_settings.shuffle); }
    { QSignalBlocker b(m_fullscreenToggle); m_fullscreenToggle->setChecked(m_settings.pauseOnFullscreen); }
    if (m_trayToggle) { QSignalBlocker b(m_trayToggle); m_trayToggle->setChecked(m_settings.closeToTray); }
    if (m_autoStartToggle) { QSignalBlocker b(m_autoStartToggle); m_autoStartToggle->setChecked(m_autoStartOn); }
    { QSignalBlocker b(m_intervalSpin); m_intervalSpin->setValue(m_settings.intervalMinutes); }
    m_intervalSpin->setEnabled(m_settings.autoRotate);
    for (QPushButton *chip : m_presetChips) chip->setEnabled(m_settings.autoRotate);
    updateIntervalChips();
    updateStatusUi();
    updateEngineButtons();
}

void MainWindow::updateIntervalChips() {
    const int v = m_intervalSpin ? m_intervalSpin->value() : m_settings.intervalMinutes;
    for (QPushButton *chip : m_presetChips) {
        const bool on = chip->property("minutes").toInt() == v;
        QSignalBlocker b(chip);
        chip->setChecked(on);
    }
}

void MainWindow::updateCountdownUi() { updateStatusUi(); }

void MainWindow::updateMemoryUi() {
    if (!m_memTotal || !m_memBreakdown) return;
    const quint64 workerPid = (m_engine && m_engine->isActive() && m_engine->workerPid() > 0)
        ? static_cast<quint64>(m_engine->workerPid()) : 0;
    const lw::ProcessMemoryUsage mem = lw::sampleProcessMemory(static_cast<quint64>(QCoreApplication::applicationPid()), workerPid);
    const quint64 appBytes = mem.selfPrivateWorkingSet;
    const quint64 workerBytes = mem.workerTreePrivateWorkingSet;
    const quint64 total = appBytes + workerBytes;
    const QString totalText = total ? mbText(total) : QStringLiteral("— MB");
    if (m_memTotal->text() != totalText) m_memTotal->setText(totalText);
    QString breakdown = QStringLiteral("界面 %1").arg(appBytes ? mbText(appBytes) : QStringLiteral("— MB"));
    breakdown += workerBytes ? QStringLiteral("  ·  桌面渲染 %1").arg(mbText(workerBytes)) : QStringLiteral("  ·  渲染未启动");
    if (m_memBreakdown->text() != breakdown) m_memBreakdown->setText(breakdown);
    m_memBreakdown->setToolTip(QStringLiteral("仅统计本程序与桌面渲染进程的专用工作集；不包含显卡驱动或系统共享缓存。"));
}

void MainWindow::onMemoryTick() {
    if (!m_uiBuilt || !isVisible()) return;
    updateMemoryUi();
}

void MainWindow::saveSettings() {
    QString err;
    if (!m_store.saveSettings(m_settings, &err)) showToast(err, QStringLiteral("error"));
}
void MainWindow::saveLibrary() {
    QString err;
    if (!m_store.saveLibrary(m_items, &err)) showToast(err, QStringLiteral("error"));
    m_store.saveScanReport(m_items, nullptr);
}

void MainWindow::showToast(const QString &text, const QString &tone) {
    if (!m_toast) return;
    m_toast->setText(text);
    QString bg = QStringLiteral("#17342D"), fg = QStringLiteral("#BDF8E9"), bd = QStringLiteral("#2D6657");
    if (tone == QLatin1String("warn")) { bg = QStringLiteral("#342914"); fg = QStringLiteral("#FFD895"); bd = QStringLiteral("#59451F"); }
    else if (tone == QLatin1String("error")) { bg = QStringLiteral("#351C1F"); fg = QStringLiteral("#FFBBBB"); bd = QStringLiteral("#6A3037"); }
    m_toast->setStyleSheet(QStringLiteral("QLabel { background-color: %1; color: %2; border: 1px solid %3; border-radius: 11px; padding: 10px 18px; }").arg(bg, fg, bd));
    m_toast->adjustSize();
    if (centralWidget()) {
        m_toast->move((centralWidget()->width() - m_toast->width()) / 2, centralWidget()->height() - m_toast->height() - 18);
    }
    m_toast->show();
    m_toast->raise();
    if (m_toastTimer) { m_toastTimer->stop(); m_toastTimer->start(); }
}

void MainWindow::showLibraryOverlay(const QString &title, const QString &subtitle) {
    if (!m_busyOverlay) return;
    positionOverlays();
    m_busyOverlay->showOverlay(title, subtitle);
}
void MainWindow::hideLibraryOverlay() { if (m_busyOverlay) m_busyOverlay->hideOverlay(); }

void MainWindow::onSearchChanged(const QString &text) {
    m_searchText = text;
    applyLibraryFilter();
    updateDetail();
}

void MainWindow::onFilterChanged(int id) {
    m_filterId = id;
    applyLibraryFilter();
    updateDetail();
}

void MainWindow::onImportSteam() {
    if (m_importing) return;
    m_importing = true;
    if (m_importBtn) m_importBtn->setEnabled(false);
    if (m_addBtn) m_addBtn->setEnabled(false);
    showLibraryOverlay(QStringLiteral("正在导入 Steam 订阅"), QStringLiteral("读取本地创意工坊壁纸，并逐项做安全检查。\n不联网、不上传文件，通常几秒内完成。"));
    if (!m_importWatcher) { m_importWatcher = new QFutureWatcher<ImportOutcome>(this); connect(m_importWatcher, &QFutureWatcher<ImportOutcome>::finished, this, &MainWindow::onImportFinished); }
    m_importWatcher->setFuture(QtConcurrent::run([]() {
        ImportOutcome out;
        const lw::ImportResult res = lw::importSteamWorkshop();
        out.libraries = res.libraries; out.workshopRoots = res.workshopRoots; out.warnings = res.warnings; out.skipped = res.skipped;
        out.filteredOut = res.filteredOut; out.installedFilterApplied = res.installedFilterApplied;
        if (res.items.isEmpty()) {
            if (res.installedFilterApplied && res.filteredOut > 0)
                out.fatal = QStringLiteral("Wallpaper Engine「已安装」里没有可导入的工坊壁纸（已忽略 %1 个未安装项目）。").arg(res.filteredOut);
            else
                out.fatal = res.workshopRoots.isEmpty() ? QStringLiteral("没有找到 Wallpaper Engine 的创意工坊目录。请确认 Steam 已安装 Wallpaper Engine 并下载了订阅内容。") : QStringLiteral("创意工坊目录里没有可导入的壁纸项目。");
            return out;
        }
        out.items.reserve(res.items.size());
        for (lw::WallpaperItem item : res.items) {
            item.report = lw::SecurityScanner::staticScan(item);
            out.items.append(item);
        }
        return out;
    }));
}

void MainWindow::onImportFinished() {
    if (!m_importWatcher) return;
    const ImportOutcome out = m_importWatcher->result();
    m_importing = false;
    hideLibraryOverlay();
    if (m_importBtn) m_importBtn->setEnabled(true);
    if (m_addBtn) m_addBtn->setEnabled(true);
    if (!out.fatal.isEmpty() || out.items.isEmpty()) {
        showToast(out.fatal.isEmpty() ? QStringLiteral("没有可导入的壁纸") : out.fatal, QStringLiteral("error"));
        return;
    }
    const bool activeWasRunning = m_engine && m_engine->isActive();
    QHash<QString, lw::WallpaperItem> merged;
    for (const lw::WallpaperItem &old : m_items) if (old.source != QLatin1String("steam")) merged.insert(old.key, old);
    for (const lw::WallpaperItem &incoming : out.items) merged.insert(incoming.key, incoming);
    m_items = merged.values();
    sortLibrary();
    saveLibrary();

    if (m_settings.activeKey.isEmpty() || indexOfKey(m_settings.activeKey) < 0 || !activeItem()->canApply()) {
        if (!m_settings.activeKey.isEmpty() && indexOfKey(m_settings.activeKey) >= 0 && activeItem() && activeItem()->report.level == lw::ScanLevel::Blocked) {
            if (m_engine && m_engine->isActive()) m_engine->stop(true);
            m_nextSwitchAtMs = 0; m_pausedByFullscreen = false;
            showToast(QStringLiteral("当前壁纸未通过重新检查，已停止并解除绑定。"), QStringLiteral("error"));
        } else if (activeWasRunning) {
            m_engine->stop(true);
            m_nextSwitchAtMs = 0;
        }
        m_settings.activeKey.clear();
        m_engineFailed = false;
    }
    if (indexOfKey(m_selectedKey) < 0) {
        m_selectedKey.clear();
        for (const lw::WallpaperItem &i : m_items) if (i.canApply()) { m_selectedKey = i.key; break; }
        if (m_selectedKey.isEmpty()) m_selectedKey = m_items.first().key;
    }
    saveSettings();
    rebuildLibraryCards();
    updateDetail();
    updatePlaybackUi();
    updateMemoryUi();
    int blocked = 0, caution = 0;
    for (const lw::WallpaperItem &i : m_items) { if (i.report.level == lw::ScanLevel::Blocked) ++blocked; if (i.report.level == lw::ScanLevel::Caution) ++caution; }
    const int playable = lw::playableCount(m_items);
    QString msg = QStringLiteral("已导入 %1 张壁纸 · 可播放 %2 张").arg(out.items.size()).arg(playable);
    if (caution > 0) msg += QStringLiteral(" · 需留意 %1 张").arg(caution);
    if (blocked > 0) msg += QStringLiteral(" · 已阻止 %1 张").arg(blocked);
    if (out.skipped > 0) msg += QStringLiteral("（跳过 %1 个无效项）").arg(out.skipped);
    if (out.installedFilterApplied) {
        if (out.filteredOut > 0) msg += QStringLiteral(" · 已按「已安装」忽略 %1 项").arg(out.filteredOut);
    } else if (!out.warnings.isEmpty()) {
        msg += QStringLiteral(" · ") + out.warnings.first();
    }
    showToast(msg, blocked > 0 ? QStringLiteral("warn") : QStringLiteral("info"));
}

void MainWindow::onAddFiles() {
    QString dir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    const QStringList paths = QFileDialog::getOpenFileNames(this, QStringLiteral("选择壁纸文件"), dir,
        QStringLiteral("支持的壁纸 (*.png *.jpg *.jpeg *.bmp *.webp *.gif *.mp4 *.webm *.mkv *.mov *.avi *.m4v *.wmv *.html *.htm *.pkg *.exe);;所有文件 (*.*)"));
    if (paths.isEmpty()) return;
    QStringList errors;
    lw::ImportResult res = lw::importLocalPaths(paths, &errors);
    if (res.items.isEmpty()) { showToast(errors.isEmpty() ? QStringLiteral("没有可添加的壁纸") : errors.first(), QStringLiteral("error")); return; }
    QHash<QString, lw::WallpaperItem> merged;
    for (const lw::WallpaperItem &old : m_items) merged.insert(old.key, old);
    QString firstKey;
    for (lw::WallpaperItem &item : res.items) {
        if (item.kind == lw::WallpaperKind::Unsupported && item.source == QLatin1String("local")) {
            // Still list it so the scanner can explain why it is not playable.
        }
        item.report = lw::SecurityScanner::staticScan(item);
        if (firstKey.isEmpty()) firstKey = item.key;
        merged.insert(item.key, item);
    }
    m_items = merged.values();
    sortLibrary();
    m_selectedKey = firstKey;
    saveLibrary();
    rebuildLibraryCards();
    updateDetail();
    updatePlaybackUi();
    int blocked = 0; for (const lw::WallpaperItem &i : res.items) if (i.report.level == lw::ScanLevel::Blocked) ++blocked;
    QString msg = QStringLiteral("已添加 %1 张壁纸").arg(res.items.size());
    if (blocked > 0) msg += QStringLiteral(" · 其中 %1 张已阻止").arg(blocked);
    if (!errors.isEmpty()) msg += QStringLiteral(" · 跳过 %1 项").arg(errors.size());
    showToast(msg, blocked > 0 || !errors.isEmpty() ? QStringLiteral("warn") : QStringLiteral("info"));
}

void MainWindow::onAddFolder() {
    const QString dir = QFileDialog::getExistingDirectory(this, QStringLiteral("选择壁纸文件夹（可包含 project.json）"), QDir::homePath());
    if (dir.isEmpty()) return;
    QStringList errors;
    lw::ImportResult res = lw::importLocalPaths({dir}, &errors);
    if (res.items.isEmpty()) { showToast(errors.isEmpty() ? QStringLiteral("无法识别该文件夹中的壁纸") : errors.first(), QStringLiteral("error")); return; }
    QHash<QString, lw::WallpaperItem> merged;
    for (const lw::WallpaperItem &old : m_items) merged.insert(old.key, old);
    QString firstKey;
    for (lw::WallpaperItem &item : res.items) {
        item.report = lw::SecurityScanner::staticScan(item);
        if (firstKey.isEmpty()) firstKey = item.key;
        merged.insert(item.key, item);
    }
    m_items = merged.values();
    sortLibrary();
    m_selectedKey = firstKey;
    saveLibrary();
    rebuildLibraryCards();
    updateDetail();
    updatePlaybackUi();
    const bool blocked = !res.items.isEmpty() && res.items.first().report.level == lw::ScanLevel::Blocked;
    showToast(blocked ? QStringLiteral("已添加并阻止：包含高风险文件") : QStringLiteral("已添加文件夹：%1").arg(res.items.first().title), blocked ? QStringLiteral("warn") : QStringLiteral("info"));
}

void MainWindow::selectKey(const QString &key) {
    if (indexOfKey(key) < 0) return;
    m_selectedKey = key;
    updateSelectionVisuals();
    updateDetail();
}
void MainWindow::onCardClicked(const QString &key) { selectKey(key); }

void MainWindow::startActiveEngine() {
    const lw::WallpaperItem *active = activeItem();
    if (!active || !active->canApply() || !m_settings.playbackEnabled) { updateStatusUi(); return; }
    m_engineFailed = false;
    m_engineStartPending = true;
    QString why;
    if (!m_engine->workerAvailable(&why)) {
        m_engineStartPending = false; m_engineFailed = true; m_nextSwitchAtMs = 0;
        showToast(why, QStringLiteral("error"));
        updatePlaybackUi();
        return;
    }
    m_engine->start(*active, m_settings.targetFps);
    updatePlaybackUi();
}

void MainWindow::onEngineStarted() {
    m_engineStartPending = false;
    m_engineFailed = false;
    updatePlaybackUi();
    updateMemoryUi();
}

void MainWindow::onEngineFailed(const QString &reason) {
    m_engineStartPending = false;
    const QString stillPlaying = m_engine ? m_engine->activeKey() : QString();
    if (!stillPlaying.isEmpty()) {
        // A replacement failed before its first frame; the old wallpaper is still on screen.
        // Keep settings/UI aligned with what is actually displayed instead of showing an error state.
        m_engineFailed = false;
        m_nextSwitchAtMs = 0;
        m_settings.activeKey = stillPlaying;
        saveSettings();
        showToast(QStringLiteral("切换失败，继续播放原壁纸：") + reason, QStringLiteral("error"));
        updateSelectionVisuals();
        updateDetail();
        updatePlaybackUi();
        updateMemoryUi();
        return;
    }
    m_engineFailed = true;
    m_nextSwitchAtMs = 0;
    showToast(QStringLiteral("播放失败：") + reason, QStringLiteral("error"));
    updatePlaybackUi();
    updateMemoryUi();
    if (m_busyOverlay && m_busyOverlay->isVisible()) hideLibraryOverlay();
}

void MainWindow::onEngineUnexpectedExit(const QString &reason) {
    m_engineStartPending = false;
    if (!m_settings.playbackEnabled) return;
    m_engineFailed = true;
    m_nextSwitchAtMs = 0;
    showToast(QStringLiteral("播放中断：") + reason, QStringLiteral("error"));
    updatePlaybackUi();
    updateMemoryUi();
}

void MainWindow::resetRotationTimer() {
    const lw::WallpaperItem *active = activeItem();
    if (m_settings.autoRotate && m_settings.playbackEnabled && !m_pausedByFullscreen && active && active->canApply()) {
        m_nextSwitchAtMs = lw::nextSwitchAtMs(QDateTime::currentMSecsSinceEpoch(), m_settings.intervalMinutes);
        m_fsRemainingMs = 0;
    } else {
        m_nextSwitchAtMs = 0;
    }
    m_lastCountdown.clear();
    updateStatusUi();
}

void MainWindow::applyAndStart(const QString &key) {
    const int idx = indexOfKey(key);
    if (idx < 0) return;
    const lw::WallpaperItem &item = m_items.at(idx);
    if (item.report.level == lw::ScanLevel::Blocked) { showToast(QStringLiteral("该壁纸已被安全检查阻止，无法播放。"), QStringLiteral("error")); return; }
    if (!item.isPlayableKind()) { showToast(QStringLiteral("当前类型暂不支持播放。"), QStringLiteral("warn")); return; }
    if (item.report.level == lw::ScanLevel::Unscanned) { showToast(QStringLiteral("安全检查尚未完成，请稍候。"), QStringLiteral("warn")); return; }
    m_settings.activeKey = key;
    m_settings.playbackEnabled = true;
    m_selectedKey = key;
    m_engineFailed = false;
    m_pausedByFullscreen = false;
    m_fullscreenSightings = 0;
    m_fsRemainingMs = 0;
    saveSettings();
    if (m_settings.pauseOnFullscreen && foregroundIsFullscreen()) {
        m_pausedByFullscreen = true;
        m_fsRemainingMs = intervalMs();
        m_nextSwitchAtMs = 0;
        if (m_engine->isActive()) m_engine->stop(true);
        updateStatusUi();
    } else {
        m_pausedByFullscreen = false;
        startActiveEngine();
        resetRotationTimer();
    }
    updateSelectionVisuals();
    updateDetail();
    updatePlaybackUi();
}

void MainWindow::onApplyClicked() {
    const lw::WallpaperItem *item = selectedItem();
    if (!item) return;
    applyAndStart(item->key);
}

void MainWindow::switchToNext(bool automatic) {
    const QString next = lw::pickNextPlayable(m_items, m_settings.activeKey, m_settings.shuffle, QRandomGenerator::global()->generate());
    if (next.isEmpty()) {
        if (automatic) { resetRotationTimer(); return; }
        showToast(QStringLiteral("没有其他可播放的壁纸；至少再添加或解除阻止一张。"), QStringLiteral("warn"));
        return;
    }
    const int idx = indexOfKey(next);
    if (idx < 0) return;
    const QString title = m_items.at(idx).title;
    applyAndStart(next);
    if (automatic) showToast(QStringLiteral("已按计划切换：") + shortTitle(title, 24), QStringLiteral("info"));
}

void MainWindow::onNextClicked() { switchToNext(false); }

void MainWindow::onPlaybackToggled(bool on) {
    m_settings.playbackEnabled = on;
    if (!on) {
        m_nextSwitchAtMs = 0;
        m_fsRemainingMs = 0;
        m_pausedByFullscreen = false;
        m_fullscreenSightings = 0;
        m_engineStartPending = false;
        m_engineFailed = false;
        if (m_engine->isActive()) m_engine->stop(true);
    } else {
        m_fullscreenSightings = 0;
        const lw::WallpaperItem *active = activeItem();
        if (!active) {
            showToast(QStringLiteral("还没有使用中的壁纸；请先从左侧选择并应用一张。"), QStringLiteral("info"));
        } else if (m_settings.pauseOnFullscreen && foregroundIsFullscreen()) {
            m_pausedByFullscreen = true;
            m_fsRemainingMs = intervalMs();
            m_nextSwitchAtMs = 0;
        } else {
            m_pausedByFullscreen = false;
            m_engineFailed = false;
            startActiveEngine();
            resetRotationTimer();
        }
    }
    saveSettings();
    updatePlaybackUi();
    updateMemoryUi();
}

void MainWindow::onAutoRotateToggled(bool on) {
    m_settings.autoRotate = on;
    if (!on) m_nextSwitchAtMs = 0;
    else if (activeItem() && m_settings.playbackEnabled && !m_pausedByFullscreen) {
        if (m_engineFailed) showToast(QStringLiteral("播放失败状态下不会开始计时；请先重试或更换壁纸。"), QStringLiteral("warn"));
        else resetRotationTimer();
    }
    saveSettings();
    updatePlaybackUi();
}

void MainWindow::onIntervalChanged(int minutes) {
    m_settings.intervalMinutes = qBound(1, minutes, 1440);
    updateIntervalChips();
    if (m_settings.autoRotate && m_settings.playbackEnabled && !m_pausedByFullscreen && activeItem() && m_nextSwitchAtMs > 0 && !m_engineFailed) {
        m_nextSwitchAtMs = lw::nextSwitchAtMs(QDateTime::currentMSecsSinceEpoch(), m_settings.intervalMinutes);
    }
    saveSettings();
    updateStatusUi();
}

void MainWindow::onShuffleToggled(bool on) { m_settings.shuffle = on; saveSettings(); updatePlaybackUi(); }

void MainWindow::onFullscreenPauseToggled(bool on) {
    m_settings.pauseOnFullscreen = on;
    m_fullscreenSightings = 0;
    if (!on && m_pausedByFullscreen) {
        m_pausedByFullscreen = false;
        startActiveEngine();
        if (m_settings.autoRotate) m_nextSwitchAtMs = QDateTime::currentMSecsSinceEpoch() + (m_fsRemainingMs > 0 ? m_fsRemainingMs : intervalMs());
        m_fsRemainingMs = 0;
    }
    saveSettings();
    updatePlaybackUi();
}

void MainWindow::onPlaybackTick() {
    const lw::WallpaperItem *active = activeItem();
    if (m_settings.playbackEnabled && m_settings.autoRotate && !m_pausedByFullscreen && !m_engineFailed && active && active->canApply() && m_nextSwitchAtMs > 0 && !m_engineStartPending) {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (now >= m_nextSwitchAtMs) {
            switchToNext(true);
            return;
        }
    }
    if (!m_uiBuilt || !isVisible()) return;
    const QString cd = countdownText();
    if (cd != m_lastCountdown) {
        m_lastCountdown = cd;
        updateStatusUi();
    }
}

void MainWindow::onFullscreenTick() {
    if (!m_settings.pauseOnFullscreen || !m_settings.playbackEnabled) {
        m_fullscreenSightings = 0;
        if (m_pausedByFullscreen) { m_pausedByFullscreen = false; updatePlaybackUi(); }
        return;
    }
    const lw::WallpaperItem *active = activeItem();
    if (!active || !active->canApply()) { m_fullscreenSightings = 0; return; }
    const bool fs = foregroundIsFullscreen();
    if (fs && !m_pausedByFullscreen) {
        if (++m_fullscreenSightings < kFullscreenConfirmTicks) return;
        m_pausedByFullscreen = true;
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        m_fsRemainingMs = m_nextSwitchAtMs > 0 ? qMax<qint64>(0, m_nextSwitchAtMs - now) : 0;
        m_nextSwitchAtMs = 0;
        m_engineStartPending = false;
        if (m_engine->isActive()) m_engine->stop(true);
        saveSettings();
        updatePlaybackUi();
        updateMemoryUi();
    } else if (!fs && m_pausedByFullscreen) {
        m_fullscreenSightings = 0;
        m_pausedByFullscreen = false;
        m_engineFailed = false;
        startActiveEngine();
        if (m_settings.autoRotate) m_nextSwitchAtMs = QDateTime::currentMSecsSinceEpoch() + (m_fsRemainingMs > 0 ? m_fsRemainingMs : intervalMs());
        else m_nextSwitchAtMs = 0;
        m_fsRemainingMs = 0;
        saveSettings();
        updatePlaybackUi();
    }
    else if (!fs) {
        m_fullscreenSightings = 0;
    }
}

void MainWindow::onOpenLocation() {
    const lw::WallpaperItem *item = selectedItem();
    if (!item) return;
    const QString path = QDir::toNativeSeparators(item->targetPath);
    const QFileInfo fi(item->targetPath);
#ifdef Q_OS_WIN
    if (fi.isDir()) {
        ShellExecuteW(nullptr, L"open", reinterpret_cast<LPCWSTR>(path.utf16()), nullptr, nullptr, SW_SHOWNORMAL);
    } else {
        const QString arg = QStringLiteral("/select,\"%1\"").arg(path);
        ShellExecuteW(nullptr, L"open", L"explorer.exe", reinterpret_cast<LPCWSTR>(arg.utf16()), nullptr, SW_SHOWNORMAL);
    }
#else
    QDesktopServices::openUrl(QUrl::fromLocalFile(fi.isDir() ? item->targetPath : fi.absolutePath()));
#endif
}

void MainWindow::onDefenderScan() {
    if (m_defenderBusyAny) return;
    const lw::WallpaperItem *item = selectedItem();
    if (!item) return;
    if (!lw::SecurityScanner::defenderAvailable()) { showToast(QStringLiteral("本机未找到 Windows Defender 命令行组件。"), QStringLiteral("warn")); return; }
    if (m_defenderWatcher->isRunning()) return;
    const lw::WallpaperItem copy = *item;
    m_defenderBusyAny = true;
    m_defenderKey = copy.key;
    updateSecurityBox();
    showToast(QStringLiteral("正在调用 Windows Defender 复核，请稍候…"), QStringLiteral("info"));
    m_defenderWatcher->setFuture(QtConcurrent::run([copy]() {
        DefenderOutcome out;
        out.key = copy.key;
        out.report = lw::SecurityScanner::defenderScan(copy);
        return out;
    }));
}

void MainWindow::onDefenderFinished() {
    if (!m_defenderWatcher) return;
    const DefenderOutcome out = m_defenderWatcher->result();
    m_defenderBusyAny = false;
    const int idx = indexOfKey(out.key);
    if (idx < 0) { updateSecurityBox(); return; }
    m_items[idx].report = out.report;
    const bool blockedNow = out.report.level == lw::ScanLevel::Blocked;
    const bool wasActive = m_settings.activeKey == out.key;
    saveLibrary();
    if (blockedNow) {
        if (wasActive) {
            if (m_engine->isActive()) m_engine->stop(true);
            m_nextSwitchAtMs = 0;
            m_engineFailed = false;
            m_pausedByFullscreen = false;
            m_settings.activeKey.clear();
            saveSettings();
            showToast(QStringLiteral("Defender 检出威胁：已阻止并停止该壁纸。"), QStringLiteral("error"));
        } else {
            showToast(QStringLiteral("Defender 检出威胁：该壁纸已被阻止。"), QStringLiteral("error"));
        }
    } else if (out.report.defender == lw::DefenderState::Clean) {
        showToast(QStringLiteral("Defender 复核通过：未发现威胁。"), QStringLiteral("info"));
    } else if (out.report.defender == lw::DefenderState::Unavailable) {
        showToast(QStringLiteral("Defender 不可用：") + out.report.defenderMessage, QStringLiteral("warn"));
    } else {
        showToast(QStringLiteral("Defender 复核未完成：") + out.report.defenderMessage, QStringLiteral("warn"));
    }
    rebuildLibraryCards();
    updateDetail();
    updatePlaybackUi();
    updateMemoryUi();
}

void MainWindow::closeEvent(QCloseEvent *event) {
    const bool canStayInTray = m_settings.closeToTray && m_tray && QSystemTrayIcon::isSystemTrayAvailable();
    if (!m_quitting && canStayInTray) {
        event->ignore();
        hideToTray();
        return;
    }
    m_quitting = true;
    saveSettings();
    saveLibrary();
    if (m_engine) m_engine->stop(true);
    if (m_tray) m_tray->hide();
    event->accept();
    QTimer::singleShot(0, qApp, []() { QCoreApplication::quit(); });
}

void MainWindow::onCloseToTrayToggled(bool on) {
    m_settings.closeToTray = on;
    saveSettings();
    showToast(on ? QStringLiteral("关闭窗口后将留在托盘继续播放") : QStringLiteral("关闭窗口将退出 LumaWall"), QStringLiteral("info"));
}

void MainWindow::onAutoStartToggled(bool on) {
    QString error;
    if (!lw::setAutoStartEnabled(on, QCoreApplication::applicationFilePath(), &error)) {
        m_autoStartOn = lw::autoStartEnabled();
        if (m_autoStartToggle) {
            QSignalBlocker b(m_autoStartToggle);
            m_autoStartToggle->setChecked(m_autoStartOn);
        }
        showToast(QStringLiteral("设置开机自启动失败：") + error, QStringLiteral("error"));
        return;
    }
    m_autoStartOn = on;
    showToast(on ? QStringLiteral("已开启开机自启动：登录 Windows 后自动在托盘运行") : QStringLiteral("已关闭开机自启动"), QStringLiteral("info"));
}
