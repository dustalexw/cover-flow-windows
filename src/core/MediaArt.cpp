#include "MediaArt.h"

#include <QConicalGradient>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QRandomGenerator>
#include <cmath>

namespace MediaArt {
namespace {
QImage centerSquare(const QImage &img, int size) {
    if (img.isNull()) return {};
    const int side = std::min(img.width(), img.height());
    return img.copy((img.width() - side) / 2, (img.height() - side) / 2, side, side)
              .scaled(size, size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}
QImage blank(int w, int h) {
    QImage img(w, h, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    return img;
}
}

QImage compactDisc(const QImage &art, int size) {
    QImage img = blank(size, size);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const QRectF r(0, 0, size, size);
    const QPointF c = r.center();
    QPainterPath disc;
    disc.addEllipse(r.adjusted(1, 1, -1, -1));
    disc.addEllipse(c, size * 0.075, size * 0.075);   // spindle hole (odd-even fill)
    p.setClipPath(disc);
    if (!art.isNull()) {
        p.drawImage(r, centerSquare(art, size));
    } else {
        QRadialGradient silver(c, size / 2);
        silver.setColorAt(0, QColor(236, 238, 242));
        silver.setColorAt(1, QColor(176, 180, 188));
        p.fillRect(r, silver);
        QConicalGradient sheen(c, 30);
        const QColor hues[] = {QColor(255, 120, 160, 70), QColor(120, 200, 255, 70), QColor(160, 255, 150, 60), QColor(255, 230, 120, 60)};
        for (int i = 0; i <= 8; ++i) sheen.setColorAt(i / 8.0, i % 2 ? QColor(255, 255, 255, 0) : hues[(i / 2) % 4]);
        p.fillRect(r, sheen);
    }
    // Clear hub ring.
    p.setClipping(false);
    QPainterPath hub;
    hub.addEllipse(c, size * 0.17, size * 0.17);
    hub.addEllipse(c, size * 0.075, size * 0.075);
    p.fillPath(hub, QColor(225, 230, 235, art.isNull() ? 150 : 190));
    p.setPen(QPen(QColor(0, 0, 0, 60), 1));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(c, size * 0.17, size * 0.17);
    p.drawEllipse(r.adjusted(1, 1, -1, -1));
    return img;
}

QImage vinylRecord(const QImage &labelArt, const QColor &vinyl, const QVector<double> &trackFractions, int size) {
    QImage img = blank(size, size);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    const QPointF c(size / 2.0, size / 2.0);
    const double R = size / 2.0 - 1;
    p.setPen(Qt::NoPen);
    p.setBrush(vinyl);
    p.drawEllipse(c, R, R);
    // Micro-grooves between the run-in (0.97 R) and the run-out (0.36 R).
    const double outer = R * 0.965, inner = R * 0.37;
    const bool lightVinyl = vinyl.lightnessF() > 0.25;
    QRandomGenerator rng(42);
    for (double rad = inner; rad < outer; rad += std::max(0.7, size / 900.0)) {
        const double frac = (outer - rad) / (outer - inner);
        bool gap = false;
        for (double f : trackFractions) if (std::abs(frac - f) < 0.006) gap = true;
        const int alpha = gap ? 4 : 18 + int(rng.bounded(14));
        p.setPen(QPen(lightVinyl ? QColor(0, 0, 0, alpha) : QColor(255, 255, 255, alpha), 0.5));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(c, rad, rad);
    }
    // Lead-in edge and run-out.
    p.setPen(QPen(QColor(255, 255, 255, 30), size / 300.0));
    p.drawEllipse(c, R * 0.985, R * 0.985);
    // Label from the cover.
    const double labelR = R * 0.33;
    QPainterPath label;
    label.addEllipse(c, labelR, labelR);
    p.setClipPath(label);
    if (!labelArt.isNull()) p.drawImage(QRectF(c.x() - labelR, c.y() - labelR, 2 * labelR, 2 * labelR), centerSquare(labelArt, int(2 * labelR)));
    else p.fillPath(label, QColor(200, 60, 50));
    QRadialGradient shade(c, labelR);
    shade.setColorAt(0.8, QColor(0, 0, 0, 0));
    shade.setColorAt(1, QColor(0, 0, 0, 70));
    p.fillPath(label, shade);
    p.setClipping(false);
    // Spindle hole (7.24 mm on a 302 mm record).
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(20, 20, 20));
    p.drawEllipse(c, R * 0.024, R * 0.024);
    p.setCompositionMode(QPainter::CompositionMode_Clear);
    p.drawEllipse(c, R * 0.018, R * 0.018);
    return img;
}

QImage vinylSheen(int size) {
    QImage img = blank(size, size);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    const QPointF c(size / 2.0, size / 2.0);
    QPainterPath ring;
    ring.addEllipse(c, size * 0.48, size * 0.48);
    ring.addEllipse(c, size * 0.17, size * 0.17);
    QConicalGradient g(c, 45);
    for (int i = 0; i <= 4; ++i) {
        g.setColorAt(i / 4.0 - (i ? 0.06 : 0), QColor(255, 255, 255, 0));
        if (i < 4) g.setColorAt(i / 4.0 + 0.02, QColor(255, 255, 255, i % 2 ? 22 : 46));
    }
    p.fillPath(ring, g);
    return img;
}

QImage cassetteShell(const QImage &cover, const QString &title, const QString &artist, const QString &shell, int width) {
    const int height = int(width * 0.63);
    QImage img = blank(width, height);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    const QRectF body(1, 1, width - 2, height - 2);
    QColor base = shell == "white" ? QColor(232, 230, 224) : shell == "black" ? QColor(28, 28, 30) : QColor(60, 62, 70, 215);
    const bool darkShell = shell != "white";
    QPainterPath outline;
    outline.addRoundedRect(body, width * 0.03, width * 0.03);
    // Window cut-out (transparent) between the hubs.
    const QRectF window(width * 0.26, height * 0.40, width * 0.48, height * 0.20);
    QPainterPath windowPath;
    windowPath.addRoundedRect(window, height * 0.04, height * 0.04);
    QLinearGradient g(0, 0, 0, height);
    g.setColorAt(0, base.lighter(115));
    g.setColorAt(1, base.darker(115));
    p.fillPath(outline.subtracted(windowPath), g);
    // Paper label.
    const QRectF labelRect(width * 0.07, height * 0.07, width * 0.86, height * 0.62);
    QPainterPath labelPath;
    labelPath.addRoundedRect(labelRect, width * 0.012, width * 0.012);
    labelPath = labelPath.subtracted(windowPath);
    p.fillPath(labelPath, QColor(246, 242, 232));
    // Cover strip along the top of the label.
    if (!cover.isNull()) {
        const QRectF strip(labelRect.x(), labelRect.y(), labelRect.width(), labelRect.height() * 0.42);
        const QImage scaled = cover.scaled(strip.size().toSize(), Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        p.save();
        p.setClipPath(labelPath);
        p.drawImage(strip, scaled, QRectF((scaled.width() - strip.width()) / 2, (scaled.height() - strip.height()) / 2, strip.width(), strip.height()));
        p.restore();
    }
    QFont f("Segoe UI");
    f.setPixelSize(std::max(8, int(height * 0.055)));
    f.setBold(true);
    p.setFont(f);
    p.setPen(QColor(30, 30, 30));
    const QRectF textRect(labelRect.x() + width * 0.02, window.bottom() + height * 0.005, labelRect.width() - width * 0.04, labelRect.bottom() - window.bottom());
    p.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, p.fontMetrics().elidedText(title, Qt::ElideRight, int(textRect.width() * 0.62)));
    f.setBold(false);
    p.setFont(f);
    p.drawText(textRect, Qt::AlignRight | Qt::AlignVCenter | Qt::TextSingleLine, p.fontMetrics().elidedText(artist, Qt::ElideRight, int(textRect.width() * 0.36)));
    // "A" side marker.
    f.setPixelSize(std::max(9, int(height * 0.09)));
    f.setBold(true);
    p.setFont(f);
    p.setPen(QColor(200, 60, 40));
    p.drawText(QRectF(labelRect.x() + width * 0.02, window.y(), width * 0.1, window.height()), Qt::AlignVCenter | Qt::AlignLeft, "A");
    // Window frame and the hub openings.
    p.setPen(QPen(darkShell ? QColor(255, 255, 255, 50) : QColor(0, 0, 0, 60), 1.2));
    p.setBrush(Qt::NoBrush);
    p.drawPath(windowPath);
    // Trapezoid tape head area at the bottom.
    QPainterPath head;
    head.moveTo(width * 0.2, height - 1);
    head.lineTo(width * 0.26, height * 0.78);
    head.lineTo(width * 0.74, height * 0.78);
    head.lineTo(width * 0.8, height - 1);
    p.fillPath(head, base.darker(130));
    p.setPen(QPen(darkShell ? QColor(255, 255, 255, 40) : QColor(0, 0, 0, 50), 1));
    p.drawPath(head);
    // Sonic weld seams and five screws.
    p.drawRoundedRect(body.adjusted(width * 0.015, width * 0.015, -width * 0.015, -width * 0.015), width * 0.025, width * 0.025);
    const QPointF screws[] = {{0.04, 0.06}, {0.96, 0.06}, {0.04, 0.94}, {0.96, 0.94}, {0.5, 0.9}};
    for (const QPointF &s : screws) {
        const QPointF pt(s.x() * width, s.y() * height);
        const double r = width * 0.014;
        QRadialGradient sg(pt, r);
        sg.setColorAt(0, QColor(210, 190, 120));
        sg.setColorAt(1, QColor(130, 110, 60));
        p.setBrush(sg);
        p.setPen(Qt::NoPen);
        p.drawEllipse(pt, r, r);
        p.setPen(QPen(QColor(60, 50, 20), 1));
        p.drawLine(pt - QPointF(r * 0.6, 0), pt + QPointF(r * 0.6, 0));
    }
    p.setPen(QPen(QColor(0, 0, 0, 90), 1));
    p.setBrush(Qt::NoBrush);
    p.drawPath(outline);
    return img;
}

QImage tapeReel(double fill, int size) {
    QImage img = blank(size, size);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    const QPointF c(size / 2.0, size / 2.0);
    const double hub = size * 0.18, pack = hub + (size / 2.0 - hub) * std::clamp(fill, 0.0, 1.0);
    QRadialGradient tape(c, pack);
    tape.setColorAt(0, QColor(70, 45, 30));
    tape.setColorAt(1, QColor(45, 28, 18));
    p.setPen(Qt::NoPen);
    p.setBrush(tape);
    if (pack > hub + 0.5) p.drawEllipse(c, pack, pack);
    p.setPen(QPen(QColor(0, 0, 0, 40), 0.5));
    for (double r = hub; r < pack; r += 2.2) p.drawEllipse(c, r, r);
    // White hub with six teeth.
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(238, 236, 230));
    p.drawEllipse(c, hub, hub);
    p.setBrush(QColor(60, 60, 60));
    p.drawEllipse(c, hub * 0.55, hub * 0.55);
    p.setBrush(QColor(238, 236, 230));
    for (int i = 0; i < 6; ++i) {
        p.save();
        p.translate(c);
        p.rotate(i * 60);
        p.drawRect(QRectF(-hub * 0.1, -hub * 0.56, hub * 0.2, hub * 0.25));
        p.restore();
    }
    return img;
}

QImage printedBack(const QColor &base, const QString &title, const QString &artist, const QStringList &tracks, int size) {
    QImage img(size, size, QImage::Format_ARGB32_Premultiplied);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    QLinearGradient g(0, 0, size, size);
    g.setColorAt(0, base.lighter(115));
    g.setColorAt(1, base.darker(120));
    p.fillRect(img.rect(), g);
    const bool dark = base.lightnessF() < 0.55;
    const QColor ink = dark ? QColor(240, 236, 228) : QColor(28, 26, 24);
    QFont f("Georgia");
    f.setPixelSize(std::max(10, size / 18));
    f.setBold(true);
    p.setFont(f);
    p.setPen(ink);
    const double m = size * 0.08;
    p.drawText(QRectF(m, m, size - 2 * m, size * 0.09), Qt::AlignLeft | Qt::AlignVCenter, p.fontMetrics().elidedText(title, Qt::ElideRight, int(size - 2 * m)));
    f.setBold(false);
    f.setPixelSize(std::max(9, size / 28));
    p.setFont(f);
    p.drawText(QRectF(m, m + size * 0.09, size - 2 * m, size * 0.06), Qt::AlignLeft | Qt::AlignVCenter, artist);
    p.setPen(QPen(QColor(ink.red(), ink.green(), ink.blue(), 90), 1));
    p.drawLine(QPointF(m, m + size * 0.17), QPointF(size - m, m + size * 0.17));
    QFont t("Segoe UI");
    const int count = std::max<int>(1, int(tracks.size()));
    const bool twoColumns = count > 14;
    const int rows = twoColumns ? (count + 1) / 2 : count;
    const double top = m + size * 0.2, avail = size - top - m;
    const double line = std::min(avail / std::max(rows, 1), size / 22.0);
    t.setPixelSize(std::max(7, int(line * 0.62)));
    p.setFont(t);
    p.setPen(ink);
    const double colW = twoColumns ? (size - 2 * m) / 2 : size - 2 * m;
    for (int i = 0; i < tracks.size() && i < rows * 2; ++i) {
        const int col = twoColumns ? i / rows : 0, row = twoColumns ? i % rows : i;
        const QRectF rr(m + col * colW, top + row * line, colW - size * 0.02, line);
        p.drawText(rr, Qt::AlignLeft | Qt::AlignVCenter, p.fontMetrics().elidedText(QString("%1. %2").arg(i + 1).arg(tracks[i]), Qt::ElideRight, int(rr.width())));
    }
    return img;
}

QImage eightTrack(const QImage &cover, const QString &title, const QString &artist, int program, int width) {
    const int height = int(width * 0.77);
    QImage img = blank(width, height);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    const double w = width, h = height;
    // The moulded shell with a soft sheen.
    const QRectF body(1, 1, w - 2, h - 2);
    QLinearGradient g(0, 0, w, h);
    g.setColorAt(0, QColor::fromRgbF(0.2, 0.2, 0.2));
    g.setColorAt(0.5, QColor::fromRgbF(0.09, 0.09, 0.09));
    g.setColorAt(1, QColor::fromRgbF(0.06, 0.06, 0.06));
    p.setPen(Qt::NoPen);
    p.setBrush(g);
    p.drawRoundedRect(body, w * 0.035, w * 0.035);
    QLinearGradient rim(0, 0, 0, h);
    rim.setColorAt(0, QColor(255, 255, 255, 56));
    rim.setColorAt(1, QColor(255, 255, 255, 8));
    p.setPen(QPen(QBrush(rim), std::max(0.6, w * 0.004)));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(body.adjusted(1, 1, -1, -1), w * 0.035, w * 0.035);
    // Grip ribs along the top and bottom edges.
    p.setPen(Qt::NoPen);
    for (int i = 0; i < 14; ++i) {
        const double x = w * (0.07 + i * 0.05);
        p.fillRect(QRectF(x, h * 0.012, std::max(0.5, w * 0.006), h * 0.035), QColor(255, 255, 255, 18));
        p.fillRect(QRectF(x, h * 0.953, std::max(0.5, w * 0.006), h * 0.035), QColor(255, 255, 255, 13));
    }
    // The paper label: cover art above, a cream strip with the title, artist and programs.
    const QRectF label(w * 0.045, h * 0.07, w * 0.8, h * 0.86);
    const QRectF artRect(label.x(), label.y(), label.width(), label.height() * 0.72);
    QPainterPath clip;
    clip.addRoundedRect(label, w * 0.008, w * 0.008);
    p.save();
    p.setClipPath(clip);
    p.fillRect(label, QColor::fromRgbF(0.95, 0.92, 0.84));
    if (!cover.isNull()) {
        const QImage scaled = cover.scaled(artRect.size().toSize(), Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        p.drawImage(artRect, scaled, QRectF((scaled.width() - artRect.width()) / 2, (scaled.height() - artRect.height()) / 2, artRect.width(), artRect.height()));
    } else {
        p.fillRect(artRect, QColor(70, 60, 55));
    }
    p.restore();
    p.setPen(QPen(QColor(0, 0, 0, 90), 0.8));
    p.drawPath(clip);
    const QRectF strip(label.x() + w * 0.025, artRect.bottom(), label.width() - w * 0.05, label.bottom() - artRect.bottom());
    QFont serif("Georgia");
    serif.setPixelSize(std::max(6, int(w * 0.04)));
    serif.setBold(true);
    QFont sans("Segoe UI");
    sans.setPixelSize(std::max(5, int(w * 0.03)));
    sans.setWeight(QFont::Medium);
    const double programsWidth = w * 0.2;
    p.setPen(QColor::fromRgbF(0.12, 0.12, 0.12));
    p.setFont(serif);
    const QRectF titleRect(strip.x(), strip.y() + strip.height() * 0.1, strip.width() - programsWidth, strip.height() * 0.48);
    p.drawText(titleRect, Qt::AlignLeft | Qt::AlignBottom | Qt::TextSingleLine, p.fontMetrics().elidedText(title, Qt::ElideRight, int(titleRect.width())));
    p.setFont(sans);
    const QRectF artistRect(strip.x(), titleRect.bottom(), titleRect.width(), strip.height() * 0.38);
    p.drawText(artistRect, Qt::AlignLeft | Qt::AlignTop | Qt::TextSingleLine, p.fontMetrics().elidedText(artist, Qt::ElideRight, int(artistRect.width())));
    // PROGRAM 1 2 3 4, the playing one lit.
    const QColor ink = QColor::fromRgbF(0.55, 0.12, 0.08);
    QFont heavy("Segoe UI");
    heavy.setPixelSize(std::max(4, int(w * 0.018)));
    heavy.setWeight(QFont::Black);
    p.setFont(heavy);
    p.setPen(ink);
    const QRectF programs(strip.right() - programsWidth, strip.y() + strip.height() * 0.12, programsWidth, strip.height() * 0.3);
    p.drawText(programs, Qt::AlignHCenter | Qt::AlignBottom, "PROGRAM");
    heavy.setPixelSize(std::max(5, int(w * 0.03)));
    p.setFont(heavy);
    const double cell = programsWidth / 4.4;
    for (int n = 1; n <= 4; ++n) {
        const QRectF r(programs.x() + programsWidth * 0.06 + (n - 1) * cell * 1.05, programs.bottom() + strip.height() * 0.04, cell, strip.height() * 0.4);
        if (n == program) {
            p.setBrush(ink);
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(r.adjusted(cell * 0.05, 0, -cell * 0.05, 0), cell * 0.2, cell * 0.2);
            p.setPen(QColor::fromRgbF(0.95, 0.92, 0.84));
        } else {
            p.setPen(ink);
        }
        p.drawText(r, Qt::AlignCenter, QString::number(n));
    }
    // The open end: brown tape past the window, the foam pressure pad, the pinch roller.
    const QRectF end(w * 0.875, h * 0.1, w * 0.09, h * 0.8);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor::fromRgbF(0.03, 0.03, 0.03));
    p.drawRoundedRect(end, w * 0.008, w * 0.008);
    QLinearGradient tapeG(end.x() + end.width() * 0.22, 0, end.x() + end.width() * 0.44, 0);
    tapeG.setColorAt(0, QColor::fromRgbF(0.32, 0.2, 0.11));
    tapeG.setColorAt(0.5, QColor::fromRgbF(0.45, 0.29, 0.16));
    tapeG.setColorAt(1, QColor::fromRgbF(0.3, 0.19, 0.1));
    p.fillRect(QRectF(end.x() + end.width() * 0.22, end.y() + end.height() * 0.04, end.width() * 0.22, end.height() * 0.92), tapeG);
    // The pad: grey foam on a bronze spring.
    const QRectF pad(end.x() + end.width() * 0.48, end.y() + end.height() * 0.18, end.width() * 0.32, end.height() * 0.3);
    p.fillRect(QRectF(pad.right(), pad.y() + pad.height() * 0.15, end.width() * 0.08, pad.height() * 0.7), QColor(170, 130, 70));
    p.setBrush(QColor(110, 110, 105));
    p.drawRoundedRect(pad, w * 0.004, w * 0.004);
    // The rubber pinch roller.
    const QPointF hub(end.center().x() + end.width() * 0.08, end.y() + end.height() * 0.78);
    const double rr = end.width() * 0.3;
    QRadialGradient roller(hub, rr);
    roller.setColorAt(0, QColor(60, 60, 60));
    roller.setColorAt(0.8, QColor(22, 22, 22));
    roller.setColorAt(1, QColor(8, 8, 8));
    p.setBrush(roller);
    p.drawEllipse(hub, rr, rr);
    p.setBrush(QColor(150, 150, 150));
    p.drawEllipse(hub, rr * 0.22, rr * 0.22);
    return img;
}
}
