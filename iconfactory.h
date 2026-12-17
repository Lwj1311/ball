#pragma once

#include <QList>
#include <QPixmap>
#include <QString>

class QPainter;
class QRectF;

struct BallRenderState
{
    double hover = 0.0;            // 0..1
    double pressed = 0.0;          // 0..1
    QList<double> ripples;         // ripple ages in seconds
};

class IconFactory
{
public:
    // Opaque application/tray icon, built from the ball image.
    static QPixmap makeIcon(int size = 256);

    // Render one frame into an offscreen pixmap (also used for preview export).
    static QPixmap render(int size, const BallRenderState &state);

    // Draw the ball image (plus click ripples) into an existing painter.
    static void renderBall(QPainter *painter, const QRectF &rect, const BallRenderState &state);

    // Draw radial badge artwork as vector graphics directly at the target size,
    // so the icons stay sharp at any scale / DPI.
    static void drawBadge(QPainter *painter, int index, const QRectF &target);

    // Write a multi-resolution Windows .ico built from the ball image.
    static bool saveIco(const QString &path);
};
