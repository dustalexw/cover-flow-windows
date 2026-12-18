#include "MilkDropWindow.h"
#include "audio/PlaybackEngine.h"
#include "audio/Player.h"
#include "core/Paths.h"

#include <QCollator>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QKeyEvent>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QScreen>
#include <QSettings>
#include <QSurfaceFormat>
#include <algorithm>

#include <projectM-4/projectM.h>

#ifdef COVERFLOW_PROJECTM_GLEW
bool coverflowInitGlew();
#endif

namespace {
projectm_handle pm(void *p) { return static_cast<projectm_handle>(p); }

void presetFailed(const char *, const char *message, void *context) {
    static_cast<MilkDropWindow *>(context)->setProperty("presetError", QString::fromUtf8(message ? message : "Unable to load preset."));
}

QSurfaceFormat coreFormat() {
    // projectM 4 draws with OpenGL 3.3 core.
    QSurfaceFormat f;
    f.setRenderableType(QSurfaceFormat::OpenGL);
    f.setVersion(3, 3);
    f.setProfile(QSurfaceFormat::CoreProfile);
    f.setSwapInterval(1);
    return f;
}
}

MilkDropWindow::MilkDropWindow(PlaybackEngine *engine, Player *player)
    : QOpenGLWindow(QOpenGLWindow::NoPartialUpdate), m_engine(engine), m_player(player) {
    setFormat(coreFormat());
    resize(960, 600);
    setMinimumSize(QSize(420, 280));
    m_presets = presetPaths();
    QSettings s;
    m_auto = s.value("visualizer/milkDropAuto", false).toBool();
    const QString last = s.value("visualizer/milkDropPreset").toString();
    m_index = std::max(0, int(m_presets.indexOf(last)));
    updateTitle();
    // Redraw in step with the display.
    connect(this, &QOpenGLWindow::frameSwapped, this, qOverload<>(&QOpenGLWindow::update));
}

MilkDropWindow::~MilkDropWindow() {
    if (m_projectM && context()) {
        makeCurrent();
        projectm_destroy(pm(m_projectM));
        doneCurrent();
    }
}

QString MilkDropWindow::userPresetDir() { return QDir(Paths::dataDir()).filePath("Presets"); }

QStringList MilkDropWindow::presetPaths() {
    QStringList out;
    for (const QString &dir : {QStringLiteral(":/presets"), userPresetDir()})
        for (const QFileInfo &f : QDir(dir).entryInfoList({"*.milk"}, QDir::Files)) out << f.filePath();
    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(out.begin(), out.end(), [&](const QString &a, const QString &b) {
        return collator.compare(QFileInfo(a).completeBaseName(), QFileInfo(b).completeBaseName()) < 0;
    });
    return out;
}

void MilkDropWindow::report(const QString &message) {
    if (message == m_error) return;
    m_error = message;
    updateTitle();
    emit errorChanged(message);
}

void MilkDropWindow::initializeGL() {
#ifdef COVERFLOW_PROJECTM_GLEW
    if (!coverflowInitGlew()) { report("Unable to load OpenGL on this display."); return; }
#endif
    m_projectM = projectm_create();
    if (!m_projectM) { report("Unable to start the visualizer on this display (it needs OpenGL 3.3)."); return; }
    projectm_set_preset_locked(pm(m_projectM), true);   // the app picks presets and timing
    projectm_set_soft_cut_duration(pm(m_projectM), 2.5);
    const int fps = screen() ? int(std::lround(screen()->refreshRate())) : 60;
    projectm_set_fps(pm(m_projectM), fps > 0 ? fps : 60);
    projectm_set_mesh_size(pm(m_projectM), 144, 108);
    projectm_set_preset_switch_failed_event_callback(pm(m_projectM), presetFailed, this);
    const qreal dpr = devicePixelRatio();
    projectm_set_window_size(pm(m_projectM), size_t(std::max(1.0, width() * dpr)), size_t(std::max(1.0, height() * dpr)));
}

void MilkDropWindow::resizeGL(int w, int h) {
    if (!m_projectM) return;
    const qreal dpr = devicePixelRatio();
    projectm_set_window_size(pm(m_projectM), size_t(std::max(1.0, w * dpr)), size_t(std::max(1.0, h * dpr)));
}

void MilkDropWindow::loadPending() {
    if (!m_projectM || m_presets.isEmpty() || m_loaded == m_index) return;
    QFile file(m_presets.value(m_index));
    if (!file.open(QIODevice::ReadOnly)) { report("Couldn’t read " + QFileInfo(file).fileName()); m_loaded = m_index; return; }
    const QByteArray data = file.readAll();
    setProperty("presetError", QString());
    projectm_load_preset_data(pm(m_projectM), data.constData(), m_loaded >= 0);
    m_loaded = m_index;
    m_lastSwitch = QDateTime::currentMSecsSinceEpoch();
    const QString failed = property("presetError").toString();
    report(failed.isEmpty() ? QString() : QFileInfo(file).completeBaseName() + ": " + failed);
    QSettings().setValue("visualizer/milkDropPreset", m_presets.value(m_index));
}

void MilkDropWindow::paintGL() {
    QOpenGLFunctions *gl = context()->functions();
    gl->glClearColor(0, 0, 0, 1);
    gl->glClear(GL_COLOR_BUFFER_BIT);
    if (!m_projectM) return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (m_auto && m_player->isPlaying() && now - m_lastSwitch > 25000 && m_presets.size() > 1) {
        m_index = (m_index + 1) % int(m_presets.size());
        updateTitle();
    }
    loadPending();
    // Feed what was heard since the last frame (silence while paused).
    const int frames = m_engine->tapSince(&m_cursor, m_audio);
    if (frames > 0) m_lastAudio = now;
    const unsigned max = projectm_pcm_get_max_samples();
    if (frames > 0 && m_player->isPlaying()) {
        const unsigned count = std::min<unsigned>(unsigned(frames), max);
        projectm_pcm_add_float(pm(m_projectM), m_audio.constData() + (frames - int(count)) * 2, count, PROJECTM_STEREO);
    } else if (now - m_lastAudio > 120) {
        static const QVector<float> silence(2048, 0.f);
        projectm_pcm_add_float(pm(m_projectM), silence.constData(), 1024, PROJECTM_STEREO);
    }
    gl->glBindFramebuffer(GL_FRAMEBUFFER, defaultFramebufferObject());
    projectm_opengl_render_frame(pm(m_projectM));
}

void MilkDropWindow::showPreset(int index) {
    if (m_presets.isEmpty()) return;
    m_index = ((index % int(m_presets.size())) + int(m_presets.size())) % int(m_presets.size());
    updateTitle();
    update();
}

void MilkDropWindow::step(int delta) { showPreset(m_index + delta); }

void MilkDropWindow::updateTitle() {
    QString name = m_presets.isEmpty() ? QStringLiteral("No presets") : QFileInfo(m_presets.value(m_index)).completeBaseName();
    QString title = "MilkDrop — " + name + (m_auto ? QStringLiteral(" (Auto)") : QString());
    if (!m_error.isEmpty()) title += " — " + m_error;
    setTitle(title);
}

void MilkDropWindow::keyPressEvent(QKeyEvent *e) {
    switch (e->key()) {
    case Qt::Key_Left: step(-1); break;
    case Qt::Key_Right: step(1); break;
    case Qt::Key_Space: m_player->togglePlayPause(); break;
    case Qt::Key_A:
        m_auto = !m_auto;
        m_lastSwitch = QDateTime::currentMSecsSinceEpoch();
        QSettings().setValue("visualizer/milkDropAuto", m_auto);
        updateTitle();
        break;
    case Qt::Key_F11: visibility() == QWindow::FullScreen ? showNormal() : showFullScreen(); break;
    case Qt::Key_Escape: if (visibility() == QWindow::FullScreen) showNormal(); else close(); break;
    default: QOpenGLWindow::keyPressEvent(e); return;
    }
    e->accept();
}

void MilkDropWindow::mouseDoubleClickEvent(QMouseEvent *) {
    visibility() == QWindow::FullScreen ? showNormal() : showFullScreen();
}
