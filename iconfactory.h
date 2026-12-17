#pragma once

#include <QList>
#include <QPixmap>

class QPainter;
class QRectF;

struct BallRenderState
{
    double phase = 0.0;            // seconds, drives all looping motion
    double hover = 0.0;            // 0..1
    double pressed = 0.0;          // 0..1
    bool bounce = true;            // enable the up/down floating motion
    QList<double> ripples;         // ripple ages in seconds
};

class IconFactory
{
public:
    // Opaque application/tray icon, generated entirely by code.
    static QPixmap makeIcon(int size = 256);

    // Render one frame into an offscreen pixmap (also used for preview export).
    static QPixmap render(int size, const BallRenderState &state);

    // Render one frame directly onto an existing painter, e.g. the floating ball widget.
    static void renderBall(QPainter *painter, const QRectF &rect, const BallRenderState &state);
};
