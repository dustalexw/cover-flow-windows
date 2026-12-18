#pragma once
#include "audio/VisualizerSignal.h"
#include <QColor>
#include <QElapsedTimer>
#include <QQuickPaintedItem>
#include <QVector>
#include <random>

class PlaybackEngine;

// Native visualizer (the Mac app's Metal styles redrawn with QPainter): Pulse, Aurora,
// Spectrum, Nebula, Kaleidoscope, Liquid, Hyperspace and Galaxy. Every style reacts
// to beats, bass/mid/treble and loudness from VisualizerSignal.
class VisualizerItem : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(int style READ style WRITE setStyle NOTIFY styleChanged)
    Q_PROPERTY(bool running READ running WRITE setRunning NOTIFY runningChanged)
    Q_PROPERTY(double response READ response WRITE setResponse NOTIFY responseChanged)
    Q_PROPERTY(QColor tint READ tint WRITE setTint NOTIFY tintChanged)
    Q_PROPERTY(bool reduceMotion MEMBER m_reduceMotion NOTIFY reduceMotionChanged)
    Q_PROPERTY(QStringList styleNames READ styleNames CONSTANT)
public:
    explicit VisualizerItem(QQuickItem *parent = nullptr);
    static void setEngine(PlaybackEngine *engine) { s_engine = engine; }

    int style() const { return m_style; }
    void setStyle(int s);
    bool running() const { return m_running; }
    void setRunning(bool r);
    double response() const { return m_response; }
    void setResponse(double r) { m_response = r; emit responseChanged(); }
    QColor tint() const { return m_tint; }
    void setTint(const QColor &c) { m_tint = c; emit tintChanged(); }
    QStringList styleNames() const;

    void paint(QPainter *p) override;

signals:
    void styleChanged();
    void runningChanged();
    void responseChanged();
    void tintChanged();
    void reduceMotionChanged();

protected:
    void timerEvent(QTimerEvent *) override;

private:
    void tick();
    QColor hue(double h, double s = 0.85, double v = 1.0, double a = 1.0) const;
    void drawPulse(QPainter *p);
    void drawAurora(QPainter *p);
    void drawSpectrum(QPainter *p);
    void drawNebula(QPainter *p);
    void drawKaleidoscope(QPainter *p);
    void drawLiquid(QPainter *p);
    void drawHyperspace(QPainter *p);
    void drawGalaxy(QPainter *p);

    static inline PlaybackEngine *s_engine = nullptr;
    VisualizerSignal m_signal;
    QVector<float> m_buffer;
    qint64 m_cursor = 0;
    QElapsedTimer m_clock;
    qint64 m_last = 0;
    int m_timer = 0;
    int m_style = 0;
    bool m_running = true, m_reduceMotion = false;
    double m_response = 1.25;
    QColor m_tint = QColor(212, 166, 90);
    double m_time = 0, m_phase = 0, m_hueShift = 0;
    unsigned m_seenBeats = 0;
    std::array<float, VisualizerSignal::BandCount> m_peaks{};
    struct Star { float x, y, z, hue; };
    QVector<Star> m_stars;
    std::mt19937 m_rng{7};
};
