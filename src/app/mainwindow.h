#pragma once

#include "core/models.h"
#include "core/settings.h"

#include <QFutureWatcher>
#include <QHash>
#include <QMainWindow>
#include <QSet>
#include <QStringList>

class QButtonGroup;
class QFrame;
class QGridLayout;
class QLabel;
class QLineEdit;
class QMenu;
class QPushButton;
class QScrollArea;
class QSpinBox;
class QStackedWidget;
class QSystemTrayIcon;
class QTimer;
class QVBoxLayout;
class BusyOverlay;
class PreviewWidget;
class ToggleSwitch;
class WallpaperCard;

namespace lw { class EngineManager; }

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    MainWindow(const QString &dataDir, const QString &engineDir, QWidget *parent = nullptr);
    ~MainWindow() override;
    QString dataDir() const;
    void showAndActivate();
    void quitApplication();

protected:
    void closeEvent(QCloseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;

private slots:
    void onSearchChanged(const QString &text);
    void onFilterChanged(int id);
    void onImportSteam();
    void onAddFiles();
    void onAddFolder();
    void onImportFinished();
    void onCardClicked(const QString &key);
    void onApplyClicked();
    void onNextClicked();
    void onOpenLocation();
    void onDefenderScan();
    void onDefenderFinished();
    void onPlaybackToggled(bool on);
    void onAutoRotateToggled(bool on);
    void onIntervalChanged(int minutes);
    void onShuffleToggled(bool on);
    void onFullscreenPauseToggled(bool on);
    void onCloseToTrayToggled(bool on);
    void onAutoStartToggled(bool on);
    void onPlaybackTick();
    void onFullscreenTick();
    void onMemoryTick();
    void onEngineStarted();
    void onEngineFailed(const QString &reason);
    void onEngineUnexpectedExit(const QString &reason);

private:
    struct ImportOutcome {
        QList<lw::WallpaperItem> items;
        QStringList libraries;
        QStringList workshopRoots;
        QStringList warnings;
        int skipped = 0;
        int filteredOut = 0;
        bool installedFilterApplied = false;
        QString fatal;
    };
    struct DefenderOutcome {
        QString key;
        lw::ScanReport report;
    };

    void buildUi();
    QWidget *buildHeader();
    QWidget *buildLibraryPanel();
    QWidget *buildDetailPanel();
    QWidget *buildControlPanel();
    QWidget *buildEmptyLibraryPage();
    QWidget *makeToggleRow(const QString &title, const QString &caption, ToggleSwitch *toggle);
    void rebuildLibraryCards();
    void applyLibraryFilter();
    void updateLibraryHeader();
    void updateEmptyLibrary();
    void updateSelectionVisuals();
    void updateDetail();
    void updateSecurityBox();
    void updatePlaybackUi();
    void updateStatusUi();
    void updateCountdownUi();
    void updateMemoryUi();
    void updateIntervalChips();
    void updateEngineButtons();
    void saveSettings();
    void saveLibrary();
    void showToast(const QString &text, const QString &tone = QStringLiteral("info"));
    void positionOverlays();
    void showLibraryOverlay(const QString &title, const QString &subtitle);
    void hideLibraryOverlay();
    void applyHwndTheme();
    void ensureUiBuilt();
    void tearDownUi();
    void trimWorkingSet();
    void setupTray();
    void hideToTray();
    void showTrayHintOnce();
    void startActiveEngine();
    void pauseActiveEngine(bool userPaused);
    void resetRotationTimer();
    void switchToNext(bool automatic);
    int indexOfKey(const QString &key) const;
    lw::WallpaperItem *activeItem();
    const lw::WallpaperItem *activeItem() const;
    lw::WallpaperItem *selectedItem();
    const lw::WallpaperItem *selectedItem() const;
    void selectKey(const QString &key);
    void sortLibrary();
    void mergeItems(QList<lw::WallpaperItem> incoming, bool replaceSteam);
    QString countdownText() const;
    qint64 intervalMs() const;
    void applyAndStart(const QString &key);
    void stopEngineAndTimer();
    void showImportOutcome(bool forSteam);

    lw::AppStore m_store;
    lw::AppSettings m_settings;
    QList<lw::WallpaperItem> m_items;
    QString m_selectedKey;
    QString m_searchText;
    int m_filterId = 0;
    bool m_importing = false;
    bool m_defenderBusyAny = false;
    bool m_pausedByFullscreen = false;
    int m_fullscreenSightings = 0;
    bool m_engineFailed = false;
    bool m_engineStartPending = false;
    qint64 m_nextSwitchAtMs = 0;
    qint64 m_fsRemainingMs = 0;
    bool m_wasFullscreenPaused = false;
    QString m_lastCountdown;
    bool m_hwndStyled = false;
    bool m_uiBuilt = false;
    bool m_quitting = false;
    bool m_autoStartOn = false;
    bool m_trayHintShown = false;
    QString m_pendingSelectAfterImport;

    lw::EngineManager *m_engine = nullptr;
    QFutureWatcher<ImportOutcome> *m_importWatcher = nullptr;
    QFutureWatcher<DefenderOutcome> *m_defenderWatcher = nullptr;
    QString m_defenderKey;

    QTimer *m_playbackTimer = nullptr;
    QTimer *m_fullscreenTimer = nullptr;
    QTimer *m_memoryTimer = nullptr;
    QTimer *m_toastTimer = nullptr;
    QSystemTrayIcon *m_tray = nullptr;
    QMenu *m_trayMenu = nullptr;

    // Header
    QLabel *m_statusPill = nullptr;
    QPushButton *m_addBtn = nullptr;
    QPushButton *m_importBtn = nullptr;

    // Library
    QLabel *m_countLabel = nullptr;
    QLineEdit *m_searchEdit = nullptr;
    QButtonGroup *m_filterGroup = nullptr;
    QStackedWidget *m_libraryStack = nullptr;
    QScrollArea *m_libraryScroll = nullptr;
    QWidget *m_emptyPage = nullptr;
    QLabel *m_emptyIcon = nullptr;
    QLabel *m_emptyTitle = nullptr;
    QLabel *m_emptyText = nullptr;
    QPushButton *m_emptyPrimary = nullptr;
    QPushButton *m_emptySecondary = nullptr;
    QHash<QString, WallpaperCard *> m_cards;
    QWidget *m_cardsContent = nullptr;
    QGridLayout *m_cardsGrid = nullptr;
    int m_visibleCardCount = 0;
    int m_gridRowStretch = -1;
    QString m_applyButtonSignature;

    // Detail
    PreviewWidget *m_preview = nullptr;
    QLabel *m_detailTitle = nullptr;
    QLabel *m_detailMeta = nullptr;
    QFrame *m_securityBox = nullptr;
    QLabel *m_secBadge = nullptr;
    QLabel *m_secSummary = nullptr;
    QVBoxLayout *m_findingsLayout = nullptr;
    QLabel *m_secFoot = nullptr;
    QPushButton *m_defenderBtn = nullptr;
    QPushButton *m_applyBtn = nullptr;
    QPushButton *m_openBtn = nullptr;

    // Controls
    ToggleSwitch *m_playToggle = nullptr;
    ToggleSwitch *m_autoToggle = nullptr;
    ToggleSwitch *m_shuffleToggle = nullptr;
    ToggleSwitch *m_fullscreenToggle = nullptr;
    ToggleSwitch *m_trayToggle = nullptr;
    ToggleSwitch *m_autoStartToggle = nullptr;
    QLabel *m_nowTitle = nullptr;
    QLabel *m_nowStatus = nullptr;
    QLabel *m_nowDot = nullptr;
    QPushButton *m_nextBtn = nullptr;
    QSpinBox *m_intervalSpin = nullptr;
    QList<QPushButton *> m_presetChips;
    QLabel *m_memTotal = nullptr;
    QLabel *m_memBreakdown = nullptr;
    QString m_nowTitleFull;

    // Overlays
    BusyOverlay *m_busyOverlay = nullptr;
    QLabel *m_toast = nullptr;
};
