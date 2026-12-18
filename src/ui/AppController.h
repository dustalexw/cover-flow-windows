#pragma once
#include "audio/AnalogFX.h"
#include "core/Lyrics.h"
#include "core/MusicLookupClient.h"
#include "core/LastFm.h"
#include <QObject>
#include <QSettings>
#include <QUrl>
#include <QVariant>
#include <functional>

class LibraryStore;
class PlaybackEngine;
#include "audio/Player.h"
#include "ui/AlbumModel.h"
class ArtworkImageProvider;

// Everything QML needs: library, player, settings, banners, lyrics and lookups.
class AppController : public QObject {
    Q_OBJECT
    Q_PROPERTY(AlbumModel *albums READ albums CONSTANT)
    Q_PROPERTY(Player *player READ player CONSTANT)
    Q_PROPERTY(LastFmScrobbler *lastfm READ lastfm CONSTANT)
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QString debugState READ debugState CONSTANT)
    // Settings (same key names as the macOS UserDefaults)
    Q_PROPERTY(int browseMode READ browseMode WRITE setBrowseMode NOTIFY settingsChanged)
    Q_PROPERTY(QString browsedAlbumId READ browsedAlbumId WRITE setBrowsedAlbumId NOTIFY browsedChanged)
    Q_PROPERTY(bool showQueue READ showQueue WRITE setShowQueue NOTIFY settingsChanged)
    Q_PROPERTY(int theme READ theme WRITE setTheme NOTIFY settingsChanged)
    Q_PROPERTY(bool albumViewOpen READ albumViewOpen WRITE setAlbumViewOpen NOTIFY settingsChanged)
    Q_PROPERTY(bool writeEditsToFiles READ writeEditsToFiles WRITE setWriteEditsToFiles NOTIFY settingsChanged)
    Q_PROPERTY(bool canEmbedArtwork READ canEmbedArtwork CONSTANT)
    // Bumps whenever an analog.* / coverFlip.* setting changes (for QML bindings).
    Q_PROPERTY(int mediaRevision READ mediaRevision NOTIFY mediaChanged)
    Q_PROPERTY(QString playingMedia READ playingMedia NOTIFY mediaChanged)
    Q_PROPERTY(bool albumViewKeepOnTop READ albumViewKeepOnTop WRITE setAlbumViewKeepOnTop NOTIFY settingsChanged)
    // Import + banners
    Q_PROPERTY(bool keepOrganized READ keepOrganized WRITE setKeepOrganized NOTIFY settingsChanged)
    Q_PROPERTY(QString mediaImportMode READ mediaImportMode WRITE setMediaImportMode NOTIFY settingsChanged)
    Q_PROPERTY(QString mediaFolder READ mediaFolder NOTIFY settingsChanged)
    Q_PROPERTY(bool mediaFolderIsDefault READ mediaFolderIsDefault NOTIFY settingsChanged)
    Q_PROPERTY(bool hasDemo READ hasDemo NOTIFY demoChanged)
    Q_PROPERTY(QString dataFolder READ dataFolder CONSTANT)
    Q_PROPERTY(bool importing READ importing NOTIFY importChanged)
    Q_PROPERTY(QString importStatus READ importStatus NOTIFY importChanged)
    Q_PROPERTY(QString bannerText READ bannerText NOTIFY bannerChanged)
    Q_PROPERTY(QString bannerDetails READ bannerDetails NOTIFY bannerChanged)
    Q_PROPERTY(QString bannerTone READ bannerTone NOTIFY bannerChanged)
    // Queue
    Q_PROPERTY(QVariantList queueItems READ queueItems NOTIFY queueItemsChanged)
    Q_PROPERTY(QString currentArtwork READ currentArtwork NOTIFY currentArtworkChanged)
    // Lyrics for the current track
    Q_PROPERTY(QVariantList lyricLines READ lyricLines NOTIFY lyricsChanged)
    Q_PROPERTY(QString lyricsPlain READ lyricsPlain NOTIFY lyricsChanged)
    Q_PROPERTY(bool lyricsSynced READ lyricsSynced NOTIFY lyricsChanged)
    Q_PROPERTY(bool hasLyrics READ hasLyrics NOTIFY lyricsChanged)
    Q_PROPERTY(QString lyricsSource READ lyricsSource NOTIFY lyricsChanged)
    Q_PROPERTY(QString lyricsError READ lyricsError NOTIFY lyricsChanged)
    // Online lookups
    Q_PROPERTY(bool lookupBusy READ lookupBusy NOTIFY lookupChanged)
    Q_PROPERTY(QString lookupMessage READ lookupMessage NOTIFY lookupChanged)
    Q_PROPERTY(QVariantList lyricResults READ lyricResults NOTIFY lookupChanged)
    Q_PROPERTY(QVariantList artworkResults READ artworkResults NOTIFY lookupChanged)
    Q_PROPERTY(QString artworkPreview READ artworkPreview NOTIFY lookupChanged)
    Q_PROPERTY(QVariantList artCandidates READ artCandidates NOTIFY lookupChanged)
public:
    AppController(LibraryStore *library, PlaybackEngine *engine, Player *player, ArtworkImageProvider *images, QObject *parent = nullptr);

    AlbumModel *albums() const { return m_albums; }
    Player *player() const { return m_player; }
    LastFmScrobbler *lastfm() const { return m_lastfm; }
    QString version() const { return QStringLiteral(COVERFLOW_VERSION); }
    QString debugState() const { return qEnvironmentVariable("COVERFLOW_DEBUG_STATE"); }

    int browseMode() const { return m_settings.value("browseMode", 0).toInt(); }
    void setBrowseMode(int m) { m_settings.setValue("browseMode", m); emit settingsChanged(); }
    QString browsedAlbumId() const { return m_settings.value("browsedAlbum").toString(); }
    void setBrowsedAlbumId(const QString &id);
    bool showQueue() const { return m_settings.value("showQueue", false).toBool(); }
    void setShowQueue(bool v) { m_settings.setValue("showQueue", v); emit settingsChanged(); }
    int theme() const { return m_settings.value("theme", 0).toInt(); }
    void setTheme(int t) { m_settings.setValue("theme", t); emit settingsChanged(); }
    bool albumViewOpen() const { return m_settings.value("albumView.open", false).toBool(); }
    void setAlbumViewOpen(bool v) { m_settings.setValue("albumView.open", v); emit settingsChanged(); }
    bool albumViewKeepOnTop() const { return m_settings.value("albumView.keepOnTop", true).toBool(); }
    void setAlbumViewKeepOnTop(bool v) { m_settings.setValue("albumView.keepOnTop", v); emit settingsChanged(); }

    bool writeEditsToFiles() const { return m_settings.value("tags.writeEditsToFiles", false).toBool(); }
    void setWriteEditsToFiles(bool v) { m_settings.setValue("tags.writeEditsToFiles", v); emit settingsChanged(); }
    bool canEmbedArtwork() const;

    // Keep media organized (MediaLibrarySettings): media.keepOrganized, media.importMode, media.folder.
    bool keepOrganized() const { return m_settings.value("media.keepOrganized", false).toBool(); }
    void setKeepOrganized(bool v);
    QString mediaImportMode() const { return m_settings.value("media.importMode", "copy").toString() == "move" ? "move" : "copy"; }
    void setMediaImportMode(const QString &mode);
    QString mediaFolder() const;
    bool mediaFolderIsDefault() const;
    Q_INVOKABLE void setMediaFolder(const QUrl &folder);
    Q_INVOKABLE void resetMediaFolder();
    Q_INVOKABLE void revealMediaFolder();
    Q_INVOKABLE int tracksOutsideMediaFolder() const;
    Q_INVOKABLE void organizeExisting();
    // Demo collection.
    bool hasDemo() const;
    Q_INVOKABLE void addDemoCollection();
    Q_INVOKABLE void removeDemoCollection();
    QString dataFolder() const;
    Q_INVOKABLE void revealDataFolder();
    Q_INVOKABLE void removeAll();

    bool importing() const;
    QString importStatus() const { return m_importStatus; }
    QString bannerText() const { return m_bannerText; }
    QString bannerDetails() const { return m_bannerDetails; }
    QString bannerTone() const { return m_bannerTone; }
    QVariantList queueItems() const;
    QString currentArtwork() const;

    QVariantList lyricLines() const;
    QString lyricsPlain() const { return m_lyrics.plainText; }
    bool lyricsSynced() const { return m_lyrics.isSynced(); }
    bool hasLyrics() const { return !m_lyrics.isEmpty(); }
    QString lyricsSource() const { return m_lyricsSource; }
    QString lyricsError() const { return m_lyricsError; }

    bool lookupBusy() const { return m_lookupBusy; }
    QString lookupMessage() const { return m_lookupMessage; }
    QVariantList lyricResults() const;
    QVariantList artworkResults() const;
    QString artworkPreview() const { return m_artworkPreview; }

    // Library
    Q_INVOKABLE void importUrls(const QList<QUrl> &urls);
    Q_INVOKABLE QVariantList albumTracks(const QString &albumId) const;
    Q_INVOKABLE QVariantMap albumInfo(const QString &albumId) const;
    Q_INVOKABLE QVariantMap albumPalette(const QString &albumId) const;
    Q_INVOKABLE QString backdropTint(const QString &albumId, bool dark) const;
    // Colors & Scene (AlbumAppearanceView): {backgroundHex, textHex, accentHex ("" = automatic),
    // sceneEnabled, sceneStrength, sceneVariation, automatic: {background, text, accent}}.
    Q_INVOKABLE QVariantMap albumAppearance(const QString &albumId) const;
    Q_INVOKABLE void setAlbumAppearance(const QString &albumId, const QVariantMap &appearance);
    // The panel colours and scene image for the album's saved appearance, or a draft of it.
    Q_INVOKABLE QVariantMap draftPalette(const QString &albumId, const QVariantMap &draft) const;
    Q_INVOKABLE QString sceneSource(const QString &albumId, const QVariantMap &draft = {}) const;
    Q_INVOKABLE void removeAlbums(const QStringList &albumIds);
    Q_INVOKABLE void removeTrack(const QString &trackId);
    Q_INVOKABLE void revealTrack(const QString &trackId);
    Q_INVOKABLE void replaceArtwork(const QString &albumId, const QUrl &file);
    Q_INVOKABLE void removeArtwork(const QString &albumId);
    // Choose Artwork from File › Back Cover / Disc Art, and Remove Back & Disc Art.
    Q_INVOKABLE void chooseExtraArtwork(const QString &albumId, const QString &kind, int disc, const QUrl &file);
    Q_INVOKABLE void removeExtraArtwork(const QString &albumId);
    Q_INVOKABLE void chooseBookletPages(const QString &albumId, const QList<QUrl> &files);
    // saveToFiles: -1 follows Settings › Editing, 0/1 overrides it for this edit.
    Q_INVOKABLE void updateAlbumInfo(const QString &albumId, const QString &title, const QString &artist, const QString &year, const QString &genre, int saveToFiles = -1);
    Q_INVOKABLE QVariantMap trackInfo(const QString &trackId) const;
    Q_INVOKABLE void updateTrackInfo(const QString &trackId, const QString &title, const QString &artist, const QString &trackNumber,
                                     const QString &discNumber, const QString &year, const QString &genre, int saveToFiles = -1);
    Q_INVOKABLE void dismissBanner();
    void announce(const QString &text) { showBanner(text, QString(), "success"); }

    // Playback
    Q_INVOKABLE void playAlbum(const QString &albumId, int startIndex = 0, bool shuffle = false);
    Q_INVOKABLE void toggleAlbum(const QString &albumId);
    Q_INVOKABLE void playAlbums(const QStringList &albumIds);
    Q_INVOKABLE void playNextAlbums(const QStringList &albumIds);
    Q_INVOKABLE void addAlbumsToQueue(const QStringList &albumIds);
    Q_INVOKABLE void playTrackNext(const QString &trackId);
    Q_INVOKABLE void addTrackToQueue(const QString &trackId);
    Q_INVOKABLE QStringList orderedSelection(const QStringList &albumIds) const;

    // Lyrics
    Q_INVOKABLE int lyricsActiveIndex(double position) const { return m_lyrics.activeIndex(position); }
    Q_INVOKABLE double lyricsSeekTime(int cue) const;
    Q_INVOKABLE void reloadLyrics();
    Q_INVOKABLE void importLyricsFile(const QUrl &file);
    Q_INVOKABLE void searchLyrics(const QString &title, const QString &artist);
    Q_INVOKABLE QString lyricPreview(int index) const;
    Q_INVOKABLE void useLyricResult(int index);
    Q_INVOKABLE QString currentTrackFolder() const;

    // Artwork lookup
    Q_INVOKABLE void searchArtwork(const QString &title, const QString &artist);
    Q_INVOKABLE void previewArtwork(int index);
    // Back covers, disc art and booklets online: every image for the chosen result.
    QVariantList artCandidates() const;
    Q_INVOKABLE void loadArtCandidates(int resultIndex);
    // Saves one candidate as what it is (front, back, disc N, booklet page, spine).
    Q_INVOKABLE void useArtCandidate(const QString &albumId, int candidate);
    // The usual picks at once: front (when asked), back and one image per disc.
    Q_INVOKABLE void useSuggestedArt(const QString &albumId, bool includeFront);
    // Every booklet page of the candidate's edition, in order.
    Q_INVOKABLE void useBooklet(const QString &albumId, int candidate);
    Q_INVOKABLE void useArtworkPreview(const QString &albumId);
    Q_INVOKABLE void clearLookup();

    Q_INVOKABLE static QString formatTime(double seconds);
    // Generic persisted values for QML (window geometry etc.).
    Q_INVOKABLE QVariant setting(const QString &key, const QVariant &fallback = {}) const { return m_settings.value(key, fallback); }
    Q_INVOKABLE void setSetting(const QString &key, const QVariant &value);

    // Vinyl and cassette (AnalogSettings): the media an album is shown and heard as.
    int mediaRevision() const { return m_mediaRevision; }
    Q_INVOKABLE QString mediaFor(const QString &albumId) const;          // "cd", "vinyl", "cassette"
    Q_INVOKABLE QString albumMediaOverride(const QString &albumId) const; // "" when it follows the toolbar
    Q_INVOKABLE void setAlbumMedia(const QString &albumId, const QString &media);
    // How far through the playing album playback is (0…1), for the cassette reels.
    Q_INVOKABLE double albumProgress() const;
    QString playingMedia() const { return m_player->hasTrack() ? mediaFor(m_player->currentAlbumIdString()) : QString(); }
    // The speed a record was cut at ("33", "45", "78"): a genre naming 78s or singles, a
    // short record at 45, else an LP.
    Q_INVOKABLE QString recordSpeed(const QString &albumId) const;
    // How fast playback runs now (the turntable against the record, the pitch fader).
    Q_INVOKABLE double transportRate() const;
    // Condition presets for "vinyl", "cassette" or "cd": [{id, label}], and the one the
    // sliders match ("" when custom).
    Q_INVOKABLE QVariantList analogPresets(const QString &kind) const;
    Q_INVOKABLE QString matchingAnalogPreset(const QString &kind) const;
    Q_INVOKABLE void applyAnalogPreset(const QString &kind, const QString &id);
    // 8-track: the program (1–4) playing, and the Program button (on to the next one).
    Q_INVOKABLE int currentProgram() const;
    Q_INVOKABLE void nextProgram();
    // MilkDrop (projectM): whether this build has it, its window, and the presets.
    Q_INVOKABLE bool milkDropAvailable() const;
    Q_INVOKABLE QString openMilkDrop();          // "" or why it couldn't open
    Q_INVOKABLE QStringList milkDropPresets() const;
    Q_INVOKABLE int addMilkDropPresets(const QList<QUrl> &files);
    Q_INVOKABLE void showMilkDropPresetsFolder();
    // Scratching: the hand lands on the playing record (or tape), turns it, lets go.
    Q_INVOKABLE void beginScratch(bool tape = false);
    Q_INVOKABLE void scratchTo(double offsetSeconds);
    Q_INVOKABLE void endScratch();

signals:
    void settingsChanged();
    void browsedChanged();
    void importChanged();
    void bannerChanged();
    void queueItemsChanged();
    void currentArtworkChanged();
    void lyricsChanged();
    void lookupChanged();
    void lyricsSaved();
    void mediaChanged();
    void artworkSaved();
    void demoChanged();

private:
    void showBanner(const QString &text, const QString &details, const QString &tone);
    // Runs file edits one at a time off the UI thread and reports in the banner.
    void runFileJob(std::function<QString()> job);
    void embedArtwork(const QUuid &albumID, const QByteArray &data);
    void applyAnalog();
    void loadAnalogSettings();
    void onPlayStateForMedia();
    void applyMediaOptions();
    void revealFolder(const QString &path);
    void syncImages();
    void loadLyricsForCurrent();
    QVector<QUuid> tracksForAlbums(const QStringList &albumIds) const;

    LibraryStore *m_library;
    PlaybackEngine *m_engine;
    Player *m_player;
    AlbumModel *m_albums;
    ArtworkImageProvider *m_images;
    MusicLookupClient m_lookup;
    QSettings m_settings;
    class QThreadPool *m_filePool = nullptr;
    LastFmScrobbler *m_lastfm = nullptr;
    int m_mediaRevision = 0;
    AnalogFX::Settings m_analogSettings;
    QObject *m_milkDrop = nullptr;
    bool m_wasPlaying = false, m_scratching = false;
    QString m_cdLoadedAlbum, m_lastSideAlbum, m_lastProgramAlbum, m_lastTrackForSeek;
    bool m_lastSideB = false;
    int m_lastProgram = 0;
    qint64 m_cdPausedAt = 0, m_programSeekUntil = 0;
    int m_sideFlips = 0, m_programChanges = 0, m_cdSpinUps = 0, m_cdTrayLoads = 0, m_cdSeeks = 0;
    double m_lastSidePosition = -1;
    bool m_generatingDemo = false;

    QString m_importStatus;
    QString m_bannerText, m_bannerDetails, m_bannerTone;
    int m_bannerSerial = 0;

    LyricsDocument m_lyrics;
    QString m_lyricsSource, m_lyricsError;
    QUuid m_lyricsTrack;

    bool m_lookupBusy = false;
    int m_lookupSerial = 0;
    QString m_lookupMessage;
    QVector<LyricMatch> m_lyricMatches;
    QUuid m_lyricSearchTrack;
    QVector<ArtworkMatch> m_artworkMatches;
    QVector<ArtCandidate> m_artCandidates;
    void applyCandidates(const QUuid &albumID, QVector<ArtCandidate> queue, int saved);
    QByteArray m_artworkData;
    QString m_artworkPreview;
};
