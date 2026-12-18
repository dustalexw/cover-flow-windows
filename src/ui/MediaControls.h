#pragma once
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <memory>

class Player;
class LibraryStore;
class QWindow;

// NowPlaying.swift (MPNowPlayingInfoCenter + MPRemoteCommandCenter) for Windows: the
// System Media Transport Controls. Windows shows the playing track, its cover and a
// timeline in the volume flyout and on the lock screen, and routes the keyboard's media
// keys (play/pause, next, previous, stop) here. Other platforms get a no-op.
class MediaControls : public QObject {
    Q_OBJECT
public:
    MediaControls(Player *player, LibraryStore *library, QObject *parent = nullptr);
    ~MediaControls() override;
    // Needs the main window's handle; call once it exists.
    void attach(QWindow *window);

private:
    void updateMetadata();
    void updateStatus();
    void updateTimeline();
    struct Backend;
    std::unique_ptr<Backend> d;
    Player *m_player;
    LibraryStore *m_library;
    QTimer m_timeline;
};
