#pragma once
#include <QObject>
#include <QUrl>
#include <QVariantList>
#include <QFutureWatcher>
#include <atomic>
#include <memory>
#include "core/Karaoke.h"

class Player;
class LibraryStore;
struct Track;

// KaraokeStore.swift + the karaoke half of PlayerEngine: imported MDX models, preparing
// a track once into stems, and choosing what plays (original, instrumental, vocals or a
// stem mix). Exposed to QML as `karaoke`.
class KaraokeController : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(QVariantList models READ models NOTIFY modelsChanged)
    Q_PROPERTY(QString modelId READ modelId WRITE setModelId NOTIFY modelsChanged)
    Q_PROPERTY(QString modelName READ modelName NOTIFY modelsChanged)
    Q_PROPERTY(bool ready READ ready NOTIFY stateChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString stage READ stage NOTIFY progressChanged)
    Q_PROPERTY(QString processingTitle READ processingTitle NOTIFY stateChanged)
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)
    Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY modeChanged)
    Q_PROPERTY(double vocalLevel READ vocalLevel WRITE setVocalLevel NOTIFY modeChanged)
    Q_PROPERTY(double instrumentalLevel READ instrumentalLevel WRITE setInstrumentalLevel NOTIFY modeChanged)
public:
    KaraokeController(LibraryStore *library, Player *player, QObject *parent = nullptr);
    ~KaraokeController() override;

    bool available() const { return Karaoke::onnxAvailable(); }
    QVariantList models() const;
    QString modelId() const { return m_modelId; }
    void setModelId(const QString &id);
    QString modelName() const;
    bool ready() const { return m_ready; }
    bool busy() const { return m_busy; }
    double progress() const { return m_progress; }
    QString stage() const { return m_stage; }
    QString processingTitle() const { return m_processingTitle; }
    QString error() const { return m_error; }
    // "original", "instrumental", "vocals" or "mix".
    QString mode() const { return m_mode; }
    void setMode(const QString &mode);
    double vocalLevel() const { return m_vocalLevel; }
    void setVocalLevel(double v);
    double instrumentalLevel() const { return m_instrumentalLevel; }
    void setInstrumentalLevel(double v);

    // Adds an ONNX model, with its UVR JSON settings (optional for known models).
    Q_INVOKABLE void addModel(const QUrl &model, const QUrl &settings = QUrl());
    Q_INVOKABLE void removeModel(const QString &id);
    Q_INVOKABLE void prepare();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void resetMix();
    Q_INVOKABLE bool exportStem(const QString &stem, const QUrl &destination);
    Q_INVOKABLE QString suggestedExportName(const QString &stem) const;
    Q_INVOKABLE void showModelsFolder();

    // Where prepared stems for `track` with the selected model live (may not exist yet).
    QString stemsFolder(const Track &track) const;

signals:
    void modelsChanged();
    void stateChanged();
    void progressChanged();
    void modeChanged();
    void message(const QString &text);

private:
    struct Model { QString id, name, file, digest; Karaoke::MdxParameters parameters; };
    const Model *selected() const;
    QString modelsDir() const;
    void loadModels();
    void saveModels() const;
    void refresh();
    const Track *currentTrack() const;
    void sync();
    void applyMix();
    void setError(const QString &e);

    LibraryStore *m_library;
    Player *m_player;
    QVector<Model> m_models;
    QString m_modelId;
    bool m_ready = false, m_busy = false;
    double m_progress = 0;
    QString m_stage, m_processingTitle, m_error;
    QString m_mode = "original";
    double m_vocalLevel = 1, m_instrumentalLevel = 1;
    bool m_playingStems = false;
    std::shared_ptr<std::atomic_bool> m_cancel;
    QFutureWatcher<QString> m_job;
};
