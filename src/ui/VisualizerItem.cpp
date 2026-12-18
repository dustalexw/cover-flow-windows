#include "VisualizerItem.h"
#include "audio/PlaybackEngine.h"

#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QLinearGradient>
#include <QTimerEvent>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace { constexpr double Pi = std::numbers::pi; }

VisualizerItem::VisualizerItem(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setRenderTarget(QQuickPaintedItem::FramebufferObject);
    setAntialiasing(true);
    setOpaquePainting(true);
    m_clock.start();
    m_timer = startTimer(16, Qt::PreciseTimer);
    std::uniform_real_distribution<float> u(-1, 1), z(0.05f, 1), h(0, 1);
    for (int i = 0; i < 420; ++i) m_stars.append({u(m_rng), u(m_rng), z(m_rng), h(m_rng)});
}

QStringList VisualizerItem::styleNames() const {
    return {"Pulse", "Aurora", "Spectrum", "Nebula", "Kaleidoscope", "Liquid", "Hyperspace", "Galaxy"};
}

void VisualizerItem::setStyle(int s) {
    s = (s % 8 + 8) % 8;
    if (s == m_style) return;
    m_style = s;
    emit styleChanged();
    update();
}

void VisualizerItem::setRunning(bool r) {
    if (r == m_running) return;
    m_running = r;
    if (r && !m_timer) m_timer = startTimer(16, Qt::PreciseTimer);
    if (!r && m_timer) { killTimer(m_timer); m_timer = 0; }
    emit runningChanged();
}

void VisualizerItem::timerEvent(QTimerEvent *) { tick(); }

void VisualizerItem::tick() {
    const qint64 now = m_clock.elapsed();
    const double dt = std::clamp((now - m_last) / 1000.0, 1.0 / 240, 0.1);
    m_last = now;
    const bool playing = s_engine && s_engine->isPlaying();
    int frames = 0;
    if (s_engine) frames = s_engine->tapSince(&m_cursor, m_buffer);
    m_signal.update(m_buffer.constData(), frames, dt, playing, s_engine ? s_engine->sampleRate() : 48000, float(m_response));
    // Motion runs faster in loud, busy passages and slows in quiet ones.
    const double motion = m_reduceMotion ? 0.25 : 1.0;
    m_time += dt * (0.35 + 1.4 * m_signal.level + 0.8 * m_signal.flux) * motion;
    m_phase += dt * motion;
    if (m_signal.beatCount != m_seenBeats) { m_seenBeats = m_signal.beatCount; m_hueShift += 0.07; }
    for (int i = 0; i < VisualizerSignal::BandCount; ++i)
        m_peaks[i] = std::max(m_signal.bands[i], m_peaks[i] - float(dt * 0.6));
    update();
}

QColor VisualizerItem::hue(double h, double s, double v, double a) const {
    double base = m_tint.hsvHueF();
    if (base < 0) base = 0.1;
    double x = std::fmod(base + h + m_hueShift, 1.0);
    if (x < 0) x += 1;
    return QColor::fromHsvF(float(x), float(std::clamp(s, 0.0, 1.0)), float(std::clamp(v, 0.0, 1.0)), float(std::clamp(a, 0.0, 1.0)));
}

void VisualizerItem::paint(QPainter *p) {
    p->fillRect(boundingRect(), QColor(4, 5, 10));
    p->setRenderHint(QPainter::Antialiasing);
    switch (m_style) {
    case 0: drawPulse(p); break;
    case 1: drawAurora(p); break;
    case 2: drawSpectrum(p); break;
    case 3: drawNebula(p); break;
    case 4: drawKaleidoscope(p); break;
    case 5: drawLiquid(p); break;
    case 6: drawHyperspace(p); break;
    default: drawGalaxy(p); break;
    }
    // Beat flash.
    if (m_signal.beat > 0.05f && !m_reduceMotion) p->fillRect(boundingRect(), hue(0.0, 0.3, 1, m_signal.beat * 0.06));
}

void VisualizerItem::drawPulse(QPainter *p) {
    const QPointF c(width() / 2, height() / 2);
    const double r0 = std::min(width(), height()) * 0.22;
    const auto &s = m_signal;
    // Shockwave rings.
    for (int i = 0; i < 6; ++i) {
        const double t = std::fmod(m_time * 0.6 + i / 6.0, 1.0);
        QPen pen(hue(i * 0.05, 0.7, 1, (1 - t) * (0.25 + 0.6 * s.bass)));
        pen.setWidthF(2 + 6 * s.beat * (1 - t));
        p->setPen(pen);
        p->setBrush(Qt::NoBrush);
        const double r = r0 * (0.8 + t * 2.4);
        p->drawEllipse(c, r, r);
    }
    // Glowing core.
    QRadialGradient g(c, r0 * (1 + s.bass));
    g.setColorAt(0, hue(0.02, 0.5, 1, 0.75));
    g.setColorAt(0.6, hue(0.1, 0.8, 0.7, 0.25));
    g.setColorAt(1, Qt::transparent);
    p->setPen(Qt::NoPen);
    p->setBrush(g);
    p->drawEllipse(c, r0 * (1.6 + s.bass), r0 * (1.6 + s.bass));
    // Waveform around the circle.
    QPainterPath path;
    for (int i = 0; i <= VisualizerSignal::WaveCount; ++i) {
        const int k = i % VisualizerSignal::WaveCount;
        const double a = 2 * Pi * i / VisualizerSignal::WaveCount + m_phase * 0.2;
        const double r = r0 * (1 + 0.45 * s.wave[k]) * (1 + 0.15 * s.beat);
        const QPointF pt(c.x() + r * std::cos(a), c.y() + r * std::sin(a));
        i == 0 ? path.moveTo(pt) : path.lineTo(pt);
    }
    QPen pen(hue(0.15, 0.4, 1, 0.95));
    pen.setWidthF(2.2);
    p->setPen(pen);
    p->setBrush(Qt::NoBrush);
    p->drawPath(path);
}

void VisualizerItem::drawAurora(QPainter *p) {
    const double w = width(), h = height();
    const auto &s = m_signal;
    // Stars.
    p->setPen(Qt::NoPen);
    for (int i = 0; i < 120; ++i) {
        const Star &st = m_stars[i];
        p->setBrush(QColor(255, 255, 255, int(60 + 120 * st.z * (0.5 + 0.5 * std::sin(m_phase * 2 + i)))));
        p->drawEllipse(QPointF((st.x + 1) / 2 * w, (st.y + 1) / 2 * h * 0.6), 0.9, 0.9);
    }
    const double horizon = h * 0.72;
    p->setCompositionMode(QPainter::CompositionMode_Plus);
    for (int layer = 0; layer < 4; ++layer) {
        QPainterPath curtain;
        const int steps = 90;
        QVector<QPointF> top;
        for (int i = 0; i <= steps; ++i) {
            const double x = w * i / steps;
            const double fb = double(i) / steps * 48 + layer * 3;
            const int b0 = std::clamp(int(fb), 0, 62);
            const double level = s.bands[b0] + (s.bands[b0 + 1] - s.bands[b0]) * (fb - b0);
            const double wave = std::sin(x / w * 6 + m_time * (0.8 + layer * 0.3) + layer)
                              + 0.5 * std::sin(x / w * 13 - m_time * 1.3 + layer * 2);
            const double y = h * (0.18 + layer * 0.07) + wave * h * 0.05 - level * h * 0.22;
            top.append({x, y});
        }
        curtain.moveTo(top[0]);
        for (const QPointF &pt : top) curtain.lineTo(pt);
        curtain.lineTo(w, horizon); curtain.lineTo(0, horizon); curtain.closeSubpath();
        QLinearGradient g(0, h * 0.05, 0, horizon);
        g.setColorAt(0, hue(0.35 + layer * 0.08, 0.8, 1, 0.0));
        g.setColorAt(0.18, hue(0.35 + layer * 0.08, 0.75, 1, 0.10 + 0.16 * s.mid));
        g.setColorAt(0.45, hue(0.42 + layer * 0.08, 0.85, 0.8, 0.04));
        g.setColorAt(1, hue(0.45 + layer * 0.08, 0.9, 0.6, 0.0));
        p->setBrush(g);
        p->drawPath(curtain);
        // Rays.
        QPen ray(hue(0.4 + layer * 0.08, 0.5, 1, 0.08 + 0.2 * s.treble));
        ray.setWidthF(1.2);
        p->setPen(ray);
        for (int i = 0; i < steps; i += 3) p->drawLine(top[i], QPointF(top[i].x(), top[i].y() + h * 0.18 * (0.5 + s.bands[(i * 2) % 64])));
        p->setPen(Qt::NoPen);
    }
    p->setCompositionMode(QPainter::CompositionMode_SourceOver);
    // Still water reflecting the sky.
    QLinearGradient water(0, horizon, 0, h);
    water.setColorAt(0, QColor(10, 20, 30, 200));
    water.setColorAt(1, QColor(2, 3, 6, 255));
    p->fillRect(QRectF(0, horizon, w, h - horizon), water);
    QPen line(hue(0.4, 0.6, 1, 0.25 + 0.3 * s.level));
    p->setPen(line);
    for (int i = 0; i < 14; ++i) {
        const double y = horizon + 6 + i * (h - horizon) / 14;
        const double len = w * (0.1 + 0.4 * s.bands[(i * 4) % 64]);
        const double x = w / 2 + std::sin(m_time + i) * w * 0.2;
        p->drawLine(QPointF(x - len / 2, y), QPointF(x + len / 2, y));
    }
}

void VisualizerItem::drawSpectrum(QPainter *p) {
    const double w = width(), h = height();
    const int n = VisualizerSignal::BandCount;
    const double gap = 3, barW = (w * 0.86 - gap * (n - 1)) / n;
    const double x0 = w * 0.07, base = h * 0.68;
    for (int i = 0; i < n; ++i) {
        const double v = m_signal.bands[i];
        const double bh = std::max(2.0, v * h * 0.55);
        const QRectF bar(x0 + i * (barW + gap), base - bh, barW, bh);
        QLinearGradient g(bar.topLeft(), bar.bottomLeft());
        g.setColorAt(0, hue(double(i) / n * 0.5, 0.65, 1));
        g.setColorAt(1, hue(double(i) / n * 0.5 + 0.1, 0.9, 0.55));
        p->fillRect(bar, g);
        // Peak caps.
        p->fillRect(QRectF(bar.x(), base - m_peaks[i] * h * 0.55 - 5, barW, 2.5), hue(double(i) / n * 0.5, 0.25, 1, 0.9));
        // Reflection.
        QLinearGradient r(0, base + 2, 0, base + 2 + bh * 0.45);
        r.setColorAt(0, hue(double(i) / n * 0.5, 0.8, 0.8, 0.35));
        r.setColorAt(1, Qt::transparent);
        p->fillRect(QRectF(bar.x(), base + 2, barW, bh * 0.45), r);
    }
    // Waveform across the top.
    QPainterPath wave;
    for (int i = 0; i < VisualizerSignal::WaveCount; ++i) {
        const QPointF pt(w * i / (VisualizerSignal::WaveCount - 1), h * 0.14 + m_signal.wave[i] * h * 0.08);
        i == 0 ? wave.moveTo(pt) : wave.lineTo(pt);
    }
    QPen pen(hue(0.2, 0.3, 1, 0.6));
    pen.setWidthF(1.5);
    p->setPen(pen);
    p->drawPath(wave);
}

void VisualizerItem::drawNebula(QPainter *p) {
    const double w = width(), h = height();
    p->setCompositionMode(QPainter::CompositionMode_Plus);
    p->setPen(Qt::NoPen);
    for (int i = 0; i < 18; ++i) {
        const double a = m_time * (0.1 + 0.02 * i) + i * 1.7;
        const double cx = w / 2 + std::cos(a) * w * (0.18 + 0.02 * (i % 5));
        const double cy = h / 2 + std::sin(a * 1.3) * h * (0.16 + 0.02 * (i % 4));
        const double r = std::min(w, h) * (0.18 + 0.25 * m_signal.bands[(i * 7) % 64]) * (1 + 0.3 * m_signal.beat);
        QRadialGradient g(QPointF(cx, cy), r);
        g.setColorAt(0, hue(i * 0.045, 0.75, 1, 0.22));
        g.setColorAt(1, Qt::transparent);
        p->setBrush(g);
        p->drawEllipse(QPointF(cx, cy), r, r);
    }
    for (int i = 0; i < 260; ++i) {
        const Star &st = m_stars[i];
        const double a = m_time * 0.05 * st.z + st.hue * 6.28;
        const double x = w / 2 + (st.x * std::cos(a) - st.y * std::sin(a)) * w * 0.5;
        const double y = h / 2 + (st.x * std::sin(a) + st.y * std::cos(a)) * h * 0.5;
        p->setBrush(hue(st.hue * 0.3, 0.3, 1, 0.3 + 0.6 * m_signal.treble * st.z));
        p->drawEllipse(QPointF(x, y), 1.2 * st.z + 0.4, 1.2 * st.z + 0.4);
    }
    p->setCompositionMode(QPainter::CompositionMode_SourceOver);
}

void VisualizerItem::drawKaleidoscope(QPainter *p) {
    const double w = width(), h = height();
    const QPointF c(w / 2, h / 2);
    const double R = std::hypot(w, h) * 0.5;
    const int segments = 12;
    p->save();
    p->translate(c);
    p->rotate(m_time * 8);
    p->setCompositionMode(QPainter::CompositionMode_Plus);
    for (int seg = 0; seg < segments; ++seg) {
        p->save();
        p->rotate(360.0 * seg / segments);
        if (seg % 2) p->scale(1, -1);
        QPainterPath wedge;
        wedge.moveTo(0, 0);
        wedge.arcTo(QRectF(-R, -R, 2 * R, 2 * R), 0, 360.0 / segments + 0.5);
        wedge.closeSubpath();
        p->setClipPath(wedge);
        // Petals from the spectrum, morphing over time.
        for (int k = 0; k < 10; ++k) {
            const double d = R * (0.08 + 0.09 * k + 0.03 * std::sin(m_time * 1.5 + k));
            const double a = 0.25 + 0.15 * std::sin(m_time + k * 0.7);
            const double r = R * (0.03 + 0.08 * m_signal.bands[(k * 6) % 64]) * (1 + 0.5 * m_signal.beat);
            const QPointF pt(d * std::cos(a), d * std::sin(a));
            QRadialGradient g(pt, r * 1.4);
            g.setColorAt(0, hue(k * 0.08, 0.85, 1, 0.55));
            g.setColorAt(1, Qt::transparent);
            p->setPen(Qt::NoPen);
            p->setBrush(g);
            p->drawEllipse(pt, r * 1.4, r * 0.7 * 1.4);
        }
        p->restore();
    }
    p->restore();
}

void VisualizerItem::drawLiquid(QPainter *p) {
    const double w = width(), h = height();
    p->setPen(Qt::NoPen);
    p->setCompositionMode(QPainter::CompositionMode_Screen);
    for (int i = 0; i < 9; ++i) {
        const double t = m_time * (0.25 + 0.05 * i);
        const double cx = w * (0.5 + 0.38 * std::sin(t + i * 2.1) * std::cos(t * 0.7 + i));
        const double cy = h * (0.5 + 0.38 * std::cos(t * 1.1 + i * 1.3));
        const double r = std::min(w, h) * (0.25 + 0.2 * m_signal.bands[(i * 7 + 3) % 64] + 0.15 * m_signal.bass);
        QRadialGradient g(QPointF(cx, cy), r);
        g.setColorAt(0, hue(i * 0.11, 0.9, 1, 0.85));
        g.setColorAt(0.5, hue(i * 0.11 + 0.05, 0.9, 0.7, 0.35));
        g.setColorAt(1, Qt::transparent);
        p->setBrush(g);
        p->drawEllipse(QPointF(cx, cy), r, r);
    }
    p->setCompositionMode(QPainter::CompositionMode_SourceOver);
    // Contour lines and bass ripples.
    for (int k = 1; k <= 6; ++k) {
        QPen pen(QColor(255, 255, 255, int(18 + 40 * m_signal.bass)));
        pen.setWidthF(1);
        p->setPen(pen);
        p->setBrush(Qt::NoBrush);
        const double r = std::fmod(m_phase * 60 * (0.5 + m_signal.bass) + k * 70, std::max(w, h));
        p->drawEllipse(QPointF(w / 2, h / 2), r, r * 0.7);
    }
}

void VisualizerItem::drawHyperspace(QPainter *p) {
    const double w = width(), h = height();
    const QPointF c(w / 2, h / 2);
    const double speed = (0.15 + 1.6 * m_signal.level + 1.2 * m_signal.beat) * (m_reduceMotion ? 0.2 : 1);
    for (Star &s : m_stars) {
        const double zPrev = s.z;
        s.z -= float(0.012 * speed);
        if (s.z <= 0.02f) { s.z = 1; continue; }
        const double sx = s.x / s.z * w * 0.5, sy = s.y / s.z * h * 0.5;
        const double px = s.x / zPrev * w * 0.5, py = s.y / zPrev * h * 0.5;
        if (std::abs(sx) > w || std::abs(sy) > h) { s.z = 1; continue; }
        QPen pen(hue(s.hue * 0.2, 0.25 + 0.5 * m_signal.treble, 1, std::min(1.0, 1.2 - s.z)));
        pen.setWidthF(std::max(0.6, 2.5 * (1 - s.z)));
        p->setPen(pen);
        p->drawLine(c + QPointF(px, py), c + QPointF(sx, sy));
    }
    QRadialGradient g(c, std::min(w, h) * (0.08 + 0.12 * m_signal.bass));
    g.setColorAt(0, hue(0.1, 0.3, 1, 0.5));
    g.setColorAt(1, Qt::transparent);
    p->setPen(Qt::NoPen);
    p->setBrush(g);
    p->drawEllipse(c, std::min(w, h) * 0.25, std::min(w, h) * 0.25);
}

void VisualizerItem::drawGalaxy(QPainter *p) {
    const double w = width(), h = height();
    const QPointF c(w / 2, h / 2);
    const double R = std::min(w, h) * 0.45;
    p->setPen(Qt::NoPen);
    p->setCompositionMode(QPainter::CompositionMode_Plus);
    for (int i = 0; i < m_stars.size(); ++i) {
        const Star &s = m_stars[i];
        const int arm = i % 3;
        const double d = std::pow((s.x + 1) / 2, 0.7);
        const double a = d * 5.5 + arm * 2 * Pi / 3 - m_time * 0.25 * (1.2 - d) + s.y * 0.35;
        const QPointF pt(c.x() + std::cos(a) * d * R * 1.3, c.y() + std::sin(a) * d * R * 0.75);
        p->setBrush(hue(0.55 * d + s.hue * 0.1, 0.5, 1, 0.25 + 0.6 * s.z * (0.4 + m_signal.mid)));
        p->drawEllipse(pt, 1.0 + 1.4 * s.z, 1.0 + 1.4 * s.z);
    }
    const double core = R * (0.12 + 0.18 * m_signal.bass + 0.06 * m_signal.beat);
    QRadialGradient g(c, core * 2.2);
    g.setColorAt(0, QColor(255, 245, 220, 230));
    g.setColorAt(0.35, hue(0.05, 0.6, 1, 0.5));
    g.setColorAt(1, Qt::transparent);
    p->setBrush(g);
    p->drawEllipse(c, core * 2.2, core * 1.5);
    // Spectrum ring in orbit.
    for (int i = 0; i < VisualizerSignal::BandCount; ++i) {
        const double a = 2 * Pi * i / VisualizerSignal::BandCount + m_time * 0.15;
        const double r1 = R * 1.05, r2 = r1 + R * 0.22 * m_signal.bands[i];
        QPen pen(hue(double(i) / 64 * 0.4, 0.8, 1, 0.8));
        pen.setWidthF(2.5);
        p->setPen(pen);
        p->drawLine(QPointF(c.x() + std::cos(a) * r1, c.y() + std::sin(a) * r1 * 0.6),
                    QPointF(c.x() + std::cos(a) * r2, c.y() + std::sin(a) * r2 * 0.6));
    }
    p->setCompositionMode(QPainter::CompositionMode_SourceOver);
}
