#include "MediaControls.h"
#include "audio/Player.h"
#include "core/Artwork.h"
#include "core/LibraryStore.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QImage>
#include <QWindow>

#ifdef Q_OS_WIN
#include <windows.h>
#include <systemmediatransportcontrolsinterop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.Storage.Streams.h>
#include <chrono>
#include <thread>

namespace wm = winrt::Windows::Media;
namespace ws = winrt::Windows::Storage::Streams;

struct MediaControls::Backend {
    wm::SystemMediaTransportControls smtc{nullptr};
    winrt::event_token buttonToken{}, seekToken{};
    quint64 thumbnailSerial = 0;
};

static winrt::hstring hs(const QString &s) { return winrt::hstring(reinterpret_cast<const wchar_t *>(s.utf16()), uint32_t(s.size())); }
static winrt::Windows::Foundation::TimeSpan span(double seconds) {
    return std::chrono::duration_cast<winrt::Windows::Foundation::TimeSpan>(std::chrono::duration<double>(std::max(0.0, seconds)));
}
#else
struct MediaControls::Backend {};
#endif

MediaControls::MediaControls(Player *player, LibraryStore *library, QObject *parent)
    : QObject(parent), d(std::make_unique<Backend>()), m_player(player), m_library(library) {
    // Windows draws its own progress between updates; a refresh every few seconds and
    // on seeks keeps it honest.
    m_timeline.setInterval(5000);
    connect(&m_timeline, &QTimer::timeout, this, &MediaControls::updateTimeline);
}

MediaControls::~MediaControls() {
#ifdef Q_OS_WIN
    if (d->smtc) {
        try {
            d->smtc.ButtonPressed(d->buttonToken);
            d->smtc.PlaybackPositionChangeRequested(d->seekToken);
            d->smtc.IsEnabled(false);
        } catch (...) {}
    }
#endif
}

void MediaControls::attach(QWindow *window) {
#ifdef Q_OS_WIN
    if (!window || d->smtc) return;
    try {
        auto interop = winrt::get_activation_factory<wm::SystemMediaTransportControls, ISystemMediaTransportControlsInterop>();
        wm::SystemMediaTransportControls smtc{nullptr};
        winrt::check_hresult(interop->GetForWindow(reinterpret_cast<HWND>(window->winId()),
                                                   winrt::guid_of<wm::SystemMediaTransportControls>(),
                                                   winrt::put_abi(smtc)));
        d->smtc = smtc;
        smtc.IsPlayEnabled(true);
        smtc.IsPauseEnabled(true);
        smtc.IsStopEnabled(true);
        smtc.IsNextEnabled(true);
        smtc.IsPreviousEnabled(true);
        // Events arrive on a system thread; hand them to the player's thread.
        QPointer<Player> player = m_player;
        d->buttonToken = smtc.ButtonPressed([player](const wm::SystemMediaTransportControls &,
                                                     const wm::SystemMediaTransportControlsButtonPressedEventArgs &args) {
            const auto button = args.Button();
            QMetaObject::invokeMethod(player, [player, button] {
                if (!player) return;
                switch (button) {
                case wm::SystemMediaTransportControlsButton::Play: player->play(); break;
                case wm::SystemMediaTransportControlsButton::Pause: player->pause(); break;
                case wm::SystemMediaTransportControlsButton::Stop: player->stop(); break;
                case wm::SystemMediaTransportControlsButton::Next: player->next(); break;
                case wm::SystemMediaTransportControlsButton::Previous: player->previous(); break;
                default: break;
                }
            }, Qt::QueuedConnection);
        });
        d->seekToken = smtc.PlaybackPositionChangeRequested([player](const wm::SystemMediaTransportControls &,
                                                                    const wm::PlaybackPositionChangeRequestedEventArgs &args) {
            const double seconds = std::chrono::duration<double>(args.RequestedPlaybackPosition()).count();
            QMetaObject::invokeMethod(player, [player, seconds] { if (player) player->seek(seconds); }, Qt::QueuedConnection);
        });
    } catch (const winrt::hresult_error &) {
        d->smtc = nullptr;
        return;
    }
    connect(m_player, &Player::currentChanged, this, &MediaControls::updateMetadata);
    connect(m_player, &Player::stateChanged, this, &MediaControls::updateStatus);
    connect(m_player, &Player::seeked, this, &MediaControls::updateTimeline);
    connect(m_library, &LibraryStore::changed, this, &MediaControls::updateMetadata);
    updateMetadata();
    updateStatus();
#else
    Q_UNUSED(window);
#endif
}

void MediaControls::updateStatus() {
#ifdef Q_OS_WIN
    if (!d->smtc) return;
    try {
        d->smtc.IsEnabled(m_player->hasTrack());
        d->smtc.PlaybackStatus(!m_player->hasTrack() ? wm::MediaPlaybackStatus::Stopped
                               : m_player->isPlaying() ? wm::MediaPlaybackStatus::Playing
                                                       : wm::MediaPlaybackStatus::Paused);
    } catch (...) {}
    if (m_player->isPlaying()) m_timeline.start(); else m_timeline.stop();
    updateTimeline();
#endif
}

void MediaControls::updateTimeline() {
#ifdef Q_OS_WIN
    if (!d->smtc || !m_player->hasTrack()) return;
    try {
        wm::SystemMediaTransportControlsTimelineProperties timeline;
        const double duration = m_player->duration();
        timeline.StartTime(span(0));
        timeline.MinSeekTime(span(0));
        timeline.EndTime(span(duration));
        timeline.MaxSeekTime(span(duration));
        timeline.Position(span(std::min(m_player->position(), duration)));
        d->smtc.UpdateTimelineProperties(timeline);
    } catch (...) {}
#endif
}

void MediaControls::updateMetadata() {
#ifdef Q_OS_WIN
    if (!d->smtc) return;
    QByteArray jpeg;
    if (m_player->hasTrack()) {
        if (const Album *album = m_library->album(QUuid::fromString(m_player->currentAlbumIdString())); album && album->artworkFile) {
            const QImage cover = ArtworkStore::decode(*album->artworkFile, 600);
            QBuffer buffer(&jpeg);
            if (!cover.isNull() && buffer.open(QIODevice::WriteOnly)) cover.save(&buffer, "JPEG", 90);
        }
    }
    try {
        auto updater = d->smtc.DisplayUpdater();
        updater.ClearAll();
        if (m_player->hasTrack()) {
            updater.Type(wm::MediaPlaybackType::Music);
            auto music = updater.MusicProperties();
            music.Title(hs(m_player->title()));
            music.Artist(hs(m_player->artist()));
            music.AlbumTitle(hs(m_player->albumTitle()));
        }
        updater.Update();
    } catch (...) {}
    updateStatus();
    if (jpeg.isEmpty()) return;
    // Writing the stream waits on async calls, which isn't allowed on the UI thread.
    const quint64 serial = ++d->thumbnailSerial;
    auto smtc = d->smtc;
    Backend *backend = d.get();
    QPointer<MediaControls> self = this;
    std::thread([smtc, jpeg, serial, backend, self] {
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
            ws::InMemoryRandomAccessStream stream;
            ws::DataWriter writer(stream);
            writer.WriteBytes(winrt::array_view<const uint8_t>(reinterpret_cast<const uint8_t *>(jpeg.constData()),
                                                              reinterpret_cast<const uint8_t *>(jpeg.constData()) + jpeg.size()));
            writer.StoreAsync().get();
            writer.DetachStream();
            stream.Seek(0);
            // Only the newest track's cover; the controls object may have gone with the app.
            QMetaObject::invokeMethod(qApp, [smtc, stream, serial, backend, self] {
                if (!self || backend->thumbnailSerial != serial) return;
                try {
                    auto updater = smtc.DisplayUpdater();
                    updater.Thumbnail(ws::RandomAccessStreamReference::CreateFromStream(stream));
                    updater.Update();
                } catch (...) {}
            }, Qt::QueuedConnection);
        } catch (...) {}
    }).detach();
#endif
}
