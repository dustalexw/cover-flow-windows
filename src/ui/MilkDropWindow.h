#pragma once
#include <QOpenGLWindow>
#include <QStringList>
#include <QVector>

class PlaybackEngine;
class Player;

// MilkDropSurface.swift: projectM (MilkDrop presets) in its own OpenGL window, fed with
// what the player is playing. ← / → change preset, A toggles Auto (a new preset every
// 25 s), Space plays/pauses, F11 or a double-click goes full screen, Esc leaves full
// screen or closes. Bundled presets plus any added to the app's Presets folder.
class MilkDropWindow : public QOpenGLWindow {
    Q_OBJECT
public:
    MilkDropWindow(PlaybackEngine *engine, Player *player);
    ~MilkDropWindow() override;
    // Every preset: bundled (":/presets/…") and the user's own, sorted by name.
    static QStringList presetPaths();
    static QString userPresetDir();
    void showPreset(int index);
    void step(int delta);
    QString error() const { return m_error; }

signals:
    void errorChanged(const QString &message);

protected:
    void initializeGL() override;
    void resizeGL(int w, int h) override;
    void paintGL() override;
    void keyPressEvent(QKeyEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;

private:
    void updateTitle();
    void loadPending();
    void report(const QString &message);

    PlaybackEngine *m_engine;
    Player *m_player;
    void *m_projectM = nullptr;
    QStringList m_presets;
    int m_index = 0;
    int m_loaded = -1;
    bool m_auto = false;
    qint64 m_cursor = 0;
    qint64 m_lastAudio = 0, m_lastSwitch = 0;
    QVector<float> m_audio;
    QString m_error;
};
