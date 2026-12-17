#include "iconfactory.h"

#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPointF>
#include <QRectF>

#include <QtMath>

namespace {
constexpr double PI = 3.14159265358979323846;

// Comic palette: ink outline, warm flat fill, cel shadow, soft blush.
const QColor ink(43, 43, 58);
const QColor bodyColor("#FFD447");
const QColor shadowColor("#F2A33C");
const QColor blushColor("#FF8FA3");
}

QPixmap IconFactory::makeIcon(int size)
{
    BallRenderState state;
    state.phase = 0.6;
    state.hover = 0.0;
    state.pressed = 0.0;
    return render(size, state);
}

QPixmap IconFactory::render(int size, const BallRenderState &state)
{
    QPixmap pixmap(size, size);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    renderBall(&painter, QRectF(0, 0, size, size), state);
    painter.end();

    return pixmap;
}

void IconFactory::renderBall(QPainter *painter, const QRectF &rect, const BallRenderState &state)
{
    if (!painter || rect.isEmpty()) {
        return;
    }

    const QSizeF area = rect.size();
    const qreal outline = qMax(2.4, area.width() * 0.022);

    // A gentle cartoon bounce (toggleable); hover grows, press squashes slightly.
    const qreal bounce = state.bounce
                             ? qSin(state.phase * 2.0 * PI / 1.8) * area.height() * 0.012
                             : 0.0;
    const qreal scale = 1.0 + 0.06 * state.hover - 0.10 * state.pressed;
    const qreal radius = qMin(area.width(), area.height()) * 0.37 * scale;
    const QPointF center(rect.center().x(), rect.center().y() + bounce);
    const QRectF bodyRect(center.x() - radius, center.y() - radius,
                          radius * 2.0, radius * 2.0);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    // Click ripple: a simple expanding ink ring, like a comic "pop".
    for (double age : state.ripples) {
        if (age < 0.0 || age > 0.60) {
            continue;
        }
        const qreal rippleRadius = radius + age * 82.0;
        const int alpha = qRound(190.0 * (1.0 - age / 0.60));
        painter->setPen(QPen(QColor(ink.red(), ink.green(), ink.blue(), alpha),
                             outline * 0.75, Qt::SolidLine, Qt::RoundCap));
        painter->setBrush(Qt::NoBrush);
        painter->drawEllipse(center, rippleRadius, rippleRadius);
    }

    // Flat offset shadow.
    painter->setPen(Qt::NoPen);
    painter->setBrush(QColor(43, 43, 58, 48));
    painter->drawEllipse(QPointF(center.x() + outline * 0.7,
                                 center.y() + outline * 1.1),
                         radius * 0.98, radius * 0.94);

    // Flat body fill.
    painter->setBrush(bodyColor);
    painter->drawEllipse(center, radius, radius);

    // Cel shading + halftone dots, clipped inside the ball.
    QPainterPath clipPath;
    clipPath.addEllipse(bodyRect.adjusted(outline * 0.35, outline * 0.35,
                                          -outline * 0.35, -outline * 0.35));
    painter->save();
    painter->setClipPath(clipPath);
    painter->setPen(Qt::NoPen);
    painter->setBrush(shadowColor);
    painter->drawEllipse(QPointF(center.x() + radius * 0.48,
                                 center.y() + radius * 0.46),
                         radius * 0.86, radius * 0.86);

    const qreal step = qMax(6.0, area.width() * 0.031);
    painter->setBrush(QColor(43, 43, 58, 58));
    for (qreal y = bodyRect.top(); y <= bodyRect.bottom(); y += step) {
        for (qreal x = bodyRect.left(); x <= bodyRect.right(); x += step) {
            const qreal nx = (x - center.x()) / radius;
            const qreal ny = (y - center.y()) / radius;
            if (nx * nx + ny * ny < 0.92 && nx + ny > 0.30) {
                painter->drawEllipse(QPointF(x, y), step * 0.10, step * 0.10);
            }
        }
    }
    painter->restore();

    // Crisp ink outline drawn last.
    painter->setPen(QPen(ink, outline, Qt::SolidLine, Qt::RoundCap));
    painter->setBrush(Qt::NoBrush);
    painter->drawEllipse(center, radius, radius);

    // Simple glossy spot.
    painter->setPen(Qt::NoPen);
    painter->setBrush(QColor(255, 255, 255, 175));
    painter->drawEllipse(QPointF(center.x() - radius * 0.36,
                                 center.y() - radius * 0.40),
                         radius * 0.24, radius * 0.14);

    // Blink roughly once every four seconds.
    double t = state.phase;
    while (t >= 4.2) {
        t -= 4.2;
    }
    const double blink = (t > 3.95 && t < 4.12)
                             ? qSin((t - 3.95) / 0.17 * PI)
                             : 0.0;

    // Eyes.
    const qreal eyeY = center.y() - radius * 0.06;
    const qreal eyeRy = radius * 0.14 * (1.0 - 0.88 * blink) + radius * 0.012;
    painter->setBrush(ink);
    painter->drawEllipse(QPointF(center.x() - radius * 0.28, eyeY),
                         radius * 0.055, eyeRy);
    painter->drawEllipse(QPointF(center.x() + radius * 0.28, eyeY),
                         radius * 0.055, eyeRy);

    // Cheeks.
    painter->setBrush(blushColor);
    painter->drawEllipse(QPointF(center.x() - radius * 0.53, center.y() + radius * 0.12),
                         radius * 0.11, radius * 0.06);
    painter->drawEllipse(QPointF(center.x() + radius * 0.53, center.y() + radius * 0.12),
                         radius * 0.11, radius * 0.06);

    // Small smile.
    QPainterPath smile;
    smile.moveTo(center.x() - radius * 0.19, center.y() + radius * 0.16);
    smile.quadTo(center.x(), center.y() + radius * 0.36,
                 center.x() + radius * 0.19, center.y() + radius * 0.16);
    painter->setPen(QPen(ink, outline * 0.70, Qt::SolidLine, Qt::RoundCap));
    painter->setBrush(Qt::NoBrush);
    painter->drawPath(smile);

    painter->restore();
}
