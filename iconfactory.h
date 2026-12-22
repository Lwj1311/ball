#pragma once

#include <QIcon>
#include <QList>
#include <QPixmap>
#include <QString>
#include <QStringList>

class QPainter;
class QRectF;

enum class BallAnimation
{
    None = 0,
    Walk,
    Dance,
    PlayBall,
    Roll,
    Greet
};

// Dress-up outfits drawn on top of the ball artwork.
enum class BallOutfit
{
    None = 0,
    Scarf,
    Sailor,
    Cape
};

// Lightweight particle used for interactive feedback (hearts, stars, notes, dust).
struct FxParticle
{
    int kind = 0;              // 0 heart, 1 sparkle, 2 music note, 3 dust
    int color = 0;             // palette index
    double x = 0.0;            // offset from ball center, logical px
    double y = 0.0;
    double vx = 0.0;
    double vy = 0.0;
    double age = 0.0;
    double life = 1.0;
    double size = 1.0;
    double rot = 0.0;
};

struct BallRenderState
{
    double hover = 0.0;            // 0..1
    double pressed = 0.0;          // 0..1
    QList<double> ripples;         // ripple ages in seconds

    BallAnimation animation = BallAnimation::None;
    double animationTime = 0.0;    // seconds since the animation started
    double walkDir = 1.0;          // +1 walking right, -1 walking left
    BallOutfit outfit = BallOutfit::None;

    // Idle walk cycle: 0..1 blended in whenever the ball moves horizontally.
    double walkBlend = 0.0;        // 0 idle .. 1 walking
    double walkPhase = 0.0;        // radians, drives arm / foot swing

    double idleTime = 0.0;         // global seconds, drives breathing / sway
    double blink = 0.0;            // 0 open .. 1 closed
    double lookX = 0.0;            // -1..1 attention direction
    double lookY = 0.0;
    double lift = 0.0;             // 0..1 while being dragged / picked up
    double dragVX = 0.0;           // -1..1 smoothed horizontal drag velocity
    double bounceY = 0.0;          // extra vertical offset (spring bounce)
    double squash = 0.0;           // + squash (flatten), - stretch
    double tiltDeg = 0.0;          // body tilt in degrees (flight follows velocity)
    double airborne = 0.0;         // 0..1, fades the ground shadow while flying

    QList<FxParticle> particles;
};

class IconFactory
{
public:
    // Opaque application/tray icon, built from the ball image.
    static QPixmap makeIcon(int size = 256);

    // Tray-ready icon: the cat is cropped to its visible pixels and enlarged to
    // fill the tray slot, with a pre-scaled pixmap for every size Windows asks
    // for. Use this instead of makeIcon() for QSystemTrayIcon / setWindowIcon.
    static QIcon makeTrayIcon();

    // Render one frame into an offscreen pixmap (also used for preview export).
    static QPixmap render(int size, const BallRenderState &state);

    // Draw the ball image (plus click ripples and animation) into a painter.
    static void renderBall(QPainter *painter, const QRectF &rect, const BallRenderState &state);

    // Render a radial badge from the icon path configured in actions.json.
    // Vector icons stay sharp at any scale / DPI.
    static void drawBadge(QPainter *painter, const QString &iconPath,
                          const QRectF &target);

    // Build the cached badge bitmaps up front so the first opening of the
    // radial menu does not rasterise every icon inside a paint event.
    static void preloadBadges(const QStringList &iconPaths);

    // Total duration in seconds of one loop of the given animation.
    static double animationDuration(BallAnimation animation);

    // Write a multi-resolution Windows .ico built from the ball image.
    static bool saveIco(const QString &path);
};