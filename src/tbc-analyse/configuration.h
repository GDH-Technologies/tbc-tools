/******************************************************************************
 * configuration.h
 * tbc-analyse - TBC output analysis GUI
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 * SPDX-FileCopyrightText: 2018-2025 Simon Inns
 *
 * This file is part of tbc-tools.
 ******************************************************************************/

#ifndef CONFIGURATION_H
#define CONFIGURATION_H

#include <QObject>
#include <QCoreApplication>
#include <QMap>
#include <QSettings>
#include <QStandardPaths>
#include <QApplication>
#include <QDir>
#include <QDebug>

// Names of the per-purpose "last used directory" slots kept in the
// [directories] group. Each kind of file remembers its own directory, so the
// export output picker does not follow the audio-track picker around.
namespace DirectoryPurpose {
constexpr const char *Export = "exportDirectory";
constexpr const char *AudioTrack = "audioTrackDirectory";
constexpr const char *Metadata = "metadataDirectory";
constexpr const char *Profile = "profileDirectory";
constexpr const char *Efm = "efmDirectory";
constexpr const char *Teletext = "teletextDirectory";
constexpr const char *Plugin = "pluginDirectory";
} // namespace DirectoryPurpose

#include "tbc/vbiprocessingoptions.h"
#include "framesnapshot.h"

// "Extract slideshow stills": its own snapshot options (until first saved,
// those of "Save frame as PNG" with each photo averaged), the shortest hold
// that counts as a photo, and the last output folder
struct SlideshowExtractOptions {
    FrameSnapshot::Options snapshot = [] {
        FrameSnapshot::Options options;
        options.stillMode = FrameSnapshot::StillMode::Average;
        return options;
    }();
    double minHoldSeconds = 1.0;
    QString outputDirectory; // empty: "<tape>_stills" next to the .tbc
    // The dialog's size and splitter positions (QWidget/QSplitter saveState)
    QByteArray dialogGeometry;
    QByteArray dialogColumns;
    QByteArray dialogRows;
};

// Advanced export options (Export page -> Advanced options dialog). Defaults
// mirror the tbc-video-export CLI defaults; the persisted state applies to
// both the main and the proxy exports.
struct ExportAdvancedOptions {
    bool exportMetadata = true;             // --export-metadata
    bool disableMetadataEmbedding = false;  // --no-attach-json
    bool letterboxCrop = false;             // --letterbox (default active-area framing only)
    bool forceAnamorphic = false;           // --force-anamorphic (not with letterbox crop)
    bool reverseFieldOrder = false;         // --reverse (forces --no-dropout-correct)
    bool twoStep = false;                   // --two-step
    int outputPadding = 0;                  // --output-padding (0 = off)
    int threads = 0;                        // --threads (0 = process defaults)
    bool ignoreLossyCodecWarnings = false;  // export without the lossy-profile confirmation
};

class Configuration : public QObject
{
    Q_OBJECT
public:
    explicit Configuration(QObject *parent = nullptr);
    ~Configuration() override;

    void writeConfiguration(void);
    void readConfiguration(void);

    // Get and set methods - Directories
    void setSourceDirectory(QString sourceDirectory);
    QString getSourceDirectory(void);
    void setPngDirectory(QString pngDirectory);
    QString getPngDirectory(void);

    // Per-purpose last-used directory memory. purpose is one of the
    // DirectoryPurpose names. getLastDirectory() returns the remembered
    // directory when it still exists, otherwise the caller's contextual
    // fallback, otherwise the source directory, otherwise the home directory.
    QString getLastDirectory(const QString &purpose, const QString &fallback = QString());
    void setLastDirectory(const QString &purpose, const QString &path);

    // Get and set methods - windows
    void setMainWindowGeometry(QByteArray mainWindowGeometry);
    QByteArray getMainWindowGeometry(void);
    void setMainWindowScaleFactor(double mainWindowScaleFactor);
    double getMainWindowScaleFactor(void);
    void setVbiDialogGeometry(QByteArray vbiDialogGeometry);
    QByteArray getVbiDialogGeometry(void);
    void setOscilloscopeDialogGeometry(QByteArray oscilloscopeDialogGeometry);
    QByteArray getOscilloscopeDialogGeometry(void);
    void setVectorscopeDialogGeometry(QByteArray vectorscopeDialogGeometry);
    QByteArray getVectorscopeDialogGeometry(void);
    void setWaveformMonitorDialogGeometry(QByteArray waveformMonitorDialogGeometry);
    QByteArray getWaveformMonitorDialogGeometry(void);
    void setDropoutAnalysisDialogGeometry(QByteArray dropoutAnalysisDialogGeometry);
    QByteArray getDropoutAnalysisDialogGeometry(void);
    void setVisibleDropoutAnalysisDialogGeometry(QByteArray visibleDropoutDialogGeometry);
    QByteArray getVisibleDropoutAnalysisDialogGeometry(void);
    void setBlackSnrAnalysisDialogGeometry(QByteArray blackSnrAnalysisDialogGeometry);
    QByteArray getBlackSnrAnalysisDialogGeometry(void);
    void setWhiteSnrAnalysisDialogGeometry(QByteArray whiteSnrAnalysisDialogGeometry);
    QByteArray getWhiteSnrAnalysisDialogGeometry(void);
    void setClosedCaptionDialogGeometry(QByteArray closedCaptionDialogGeometry);
    QByteArray getClosedCaptionDialogGeometry(void);
    void setVideoParametersDialogGeometry(QByteArray videoParametersConfigDialogGeometry);
    QByteArray getVideoParametersDialogGeometry(void);
    void setChromaDecoderConfigDialogGeometry(QByteArray chromaDecoderConfigDialogGeometry);
    QByteArray getChromaDecoderConfigDialogGeometry(void);
    void setFieldTimingDialogGeometry(QByteArray fieldTimingDialogGeometry);
    QByteArray getFieldTimingDialogGeometry(void);

    // Get and set methods - view options
    void setToggleChromaDuringSeek(bool toggleChromaDuringSeek);
    bool getToggleChromaDuringSeek(void);
    void setSkipBySegments(bool skipBySegments);
    bool getSkipBySegments(void);
    void setWaveformPhosphorMode(bool waveformPhosphorMode);
    bool getWaveformPhosphorMode(void);
    void setGenerateProxyEnabled(bool generateProxyEnabled);
    bool getGenerateProxyEnabled(void);
    void setExportProfileConfigEnabled(bool exportProfileConfigEnabled);
    bool getExportProfileConfigEnabled(void);
    void setExportProfileConfigPath(QString exportProfileConfigPath);
    QString getExportProfileConfigPath(void);
    void setResizeFrameWithWindow(bool resizeFrameWithWindow);
    bool getResizeFrameWithWindow(void);
    void setShowExportBoundary(bool showExportBoundary);
    bool getShowExportBoundary(void);
    void setExportBoundaryThickness(qint32 exportBoundaryThickness);
    qint32 getExportBoundaryThickness(void);
    void setUiScaleFactor(double uiScaleFactor);
    double getUiScaleFactor(void);

    // Get and set methods - RF segment export (FLAC-Chop)
    void setRfExportFlacChopPath(QString flacChopPath);
    QString getRfExportFlacChopPath(void);
    void setRfExportSourcePath(QString sourcePath);
    QString getRfExportSourcePath(void);
    void setRfExportPadBeforeMs(qint32 padBeforeMs);
    qint32 getRfExportPadBeforeMs(void);
    void setRfExportPadAfterMs(qint32 padAfterMs);
    qint32 getRfExportPadAfterMs(void);
    void setSaveAllAlsoExportRf(bool saveAllAlsoExportRf);
    bool getSaveAllAlsoExportRf(void);

    // Get and set methods - update checker
    void setUpdateCheckEnabled(bool updateCheckEnabled);
    bool getUpdateCheckEnabled(void);
    void setLastUpdateCheckTimestamp(QString lastUpdateCheckTimestamp);
    QString getLastUpdateCheckTimestamp(void);
    void setSkippedUpdateVersion(QString skippedUpdateVersion);
    QString getSkippedUpdateVersion(void);

    // Get and set methods - theme (Themes menu persistence). Mode strings
    // match the Themes menu action data: stock-system, stock-dark,
    // stock-light. When keepChoice is false the stored mode is ignored at
    // startup (the app follows the OS light/dark scheme).
    void setKeepThemeChoice(bool keepThemeChoice);
    bool getKeepThemeChoice(void);
    void setThemeMode(QString themeMode);
    QString getThemeMode(void);
    // Widget style override persistence (Themes menu Qt style actions, e.g.
    // Fusion/Windows). Empty = no style override. Like the mode, only
    // applied at startup when keepChoice is true.
    void setThemeStyle(QString themeStyle);
    QString getThemeStyle(void);

    // Get and set methods - CUDA plugin registry
    void setCudaPluginInstalledVersion(QString version);
    QString getCudaPluginInstalledVersion(void);
    void setCudaPluginReleaseTag(QString tag);
    QString getCudaPluginReleaseTag(void);
    void setCudaPluginSha256(QString sha256);
    QString getCudaPluginSha256(void);
    void setCudaPluginEnabled(bool enabled);
    bool getCudaPluginEnabled(void);
    void setCudaPluginTrusted(bool trusted);
    bool getCudaPluginTrusted(void);
    void setCudaPluginInstallPath(QString path);
    QString getCudaPluginInstallPath(void);

    // Get and set methods - VBI processing options
    void setVbiProcessingOptions(const VbiProcessingOptions &options);
    VbiProcessingOptions getVbiProcessingOptions(void);

    // Get and set methods - "Save frame as PNG" options
    void setFrameSnapshotOptions(const FrameSnapshot::Options &options);
    FrameSnapshot::Options getFrameSnapshotOptions(void);

    // Get and set methods - "Extract slideshow stills" options
    void setSlideshowExtractOptions(const SlideshowExtractOptions &options);
    SlideshowExtractOptions getSlideshowExtractOptions(void);
    // Get and set methods - advanced export options
    // Export tab audio Monitor ticks, one '0'/'1' per track ("0000" = none)
    void setAudioMonitorTracks(const QString &tracks);
    QString getAudioMonitorTracks(void);
    void setExportAdvancedOptions(const ExportAdvancedOptions &options);
    ExportAdvancedOptions getExportAdvancedOptions(void);

signals:

public slots:

private:
    QSettings *configuration;

    // Directories
    struct Directories {
        QString sourceDirectory; // Last used directory for .tbc files
        QString pngDirectory; // Last used directory for .png files
        QMap<QString, QString> lastUsed; // Last used directory per DirectoryPurpose
    };

    // Window geometry and settings
    struct Windows {
        QByteArray mainWindowGeometry;
        double mainWindowScaleFactor;
        QByteArray vbiDialogGeometry;
        QByteArray oscilloscopeDialogGeometry;
        QByteArray vectorscopeDialogGeometry;
        QByteArray waveformMonitorDialogGeometry;
        QByteArray dropoutAnalysisDialogGeometry;
        QByteArray visibleDropoutAnalysisDialogGeometry;
        QByteArray blackSnrAnalysisDialogGeometry;
        QByteArray whiteSnrAnalysisDialogGeometry;
        QByteArray closedCaptionDialogGeometry;
        QByteArray videoParametersDialogGeometry;
        QByteArray chromaDecoderConfigDialogGeometry;
        QByteArray fieldTimingDialogGeometry;
    };

    // View options
    struct ViewOptions {
        bool toggleChromaDuringSeek;
        bool skipBySegments;
        bool waveformPhosphorMode;
        bool generateProxyEnabled;
        bool exportProfileConfigEnabled;
        QString exportProfileConfigPath;
        bool resizeFrameWithWindow;
        bool showExportBoundary;
        qint32 exportBoundaryThickness;
        double uiScaleFactor; // Qt scale factor for the whole UI; 0 = follow the OS
        bool exportBoundaryThicknessUserSet;
    };

    // Update checker options
    struct UpdateCheck {
        bool enabled;                     // Master toggle for the weekly automatic check
        QString lastCheckTimestamp;       // ISO-8601 UTC of the last attempted check (empty = never)
        QString skippedVersion;           // Normalised version the user dismissed (empty = none)
    };

    // CUDA plugin registry entry (one plugin: the CUDA runtime for nnTransform3D GPU accel)
    struct CudaPlugin {
        QString installedVersion;         // Normalised version string (empty = not installed)
        QString releaseTag;               // GitHub release tag the package came from (e.g. cuda-plugin-v1)
        QString sha256;                   // Aggregate SHA-256 of the installed package (verification digest)
        bool enabled;                     // Whether the plugin should be loaded at runtime
        bool trusted;                     // User-granted trust (must be true before download/load)
        QString installPath;              // Absolute path where the plugin DLLs/SOs were installed
    };

    // RF segment export options (FLAC-Chop integration, issue #29)
    struct RfExport {
        QString flacChopPath;     // Persisted FLAC-Chop binary path (empty = auto-resolve)
        QString sourcePath;       // RF capture remembered from the last successful export (empty = discover)
        qint32 padBeforeMs;       // Padding before the frame's first field (ms)
        qint32 padAfterMs;        // Padding after the frame's end boundary (ms)
        bool saveAllAlsoExportRf; // "Also export source RF segment" checkbox in save-all-PNGs
    };

    // Theme options (Themes menu persistence; additive keys - older config
    // files fall back to defaults)
    struct Theme {
        bool keepChoice;          // Keep the user's theme choice between sessions
        QString mode;             // stock-system, stock-dark or stock-light
        QString style;            // Qt widget style override (empty = none)
    };

    // Overall settings structure
    struct Settings {
        qint32 version;
        Directories directories;
        Windows windows;
        ViewOptions viewOptions;
        UpdateCheck updateCheck;
        CudaPlugin cudaPlugin;
        RfExport rfExport;
        Theme theme;
        VbiProcessingOptions vbiProcessing;
        FrameSnapshot::Options frameSnapshot;
        SlideshowExtractOptions slideshowExtract;
        ExportAdvancedOptions exportAdvancedOptions;
        QString audioMonitorTracks;
    } settings;

    void setDefault(void);
};

#endif // CONFIGURATION_H
