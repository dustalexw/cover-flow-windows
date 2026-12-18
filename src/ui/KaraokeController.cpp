#include "KaraokeController.h"
#include "audio/Decoder.h"
#include "audio/Player.h"
#include "core/LibraryStore.h"
#include "core/Paths.h"

#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSettings>
#include <QUuid>
#include <QtConcurrent>
#include <QPointer>
#include <QRegularExpression>

namespace {
QString fileDigest(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(&f);
    return QString::fromLatin1(hash.result().toHex());
}
}

KaraokeController::KaraokeController(LibraryStore *library, Player *player, QObject *parent)
    : QObject(parent), m_library(library), m_player(player) {
    loadModels();
    QSettings s;
    m_modelId = s.value("karaoke/model").toString();
    if (!selected() && !m_models.isEmpty()) m_modelId = m_models.first().id;
    m_vocalLevel = std::clamp(s.value("karaoke/vocalLevel", 1.0).toDouble(), 0.0, 1.0);
    m_instrumentalLevel = std::clamp(s.value("karaoke/instrumentalLevel", 1.0).toDouble(), 0.0, 1.0);

    // A track plays from its stems while a karaoke mode is on and it has been prepared.
    player->setPathResolver([this](const QUuid &id) -> QString {
        if (m_mode == "original") return {};
        const Track *t = m_library->track(id);
        if (!t) return {};
        const QString folder = stemsFolder(*t);
        return Decoder::isStemFolder(folder) ? folder : QString();
    });
    connect(player, &Player::currentChanged, this, [this] {
        refresh();
        // The player just resolved this track's path with the current mode.
        m_playingStems = m_ready && m_mode != "original";
    });
    connect(&m_job, &QFutureWatcher<QString>::finished, this, [this] {
        const QString result = m_job.result();
        m_busy = false;
        m_processingTitle.clear();
        m_error = (result == "Cancelled") ? QString() : result;
        refresh();
        sync();
        emit stateChanged();
    });
    applyMix();
    refresh();
}

KaraokeController::~KaraokeController() {
    if (m_cancel) *m_cancel = true;
    m_job.waitForFinished();
}

const Track *KaraokeController::currentTrack() const {
    const auto id = m_player->currentTrackID();
    return id ? m_library->track(*id) : nullptr;
}

// ---------- models ----------

QString KaraokeController::modelsDir() const { return Paths::ensure(Paths::karaokeDir() + "/Models"); }

void KaraokeController::loadModels() {
    m_models.clear();
    QFile f(modelsDir() + "/models.json");
    if (!f.open(QIODevice::ReadOnly)) return;
    for (const QJsonValue &v : QJsonDocument::fromJson(f.readAll()).array()) {
        const QJsonObject o = v.toObject();
        const auto p = Karaoke::MdxParameters::fromJson(o.value("parameters").toObject());
        if (!p || !p->valid()) continue;
        Model m{o.value("id").toString(), o.value("name").toString(), o.value("file").toString(), o.value("digest").toString(), *p};
        if (QFile::exists(modelsDir() + "/" + m.id + "/" + m.file)) m_models.push_back(m);
    }
}

void KaraokeController::saveModels() const {
    QJsonArray array;
    for (const Model &m : m_models)
        array.append(QJsonObject{{"id", m.id}, {"name", m.name}, {"file", m.file}, {"digest", m.digest},
                                 {"parameters", m.parameters.toJson()}});
    QSaveFile f(modelsDir() + "/models.json");
    if (f.open(QIODevice::WriteOnly)) { f.write(QJsonDocument(array).toJson()); f.commit(); }
}

const KaraokeController::Model *KaraokeController::selected() const {
    for (const Model &m : m_models) if (m.id == m_modelId) return &m;
    return nullptr;
}

QVariantList KaraokeController::models() const {
    QVariantList list;
    for (const Model &m : m_models)
        list.append(QVariantMap{{"id", m.id}, {"name", m.name},
                                {"detail", QStringLiteral("UVR MDX · %1 primary · FFT %2").arg(m.parameters.primaryStem).arg(m.parameters.fft)}});
    return list;
}

QString KaraokeController::modelName() const { const Model *m = selected(); return m ? m->name : QString(); }

void KaraokeController::setModelId(const QString &id) {
    if (id == m_modelId || m_busy) return;
    m_modelId = id;
    QSettings().setValue("karaoke/model", id);
    emit modelsChanged();
    // Stems belong to a model: start the new one from the original recording.
    setMode("original");
    refresh();
    sync();
}

void KaraokeController::addModel(const QUrl &modelUrl, const QUrl &settingsUrl) {
    const QString source = modelUrl.toLocalFile();
    if (!source.endsWith(".onnx", Qt::CaseInsensitive)) {
        setError("Choose a UVR MDX-Net model in ONNX format (.onnx).");
        return;
    }
    QByteArray settings;
    if (settingsUrl.isValid() && !settingsUrl.isEmpty()) {
        QFile f(settingsUrl.toLocalFile());
        if (!f.open(QIODevice::ReadOnly)) { setError("Couldn’t read " + QFileInfo(f).fileName() + "."); return; }
        settings = f.read(2 * 1024 * 1024 + 1);
    }
    QString error;
    const auto parameters = Karaoke::parametersFor(source, settings, &error);
    if (!parameters) { setError(error); return; }
    if (Karaoke::onnxAvailable() && !Karaoke::onnxRunner(source, *parameters, &error)) { setError(error); return; }
    const QString digest = fileDigest(source);
    for (const Model &m : m_models)
        if (m.digest == digest && m.parameters == *parameters) { setModelId(m.id); setError({}); return; }
    Model m{QUuid::createUuid().toString(QUuid::WithoutBraces), QFileInfo(source).completeBaseName(),
            QFileInfo(source).fileName(), digest, *parameters};
    const QString folder = Paths::ensure(modelsDir() + "/" + m.id);
    if (!QFile::copy(source, folder + "/" + m.file)) {
        QDir(folder).removeRecursively();
        setError("Couldn’t copy the model into Cover Flow’s data folder.");
        return;
    }
    m_models.push_back(m);
    saveModels();
    setError({});
    emit modelsChanged();
    setModelId(m.id);
    emit message("Added karaoke model " + m.name);
}

void KaraokeController::removeModel(const QString &id) {
    if (m_busy) return;
    for (int i = 0; i < m_models.size(); ++i) {
        if (m_models[i].id != id) continue;
        QDir(modelsDir() + "/" + id).removeRecursively();
        m_models.removeAt(i);
        saveModels();
        if (m_modelId == id) {
            m_modelId = m_models.isEmpty() ? QString() : m_models.first().id;
            QSettings().setValue("karaoke/model", m_modelId);
            setMode("original");
        }
        emit modelsChanged();
        refresh();
        sync();
        return;
    }
}

void KaraokeController::showModelsFolder() { QDesktopServices::openUrl(QUrl::fromLocalFile(modelsDir())); }

// ---------- stems ----------

QString KaraokeController::stemsFolder(const Track &track) const {
    const Model *m = selected();
    if (!m) return {};
    const QFileInfo info(track.path);
    QCryptographicHash h(QCryptographicHash::Sha1);
    h.addData(track.path.toUtf8());
    h.addData(QByteArray::number(info.size()));
    h.addData(QByteArray::number(info.lastModified().toMSecsSinceEpoch()));
    h.addData(m->digest.toLatin1());
    h.addData(QJsonDocument(m->parameters.toJson()).toJson(QJsonDocument::Compact));
    return Paths::karaokeDir() + "/Stems/" + QString::fromLatin1(h.result().toHex().left(24));
}

void KaraokeController::refresh() {
    const Track *t = currentTrack();
    const bool ready = t && Decoder::isStemFolder(stemsFolder(*t));
    if (ready != m_ready) { m_ready = ready; emit stateChanged(); }
}

void KaraokeController::prepare() {
    const Track *t = currentTrack();
    const Model *m = selected();
    if (m_busy || !t || !m) return;
    if (!available()) { QString e; Karaoke::onnxRunner({}, {}, &e); setError(e); return; }
    const QString folder = stemsFolder(*t);
    const QString partial = folder + ".partial";
    const QString source = t->path;
    const QString modelPath = modelsDir() + "/" + m->id + "/" + m->file;
    const Karaoke::MdxParameters parameters = m->parameters;
    m_cancel = std::make_shared<std::atomic_bool>(false);
    auto cancel = m_cancel;
    m_busy = true;
    m_error.clear();
    m_processingTitle = t->title;
    m_progress = 0;
    m_stage = "Loading model";
    emit stateChanged();
    emit progressChanged();
    QPointer<KaraokeController> self(this);
    m_job.setFuture(QtConcurrent::run([=]() -> QString {
        QString error;
        const Karaoke::Runner runner = Karaoke::onnxRunner(modelPath, parameters, &error);
        if (!runner) return error;
        Karaoke::Progress progress;
        progress.cancelled = cancel.get();
        progress.notify = [self](const QString &stage, double fraction) {
            QMetaObject::invokeMethod(self, [self, stage, fraction] {
                if (!self) return;
                self->m_stage = stage;
                self->m_progress = fraction;
                emit self->progressChanged();
            }, Qt::QueuedConnection);
        };
        QDir(partial).removeRecursively();
        if (!Karaoke::separate(source, partial, parameters, runner, progress, &error)) {
            QDir(partial).removeRecursively();
            return error;
        }
        QDir(folder).removeRecursively();
        if (!QDir().rename(partial, folder)) return "Couldn’t save the prepared audio.";
        return {};
    }));
}

void KaraokeController::cancel() { if (m_cancel) *m_cancel = true; }

// ---------- playback ----------

void KaraokeController::applyMix() {
    if (m_mode == "instrumental") Karaoke::Mix::set(1, 0);
    else if (m_mode == "vocals") Karaoke::Mix::set(0, 1);
    else Karaoke::Mix::set(float(m_instrumentalLevel), float(m_vocalLevel));
}

void KaraokeController::setMode(const QString &mode) {
    static const QStringList modes{"original", "instrumental", "vocals", "mix"};
    if (!modes.contains(mode) || mode == m_mode) return;
    m_mode = mode;
    applyMix();
    emit modeChanged();
    refresh();
    sync();
}

void KaraokeController::sync() {
    // Switching between the recording and its stems reopens the track where it is.
    const bool wanted = m_ready && m_mode != "original";
    if (wanted == m_playingStems) return;
    m_playingStems = wanted;
    m_player->reloadCurrent();
}

void KaraokeController::setVocalLevel(double v) {
    m_vocalLevel = std::clamp(v, 0.0, 1.0);
    QSettings().setValue("karaoke/vocalLevel", m_vocalLevel);
    if (m_mode != "mix") setMode("mix");
    applyMix();
    emit modeChanged();
}

void KaraokeController::setInstrumentalLevel(double v) {
    m_instrumentalLevel = std::clamp(v, 0.0, 1.0);
    QSettings().setValue("karaoke/instrumentalLevel", m_instrumentalLevel);
    if (m_mode != "mix") setMode("mix");
    applyMix();
    emit modeChanged();
}

void KaraokeController::resetMix() {
    m_vocalLevel = m_instrumentalLevel = 1;
    QSettings().setValue("karaoke/vocalLevel", 1.0);
    QSettings().setValue("karaoke/instrumentalLevel", 1.0);
    applyMix();
    emit modeChanged();
}

QString KaraokeController::suggestedExportName(const QString &stem) const {
    const Track *t = currentTrack();
    QString title = t ? t->title : QStringLiteral("Track");
    title.replace(QRegularExpression(R"([\\/:*?"<>|])"), "-");
    return title + (stem == "vocals" ? " (Vocals).wav" : " (Instrumental).wav");
}

bool KaraokeController::exportStem(const QString &stem, const QUrl &destination) {
    const Track *t = currentTrack();
    if (!t || !m_ready) return false;
    const QString from = stemsFolder(*t) + (stem == "vocals" ? "/vocals.wav" : "/instrumental.wav");
    const QString to = destination.toLocalFile();
    QFile::remove(to);
    if (!QFile::copy(from, to)) { setError("Couldn’t export to " + to + "."); return false; }
    emit message("Exported " + QFileInfo(to).fileName());
    return true;
}

void KaraokeController::setError(const QString &e) {
    if (e == m_error) return;
    m_error = e;
    emit stateChanged();
}
