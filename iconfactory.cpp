#include "iconfactory.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDataStream>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QHash>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QRadialGradient>
#include <QRect>
#include <QRectF>
#include <QSvgRenderer>
#include <QVector>
#include <QtGlobal>
#include <QtMath>

#include <cmath>

namespace {
constexpr double kPi = 3.14159265358979323846;

// Durations (seconds) for the one-shot ball animations.
constexpr double kWalkDuration = 3.2;
constexpr double kDanceDuration = 4.4;
constexpr double kPlayBallDuration = 4.2;
constexpr double kRollDuration = 2.6;
constexpr double kGreetDuration = 1.5;
const QColor ink(43, 43, 58);

// Artwork lives next to the executable; CMake copies resources/ there on build.
QString assetPath(const QString &relative)
{
    return QCoreApplication::applicationDirPath() + QStringLiteral("/resources/")
           + relative;
}

QPixmap ballArt()
{
    static QPixmap cached;
    if (cached.isNull()) {
        cached = QPixmap(assetPath(QStringLiteral("images/ball.png")));
    }
    return cached;
}

// High-quality pre-scaled copies of the ball artwork keyed by pixel size.
// QPainter's live bilinear scaling of a large pixmap at fractional ratios is
// noticeably blurry, while QPixmap::scaled(SmoothTransformation) does proper
// area filtering and the result is then blitted 1:1.
QPixmap scaledBall(int pixels)
{
    static QHash<int, QPixmap> cache;
    const auto it = cache.constFind(pixels);
    if (it != cache.constEnd()) {
        return it.value();
    }
    const QPixmap source = ballArt();
    if (source.isNull()) {
        return QPixmap();
    }
    if (cache.size() > 32) {
        cache.clear();
    }
    const QPixmap scaled = source.scaled(pixels, pixels, Qt::IgnoreAspectRatio,
                                         Qt::SmoothTransformation);
    cache.insert(pixels, scaled);
    return scaled;
}

// Configured icon paths may be relative to resources/ (the shipped SVGs) or
// absolute paths to user-supplied artwork.
QString resolveIconPath(const QString &configured)
{
    if (configured.isEmpty()) {
        return QString();
    }
    const QFileInfo info(configured);
    if (info.isAbsolute()) {
        return configured;
    }
    const QString inResources = assetPath(configured);
    if (QFile::exists(inResources)) {
        return inResources;
    }
    return QCoreApplication::applicationDirPath() + QStringLiteral("/") + configured;
}

QSvgRenderer *badgeRenderer(const QString &configuredPath)
{
    const QString path = resolveIconPath(configuredPath);
    if (path.isEmpty()) {
        return nullptr;
    }
    static QHash<QString, QSvgRenderer *> cache;
    const auto cached = cache.constFind(path);
    if (cached != cache.constEnd()) {
        return (cached.value() && cached.value()->isValid()) ? cached.value() : nullptr;
    }
    QSvgRenderer *renderer = new QSvgRenderer(path);
    cache.insert(path, renderer);
    return renderer->isValid() ? renderer : nullptr;
}

// Four-point sparkle used by the dance / roll animations.
void drawSparkle(QPainter *painter, qreal x, qreal y, qreal radius,
                 const QColor &color, qreal rotation = 0.0)
{
    if (radius <= 0.2) {
        return;
    }
    QPainterPath path;
    const qreal inner = radius * 0.34;
    for (int i = 0; i < 8; ++i) {
        const qreal r = (i % 2 == 0) ? radius : inner;
        const qreal a = rotation + i * kPi / 4.0;
        const QPointF p(x + qCos(a) * r, y + qSin(a) * r);
        if (i == 0) {
            path.moveTo(p);
        } else {
            path.lineTo(p);
        }
    }
    path.closeSubpath();
    painter->setPen(Qt::NoPen);
    painter->setBrush(color);
    painter->drawPath(path);
}

// Cute striped toy ball for the "play ball" animation.
void drawToyBall(QPainter *painter, qreal x, qreal y, qreal radius,
                 qreal rotationDeg, qreal shadowScale)
{
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    // Ground shadow, softer and smaller while the ball is high in the air.
    painter->setPen(Qt::NoPen);
    painter->setBrush(QColor(107, 62, 30, qRound(44 * shadowScale)));
    painter->drawEllipse(QPointF(x, 35.0), radius * 1.15 * shadowScale,
                         radius * 0.34 * shadowScale);

    painter->translate(x, y);
    painter->rotate(rotationDeg);

    // Pastel beach-ball body: cream base with pink / blue / yellow wedges.
    painter->setPen(Qt::NoPen);
    const QRectF bounds(-radius, -radius, radius * 2.0, radius * 2.0);
    QPainterPath clip;
    clip.addEllipse(QPointF(0, 0), radius, radius);
    painter->save();
    painter->setClipPath(clip);
    painter->setBrush(QColor("#FFF6DD"));
    painter->drawEllipse(QPointF(0, 0), radius, radius);
    painter->setBrush(QColor("#FF8FB5"));
    painter->drawPie(bounds, 25 * 16, 55 * 16);
    painter->setBrush(QColor("#8FD8FF"));
    painter->drawPie(bounds, 145 * 16, 55 * 16);
    painter->setBrush(QColor("#FFD54A"));
    painter->drawPie(bounds, 265 * 16, 55 * 16);
    painter->setBrush(QColor("#FFFDF6"));
    painter->drawEllipse(QPointF(0, 0), radius * 0.30, radius * 0.30);
    painter->restore();

    // Soft highlight.
    painter->setBrush(QColor(255, 255, 255, 200));
    painter->drawEllipse(QPointF(-radius * 0.36, -radius * 0.42),
                         radius * 0.24, radius * 0.16);

    // Outline on top so the wedges stay crisp.
    painter->setPen(QPen(QColor("#6B3E1E"), 1.7, Qt::SolidLine, Qt::RoundCap));
    painter->setBrush(Qt::NoBrush);
    painter->drawEllipse(QPointF(0, 0), radius, radius);
    painter->restore();
}

// Cute heart particle.
void drawHeart(QPainter *painter, qreal x, qreal y, qreal s,
               const QColor &color, qreal rotationDeg, int alpha)
{
    if (alpha <= 2 || s <= 0.2) {
        return;
    }
    painter->save();
    painter->translate(x, y);
    painter->rotate(rotationDeg);
    painter->setOpacity(alpha / 255.0);
    QPainterPath path;
    path.moveTo(0, s * 0.95);
    path.cubicTo(-s * 1.7, -s * 0.1, -s * 0.85, -s * 1.25, 0, -s * 0.45);
    path.cubicTo(s * 0.85, -s * 1.25, s * 1.7, -s * 0.1, 0, s * 0.95);
    path.closeSubpath();
    painter->setPen(QPen(QColor(120, 60, 40), qMax(1.1, s * 0.22),
                         Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter->setBrush(color);
    painter->drawPath(path);
    painter->setPen(Qt::NoPen);
    painter->setBrush(QColor(255, 255, 255, 190));
    painter->drawEllipse(QPointF(-s * 0.35, -s * 0.42), s * 0.2, s * 0.14);
    painter->restore();
}

// Cute eighth-note particle.
void drawNote(QPainter *painter, qreal x, qreal y, qreal size,
              const QColor &color, qreal rotationDeg, int alpha)
{
    if (alpha <= 2 || size <= 0.2) {
        return;
    }
    painter->save();
    painter->translate(x, y);
    painter->rotate(rotationDeg);
    painter->setOpacity(alpha / 255.0);

    painter->setPen(Qt::NoPen);
    painter->setBrush(color);
    painter->drawEllipse(QPointF(-size * 0.25, size * 0.6),
                         size * 0.55, size * 0.42);
    painter->setPen(QPen(color, qMax(1.2, size * 0.30), Qt::SolidLine, Qt::RoundCap));
    painter->drawLine(QPointF(size * 0.22, size * 0.55),
                      QPointF(size * 0.22, -size * 0.9));
    QPainterPath flag;
    flag.moveTo(size * 0.22, -size * 0.9);
    flag.quadTo(size * 1.15, -size * 0.62, size * 0.78, -size * 0.02);
    painter->setPen(QPen(color, qMax(1.4, size * 0.28), Qt::SolidLine, Qt::RoundCap));
    painter->setBrush(Qt::NoBrush);
    painter->drawPath(flag);
    painter->restore();
}

// Eyelid overlay drawn in sprite-local coordinates to fake a natural blink.
void drawBlink(QPainter *painter, qreal pixels, qreal blink)
{
    if (blink <= 0.01) {
        return;
    }
    const qreal a = qBound(0.0, blink, 1.0);
    auto sx = [pixels](qreal v) { return (v / 1024.0 - 0.5) * pixels; };
    const qreal unit = pixels / 1024.0;

    painter->save();
    painter->setOpacity(a);

    // Cover both eyes with fur colour, then draw cute closed eyelid curves.
    painter->setPen(Qt::NoPen);
    painter->setBrush(QColor(254, 248, 237));
    painter->drawEllipse(QPointF(sx(317), sx(475)), 67.0 * unit, 82.0 * unit);
    painter->drawEllipse(QPointF(sx(535), sx(484)), 77.0 * unit, 88.0 * unit);

    const QColor lash(92, 48, 30);
    const qreal lashW = qMax(1.4, pixels * 0.021);
    painter->setPen(QPen(lash, lashW, Qt::SolidLine, Qt::RoundCap));
    painter->setBrush(Qt::NoBrush);
    QPainterPath left;
    left.moveTo(sx(287), sx(472));
    left.quadTo(sx(318), sx(505), sx(349), sx(472));
    QPainterPath right;
    right.moveTo(sx(497), sx(482));
    right.quadTo(sx(535), sx(517), sx(573), sx(482));
    painter->drawPath(left);
    painter->drawPath(right);

    // Tiny outer lashes.
    painter->setPen(QPen(lash, lashW * 0.7, Qt::SolidLine, Qt::RoundCap));
    painter->drawLine(QPointF(sx(287), sx(472)), QPointF(sx(278), sx(460)));
    painter->drawLine(QPointF(sx(573), sx(482)), QPointF(sx(583), sx(470)));
    painter->restore();
}

qreal smoothStep(qreal x)
{
    x = qBound(0.0, x, 1.0);
    return x * x * (3.0 - 2.0 * x);
}

qreal easeInOutCubic(qreal x)
{
    x = qBound(0.0, x, 1.0);
    return x < 0.5 ? 4.0 * x * x * x
                   : 1.0 - qPow(-2.0 * x + 2.0, 3.0) / 2.0;
}

// Smooth 0 -> 1 -> 0 window so every action blends in and out of idle instead
// of snapping.
qreal windowEnv(qreal p, qreal inEnd, qreal outStart)
{
    if (p <= 0.0 || p >= 1.0) {
        return 0.0;
    }
    const qreal inPart = smoothStep(p / inEnd);
    const qreal outPart = p <= outStart
                              ? 1.0
                              : 1.0 - smoothStep((p - outStart) / (1.0 - outStart));
    return inPart * outPart;
}

qreal animationSeconds(BallAnimation animation)
{
    switch (animation) {
    case BallAnimation::Walk: return kWalkDuration;
    case BallAnimation::Dance: return kDanceDuration;
    case BallAnimation::PlayBall: return kPlayBallDuration;
    case BallAnimation::Roll: return kRollDuration;
    case BallAnimation::Greet: return kGreetDuration;
    case BallAnimation::None:
    default: return 1.0;
    }
}

// ---- Greet reaction: waving paw + flapping wings + happy blinks ----
// The cat artwork is a single bitmap, so the limbs are drawn as vector
// overlays on top of (paw) and behind (wings) the sprite in the same comic
// style: cream fur fill, thick ink outline and pink paw pads.

void drawFlapWing(QPainter *painter, qreal span)
{
    // Wing points outward along +x from the shoulder at the origin.
    QPainterPath wing;
    wing.moveTo(0.0, 0.0);
    wing.cubicTo(span * 0.18, -span * 0.58, span * 0.72, -span * 0.72,
                 span, -span * 0.46);
    wing.cubicTo(span * 0.94, -span * 0.30, span * 0.84, -span * 0.14,
                 span * 0.68, -span * 0.10);
    wing.cubicTo(span * 0.62, span * 0.06, span * 0.46, span * 0.10,
                 span * 0.34, span * 0.04);
    wing.cubicTo(span * 0.22, span * 0.16, span * 0.08, span * 0.10,
                 0.0, 0.0);
    wing.closeSubpath();

    QLinearGradient fill(QPointF(0.0, -span * 0.2), QPointF(span, 0.0));
    fill.setColorAt(0.0, QColor("#FFF9EE"));
    fill.setColorAt(0.55, QColor("#FFE4F0"));
    fill.setColorAt(1.0, QColor("#BFE6FF"));
    painter->setPen(QPen(ink, qMax(1.2, span * 0.055), Qt::SolidLine,
                         Qt::RoundCap, Qt::RoundJoin));
    painter->setBrush(fill);
    painter->drawPath(wing);

    painter->setPen(QPen(QColor(43, 43, 58, 110), qMax(0.8, span * 0.028),
                         Qt::SolidLine, Qt::RoundCap));
    painter->setBrush(Qt::NoBrush);
    painter->drawLine(QPointF(span * 0.22, -span * 0.12),
                      QPointF(span * 0.62, -span * 0.30));
    painter->drawLine(QPointF(span * 0.22, -span * 0.02),
                      QPointF(span * 0.52, -span * 0.10));
}

void drawWavingPaw(QPainter *painter, qreal length, qreal width,
                   bool motionArcs = true)
{
    // Arm points outward along +x from the shoulder at the origin.
    const qreal half = width * 0.5;
    QPainterPath arm;
    arm.addRoundedRect(QRectF(-width * 0.25, -half, length, width), half, half);
    painter->setPen(QPen(ink, qMax(1.3, width * 0.12), Qt::SolidLine,
                         Qt::RoundCap, Qt::RoundJoin));
    painter->setBrush(QColor("#FFF7EA"));
    painter->drawPath(arm);

    const QPointF paw(length - width * 0.18, 0.0);
    const qreal pawRadius = width * 0.72;
    painter->setPen(QPen(ink, qMax(1.3, width * 0.12), Qt::SolidLine,
                         Qt::RoundCap, Qt::RoundJoin));
    painter->setBrush(QColor("#FFF7EA"));
    painter->drawEllipse(paw, pawRadius, pawRadius);

    // Pink toe beans on the palm side of the raised paw.
    painter->setPen(Qt::NoPen);
    painter->setBrush(QColor("#FF9DBB"));
    painter->drawEllipse(paw + QPointF(pawRadius * 0.16, pawRadius * 0.10),
                         pawRadius * 0.34, pawRadius * 0.28);
    painter->drawEllipse(paw + QPointF(pawRadius * 0.48, -pawRadius * 0.36),
                         pawRadius * 0.18, pawRadius * 0.15);
    painter->drawEllipse(paw + QPointF(pawRadius * 0.60, 0.0),
                         pawRadius * 0.18, pawRadius * 0.15);
    painter->drawEllipse(paw + QPointF(pawRadius * 0.48, pawRadius * 0.36),
                         pawRadius * 0.18, pawRadius * 0.15);

    // Two little motion arcs next to the paw sell the waving.
    if (!motionArcs) {
        return;
    }
    painter->setBrush(Qt::NoBrush);
    painter->setPen(QPen(QColor(43, 43, 58, 170), qMax(1.0, width * 0.09),
                         Qt::SolidLine, Qt::RoundCap));
    const QPointF tip(paw.x() + pawRadius + width * 0.35, 0.0);
    const qreal arc = pawRadius * 1.7;
    painter->drawArc(QRectF(tip.x() - arc, -arc, arc * 2.0, arc * 2.0),
                     -30 * 16, 38 * 16);
    painter->drawArc(QRectF(tip.x() - arc * 1.35, -arc * 1.3,
                           arc * 2.7, arc * 2.6),
                     -26 * 16, 32 * 16);
}

void drawWalkFoot(QPainter *painter, qreal width, qreal height)
{
    // Chubby little pod-shaped foot, centred at the origin. Drawn behind the
    // sprite so the part peeking out under the body reads as a stepping paw.
    const qreal corner = height * 0.46;
    QPainterPath foot;
    foot.addRoundedRect(QRectF(-width / 2.0, -height / 2.0, width, height),
                        corner, corner);
    painter->setPen(QPen(ink, qMax(1.3, width * 0.13), Qt::SolidLine,
                         Qt::RoundCap, Qt::RoundJoin));
    painter->setBrush(QColor("#FFF7EA"));
    painter->drawPath(foot);

    painter->setPen(Qt::NoPen);
    painter->setBrush(QColor("#FF9DBB"));
    painter->drawEllipse(QPointF(0.0, height * 0.16),
                         width * 0.16, height * 0.14);
}

struct BallPose
{
    qreal offsetX = 0.0;
    qreal offsetY = 0.0;
    qreal angle = 0.0;
    qreal scaleX = 1.0;
    qreal scaleY = 1.0;
    bool flipX = false;
    qreal shadowScale = 1.0;
};

BallPose poseFromState(const BallRenderState &state)
{
    BallPose pose;
    const double now = state.idleTime;

    // Always-on breathing and gentle sway so the idle cat never looks frozen.
    const double breath = qSin(2.0 * kPi * now / 3.4);
    pose.scaleY *= 1.0 + 0.012 * breath;
    pose.scaleX *= 1.0 - 0.008 * breath;
    pose.angle += 0.8 * qSin(2.0 * kPi * now / 5.3);

    // Attention: lean slightly toward the cursor / hovered radial badge.
    pose.angle += 5.0 * state.lookX;
    pose.offsetX += 2.8 * state.lookX;
    pose.offsetY += 1.4 * state.lookY;

    // Being dragged: stretch upward and tilt with horizontal velocity.
    if (state.lift > 0.001) {
        pose.scaleY *= 1.0 + 0.07 * state.lift;
        pose.scaleX *= 1.0 - 0.035 * state.lift;
        pose.angle += 10.0 * state.dragVX * state.lift;
        pose.offsetY += -2.0 * state.lift;
    }

    // Spring bounce / landing squash driven by FloatingBall.
    pose.offsetY += state.bounceY;
    pose.scaleY *= 1.0 - state.squash;
    pose.scaleX *= 1.0 + 0.5 * state.squash;

    if (state.walkBlend > 0.001 && state.animation != BallAnimation::Walk) {
        // Subtle step bob and tilt while gliding horizontally, so the body
        // moves with the swinging arms and stepping feet instead of sliding.
        const double wb = state.walkBlend;
        const double step = qSin(state.walkPhase);
        const double bob = qAbs(step);
        pose.offsetY += wb * -1.6 * bob;
        pose.angle += wb * (1.6 * step + 1.1 * state.walkDir);
        pose.scaleY *= 1.0 + wb * 0.012 * bob;
    }

    const double dur = animationSeconds(state.animation);
    const double t = state.animationTime;
    const double p = qBound(0.0, t / dur, 1.0);

    switch (state.animation) {
    case BallAnimation::Walk: {
        const double env = windowEnv(p, 0.08, 0.88);
        const double cyc = t * 2.7;
        const double step = qSin(2.0 * kPi * cyc);
        pose.flipX = state.walkDir < 0.0;
        pose.angle += env * 7.5 * step;
        pose.offsetY += env * -4.0 * qAbs(step);
        pose.scaleY *= 1.0 + env * 0.035 * qAbs(step);
        break;
    }
    case BallAnimation::Dance: {
        const double env = windowEnv(p, 0.06, 0.84);
        const double beat = t * 2.1;
        const double side = qSin(kPi * beat);
        const double hop = qAbs(qSin(kPi * beat));
        pose.offsetX += env * 8.0 * side;
        pose.offsetY += env * -6.5 * hop;
        pose.angle += env * 10.0 * side;
        pose.scaleY *= 1.0 + env * (0.07 * hop - 0.04 * (1.0 - hop));
        pose.scaleX *= 1.0 - env * (0.05 * hop - 0.03 * (1.0 - hop));
        break;
    }
    case BallAnimation::PlayBall: {
        const double env = windowEnv(p, 0.05, 0.88);
        const double swing = qSin(2.0 * kPi * t / 1.7);
        pose.offsetX += env * (9.0 + 5.0 * swing);
        pose.offsetY += env * -4.0 * qAbs(swing);
        pose.angle += env * 6.5 * swing;
        pose.scaleY *= 1.0 + env * 0.035 * qSin(2.0 * kPi * t / 0.85 + 1.2);
        break;
    }
    case BallAnimation::Roll: {
        const double spin = qBound(0.0, (p - 0.10) / 0.78, 1.0);
        const double env = windowEnv(p, 0.08, 0.86);
        pose.angle += 720.0 * easeInOutCubic(spin);
        pose.offsetX += env * 24.0 * qSin(2.0 * kPi * p);
        const double antic = smoothStep(qBound(0.0, p / 0.09, 1.0))
                             * (1.0 - smoothStep(qBound(0.0, (p - 0.05) / 0.07, 1.0)));
        const double land = smoothStep(qBound(0.0, (p - 0.86) / 0.05, 1.0))
                            * (1.0 - smoothStep(qBound(0.0, (p - 0.93) / 0.07, 1.0)));
        const double sq = 0.14 * antic + 0.13 * land;
        pose.scaleY *= 1.0 - sq;
        pose.scaleX *= 1.0 + 0.55 * sq;
        break;
    }
    case BallAnimation::Greet: {
        const double env = windowEnv(p, 0.08, 0.84);
        const double bounce = qAbs(qSin(kPi * t / 0.5));
        pose.offsetY += env * -5.0 * bounce;
        pose.angle += env * 3.2 * qSin(2.0 * kPi * t / 0.72);
        pose.scaleY *= 1.0 + env * 0.025 * bounce;
        pose.scaleX *= 1.0 - env * 0.012 * bounce;
        break;
    }
    case BallAnimation::None:
    default:
        break;
    }

    // Shadow shrinks / fades when the cat is lifted off the ground.
    const qreal liftGap = qMax(0.0, -pose.offsetY);
    pose.shadowScale = qBound(0.45, 1.0 - liftGap / 60.0, 1.0)
                       * (1.0 - 0.45 * state.lift);
    return pose;
}

// Classic 32bpp DIB frame (BITMAPINFOHEADER + BGRA pixels + 1bpp mask), the
// format Windows shells expect for icon sizes below 256.
QByteArray dibFrame(const QImage &source)
{
    const int width = source.width();
    const int height = source.height();
    const QImage image = source.convertToFormat(QImage::Format_ARGB32);

    QByteArray block;
    QDataStream stream(&block, QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream << quint32(40)                 // biSize
           << qint32(width)               // biWidth
           << qint32(height * 2)          // biHeight: XOR + AND masks
           << quint16(1)                  // biPlanes
           << quint16(32)                 // biBitCount
           << quint32(0)                  // biCompression (BI_RGB)
           << quint32(width * height * 4) // biSizeImage
           << qint32(0) << qint32(0)      // resolution
           << quint32(0) << quint32(0);   // palette

    // XOR bitmap, bottom-up BGRA rows.
    for (int y = height - 1; y >= 0; --y) {
        const QRgb *row = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x = 0; x < width; ++x) {
            const QRgb pixel = row[x];
            block.append(char(qBlue(pixel)));
            block.append(char(qGreen(pixel)));
            block.append(char(qRed(pixel)));
            block.append(char(qAlpha(pixel)));
        }
    }

    // AND mask: zeroed, alpha channel already carries transparency.
    const int maskStride = ((width + 31) / 32) * 4;
    block.append(QByteArray(maskStride * height, '\0'));
    return block;
}

// Bounding box of the pixels that are actually visible. The ball artwork has
// generous transparent padding baked into it, which otherwise shrinks the cat
// twice (once in the PNG, once in renderBall's 0.74 margin).
QRect contentBounds(const QImage &source)
{
    const QImage image = source.convertToFormat(QImage::Format_ARGB32);
    int minX = image.width();
    int minY = image.height();
    int maxX = -1;
    int maxY = -1;
    for (int y = 0; y < image.height(); ++y) {
        const QRgb *row = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            if (qAlpha(row[x]) <= 16) {
                continue;
            }
            minX = qMin(minX, x);
            maxX = qMax(maxX, x);
            minY = qMin(minY, y);
            maxY = qMax(maxY, y);
        }
    }
    if (maxX < 0) {
        return QRect();
    }
    return QRect(minX, minY, maxX - minX + 1, maxY - minY + 1);
}
}

QPixmap IconFactory::makeIcon(int size)
{
    return render(size, BallRenderState());
}

QIcon IconFactory::makeTrayIcon()
{
    // Windows asks the tray for ~16 px (20 px on some DPI settings) and Qt
    // scales whatever pixmap it is given. Cropping to the visible pixels at
    // high resolution and publishing one pixmap per requested size keeps the
    // cat as large and as sharp as the neighbouring tray icons.
    constexpr int kRenderSize = 512;
    constexpr double kFill = 0.90;   // share of the tray slot the cat occupies

    const QPixmap big = render(kRenderSize, BallRenderState());
    const QRect bounds = contentBounds(big.toImage());
    const QPixmap art = bounds.isEmpty() ? big : big.copy(bounds);

    QIcon icon;
    static const QList<int> sizes = {16, 20, 24, 32, 40, 48, 64, 128, 256};
    for (int size : sizes) {
        QPixmap frame(size, size);
        frame.fill(Qt::transparent);
        const int inner = qMax(1, qRound(size * kFill));
        const QPixmap scaled = art.scaled(inner, inner, Qt::KeepAspectRatio,
                                          Qt::SmoothTransformation);
        QPainter painter(&frame);
        painter.drawPixmap(QPointF((size - scaled.width()) / 2.0,
                                   (size - scaled.height()) / 2.0), scaled);
        painter.end();
        icon.addPixmap(frame);
    }
    return icon;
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

void IconFactory::renderBall(QPainter *painter, const QRectF &rect,
                             const BallRenderState &state)
{
    if (!painter || rect.isEmpty()) {
        return;
    }

    const QPointF center = rect.center();
    const qreal outline = qMax(2.4, rect.width() * 0.022);
    const qreal scale = 1.0 + 0.06 * state.hover - 0.10 * state.pressed;
    const qreal diameter = qMin(rect.width(), rect.height()) * 0.74 * scale;
    const qreal radius = diameter / 2.0;

    // Click ripple: a simple expanding ink ring, like a comic "pop".
    for (double age : state.ripples) {
        if (age < 0.0 || age > 0.60) {
            continue;
        }
        const qreal rippleRadius = radius + age * 74.0;
        const int alpha = qRound(190.0 * (1.0 - age / 0.60));
        painter->setPen(QPen(QColor(ink.red(), ink.green(), ink.blue(), alpha),
                             outline * 0.75, Qt::SolidLine, Qt::RoundCap));
        painter->setBrush(Qt::NoBrush);
        painter->drawEllipse(center, rippleRadius, rippleRadius);
    }

    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setRenderHint(QPainter::SmoothPixmapTransform, true);

    const BallPose pose = poseFromState(state);
    const int pixels = qMax(1, qRound(diameter));

    // Soft ground shadow keeps the cat anchored and sells the height changes.
    if (pose.shadowScale > 0.2) {
        painter->save();
        painter->setPen(Qt::NoPen);
        painter->setBrush(QColor(80, 45, 25, qRound(46 * pose.shadowScale)));
        painter->drawEllipse(QPointF(center.x() + pose.offsetX * 0.5,
                                     center.y() + 37.0),
                             27.0 * pose.shadowScale, 6.5 * pose.shadowScale);
        painter->restore();
    }

    const bool transformed = state.animation != BallAnimation::None
        || state.lift > 0.002 || state.blink > 0.01
        || state.walkBlend > 0.002
        || qAbs(state.squash) > 0.002 || qAbs(state.bounceY) > 0.05
        || qAbs(pose.angle) > 0.02 || qAbs(pose.offsetX) > 0.02
        || qAbs(pose.offsetY) > 0.02
        || qAbs(pose.scaleX - 1.0) > 0.0015 || qAbs(pose.scaleY - 1.0) > 0.0015
        || pose.flipX;

    const QPixmap art = scaledBall(transformed ? pixels * 2 : pixels);
    if (art.isNull()) {
        // Artwork missing: keep the widget visible instead of drawing nothing.
        painter->setPen(QPen(ink, outline));
        painter->setBrush(QColor("#FFD447"));
        painter->drawEllipse(center, radius, radius);
        return;
    }

    painter->save();
    painter->translate(center.x() + pose.offsetX, center.y() + pose.offsetY);
    if (transformed) {
        // 2x supersampled sprite rotated / scaled down by the painter.
        painter->rotate(pose.angle);
        painter->scale((pose.flipX ? -1.0 : 1.0) * pose.scaleX, pose.scaleY);

        const double gt = state.animationTime;
        const double gp = qBound(0.0, gt / kGreetDuration, 1.0);
        const double greetEnv = state.animation == BallAnimation::Greet
                                    ? windowEnv(gp, 0.08, 0.84)
                                    : 0.0;

        // Walking limbs: driven by the continuous horizontal-motion blend,
        // and also by the one-shot Walk performance even while the ball rests.
        double limbEnv = 0.0;
        double limbPhase = state.walkPhase;
        if (state.animation == BallAnimation::Walk) {
            const double wp = qBound(0.0, state.animationTime / kWalkDuration, 1.0);
            limbEnv = windowEnv(wp, 0.08, 0.88);
            limbPhase = 2.0 * kPi * 2.7 * state.animationTime;
        }
        if (state.animation != BallAnimation::Greet && state.walkBlend > limbEnv) {
            limbEnv = state.walkBlend;
            limbPhase = state.walkPhase;
        }
        const double limbStep = qSin(limbPhase);
        const double stepDir = state.walkDir >= 0.0 ? 1.0 : -1.0;

        // Wings sit behind the cat so only the flapping tips show around the
        // body silhouette.
        if (greetEnv > 0.01) {
            const double flap = qSin(2.0 * kPi * gt / 0.42);
            const qreal wingSpan = pixels * 0.46;
            painter->save();
            painter->setOpacity(greetEnv * 0.95);
            painter->save();
            painter->translate(pixels * 0.26, -pixels * 0.02);
            painter->rotate(-16.0 + 18.0 * flap);
            drawFlapWing(painter, wingSpan);
            painter->restore();
            painter->save();
            painter->translate(-pixels * 0.26, -pixels * 0.02);
            painter->scale(-1.0, 1.0);
            painter->rotate(-16.0 + 18.0 * flap);
            drawFlapWing(painter, wingSpan);
            painter->restore();
            painter->restore();
        }

        // Stepping feet sit behind the sprite and alternate up/down and
        // forward/back so they peek out under the belly as the cat walks.
        if (limbEnv > 0.01) {
            const qreal footW = pixels * 0.14;
            const qreal footH = pixels * 0.105;
            painter->save();
            painter->setOpacity(limbEnv);
            for (int side = -1; side <= 1; side += 2) {
                const double sideStep = side < 0 ? limbStep : -limbStep;
                const double lift = qMax(0.0, sideStep);
                const qreal fx = side * pixels * 0.105
                                 + stepDir * pixels * 0.022 * sideStep;
                const qreal fy = pixels * 0.325 - pixels * 0.026 * lift;
                painter->save();
                painter->translate(fx, fy);
                painter->rotate(side * 9.0 * lift);
                drawWalkFoot(painter, footW, footH);
                painter->restore();
            }
            painter->restore();
        }

        const QRectF local(-pixels / 2.0, -pixels / 2.0, pixels, pixels);
        painter->drawPixmap(local, art, QRectF(art.rect()));

        // Waving paw in front, attached at the right side of the body so the
        // arm stays clear of the face.
        if (greetEnv > 0.01) {
            const double wave = qSin(2.0 * kPi * gt / 0.36);
            painter->save();
            painter->setOpacity(greetEnv);
            painter->translate(pixels * 0.27, pixels * 0.08);
            painter->rotate(-52.0 + 18.0 * wave);
            drawWavingPaw(painter, pixels * 0.28, pixels * 0.105);
            painter->restore();
        }

        // Walking arms swing opposite each other at the sides of the body.
        if (limbEnv > 0.01) {
            const qreal armLength = pixels * 0.165;
            const qreal armWidth = pixels * 0.082;
            const qreal swing = 28.0 * limbStep;
            painter->save();
            painter->setOpacity(limbEnv);

            painter->save();
            painter->translate(pixels * 0.235, pixels * 0.115);
            painter->rotate(58.0 - swing);
            drawWavingPaw(painter, armLength, armWidth, false);
            painter->restore();

            painter->save();
            painter->translate(-pixels * 0.235, pixels * 0.115);
            painter->scale(-1.0, 1.0);
            painter->rotate(58.0 + swing);
            drawWavingPaw(painter, armLength, armWidth, false);
            painter->restore();

            painter->restore();
        }
    } else {
        painter->drawPixmap(QPointF(-pixels / 2.0, -pixels / 2.0), art);
    }

    // Greet adds two happy blinks on top of any idle blink in progress.
    double blink = state.blink;
    if (state.animation == BallAnimation::Greet) {
        const auto pulse = [](double tt, double start) {
            const double span = 0.16;
            const double d = tt - start;
            if (d < 0.0 || d > span) {
                return 0.0;
            }
            const double k = d / span;
            return k < 0.42 ? k / 0.42 : (1.0 - k) / 0.58;
        };
        blink = qMax(blink, qMax(pulse(state.animationTime, 0.12),
                                 pulse(state.animationTime, 0.74)));
    }
    drawBlink(painter, pixels, blink);
    painter->restore();

    // ---- Animation-specific vector effects (crisp at any size) ----
    const double t = state.animationTime;
    if (state.animation == BallAnimation::Dance) {
        const double p = qBound(0.0, t / kDanceDuration, 1.0);
        const double env = windowEnv(p, 0.08, 0.80);
        painter->save();
        painter->translate(center);
        painter->setOpacity(env);
        static const QColor colors[5] = {
            QColor("#FFD54A"), QColor("#FF8FB5"), QColor("#8FD8FF"),
            QColor("#FFB86B"), QColor("#C4A8FF")
        };
        for (int i = 0; i < 5; ++i) {
            const qreal angle = t * 2.0 + i * 2.0 * kPi / 5.0;
            const qreal dist = 43.0 + 4.0 * qSin(t * 4.0 + i * 1.7);
            const qreal x = qCos(angle) * dist;
            const qreal y = qSin(angle) * dist * 0.9 - 4.0;
            const qreal size = 4.5 + 2.5 * qSin(t * 6.0 + i);
            QColor color = colors[i];
            color.setAlpha(qBound(60, qRound(130 + 110 * qAbs(qSin(t * 3.0 + i))), 255));
            drawSparkle(painter, x, y, size, color, t * 1.5 + i);
        }
        static const QColor noteColors[3] = {
            QColor("#FF8FB5"), QColor("#8FD8FF"), QColor("#FFD54A")
        };
        for (int i = 0; i < 3; ++i) {
            const double ph = std::fmod(t * 0.55 + i * 0.33, 1.0);
            const qreal nx = (i == 0 ? -34.0 : (i == 1 ? 34.0 : -17.0))
                             + 4.0 * qSin(ph * 6.0 + i);
            const qreal ny = 24.0 - ph * 70.0;
            const int alpha = qRound(235.0 * qSin(kPi * ph));
            drawNote(painter, nx, ny, 6.0, noteColors[i],
                     10.0 * qSin(ph * 6.0 + i), alpha);
        }
        painter->restore();
    } else if (state.animation == BallAnimation::Roll) {
        const double p = qBound(0.0, t / kRollDuration, 1.0);
        const int fade = qRound(170.0 * windowEnv(p, 0.08, 0.86));
        painter->save();
        painter->translate(center);
        for (int i = 0; i < 3; ++i) {
            const qreal angle = t * 3.0 + i * 2.0 * kPi / 3.0;
            const qreal x = qCos(angle) * 46.0;
            const qreal y = qSin(angle) * 40.0;
            QColor color = (i == 0) ? QColor("#FFD54A")
                                    : (i == 1 ? QColor("#FF9DBB") : QColor("#9ADCFF"));
            color.setAlpha(qBound(0, fade, 255));
            drawSparkle(painter, x, y, 4.2, color, angle);
        }
        painter->restore();
    } else if (state.animation == BallAnimation::PlayBall) {
        // A little toy ball bounces up and down beside the cat.
        const qreal ballX = 30.0 + 11.0 * qSin(2.0 * kPi * 0.8 * t);
        const qreal ballY = 33.0 - 60.0 * qAbs(qSin(kPi * t / 0.85));
        const qreal shadowScale = qBound(0.45, 1.0 - (33.0 - ballY) / 75.0, 1.0);
        painter->save();
        painter->translate(center);
        drawToyBall(painter, ballX, ballY, 9.0, t * 210.0, shadowScale);
        painter->restore();
    }

    // ---- Interactive particles (hearts, sparkles, notes, dust) ----
    if (!state.particles.isEmpty()) {
        static const QColor heartColors[3] = {
            QColor("#FF8FB5"), QColor("#FF6F9C"), QColor("#FFA6C4")
        };
        static const QColor sparkleColors[5] = {
            QColor("#FFD54A"), QColor("#FF8FB5"), QColor("#8FD8FF"),
            QColor("#FFB86B"), QColor("#C4A8FF")
        };
        static const QColor noteColors[3] = {
            QColor("#FF8FB5"), QColor("#7FCBFF"), QColor("#FFC93C")
        };
        painter->save();
        painter->translate(center);
        for (const FxParticle &pt : state.particles) {
            if (pt.age < 0.0 || pt.life <= 0.0 || pt.age >= pt.life) {
                continue;
            }
            const qreal k = pt.age / pt.life;
            switch (pt.kind) {
            case 0: {
                const int alpha = qRound(255.0 * (1.0 - k * k));
                drawHeart(painter, pt.x, pt.y, pt.size, heartColors[pt.color % 3],
                          pt.rot + 14.0 * qSin(pt.age * 4.0 + pt.color), alpha);
                break;
            }
            case 1: {
                const int alpha = qRound(255.0 * qSin(kPi * k));
                const qreal radius = pt.size * (0.65 + 0.5 * qSin(kPi * k));
                QColor color = sparkleColors[pt.color % 5];
                color.setAlpha(qBound(0, alpha, 255));
                drawSparkle(painter, pt.x, pt.y, radius, color,
                            pt.rot + pt.age * 2.2);
                break;
            }
            case 2: {
                const int alpha = qRound(240.0 * (1.0 - k));
                drawNote(painter, pt.x + 4.0 * qSin(pt.age * 4.0 + pt.rot), pt.y,
                         pt.size, noteColors[pt.color % 3],
                         10.0 * qSin(pt.age * 4.0 + pt.rot), alpha);
                break;
            }
            case 3: {
                const int alpha = qRound(150.0 * (1.0 - k));
                painter->setPen(Qt::NoPen);
                painter->setBrush(QColor(176, 148, 124, alpha));
                const qreal r = pt.size * (0.6 + k * 0.9);
                painter->drawEllipse(QPointF(pt.x - r * 0.8, pt.y + r * 0.15),
                                     r * 0.55, r * 0.42);
                painter->drawEllipse(QPointF(pt.x, pt.y - r * 0.1),
                                     r * 0.75, r * 0.55);
                painter->drawEllipse(QPointF(pt.x + r * 0.85, pt.y + r * 0.15),
                                     r * 0.5, r * 0.4);
                break;
            }
            default:
                break;
            }
        }
        painter->restore();
    }
}

double IconFactory::animationDuration(BallAnimation animation)
{
    return animationSeconds(animation);
}

void IconFactory::drawBadge(QPainter *painter, const QString &iconPath,
                            const QRectF &target)
{
    if (!painter || target.isEmpty()) {
        return;
    }

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setRenderHint(QPainter::SmoothPixmapTransform, true);

    QSvgRenderer *renderer = badgeRenderer(iconPath);
    if (renderer) {
        renderer->render(painter, target);
    } else {
        // Missing user icon: keep the badge visible so the menu stays usable.
        painter->setPen(QPen(ink, 1.6, Qt::SolidLine, Qt::RoundCap));
        painter->setBrush(QColor(255, 248, 225));
        painter->drawEllipse(target.adjusted(2.0, 2.0, -2.0, -2.0));
        painter->setPen(Qt::NoPen);
        painter->setBrush(ink);
        painter->drawEllipse(target.center(), 2.2, 2.2);
    }
    painter->restore();
}

bool IconFactory::saveIco(const QString &path)
{
    const QList<int> sizes = {16, 24, 32, 48, 64, 128, 256};

    QVector<QByteArray> frames;
    for (int size : sizes) {
        const QImage image = render(size, BallRenderState()).toImage();

        if (size >= 256) {
            // PNG keeps the largest frame compact; only 256 px may legally use it.
            QByteArray encoded;
            QBuffer buffer(&encoded);
            buffer.open(QIODevice::WriteOnly);
            if (!image.save(&buffer, "PNG")) {
                return false;
            }
            frames.append(encoded);
        } else {
            frames.append(dibFrame(image));
        }
    }

    QByteArray data;
    QDataStream stream(&data, QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream << quint16(0) << quint16(1) << quint16(sizes.size());

    quint32 offset = 6 + 16 * quint32(sizes.size());
    for (int i = 0; i < sizes.size(); ++i) {
        // 256 px is encoded as 0 in the ICONDIRENTRY.
        const quint8 dimension = quint8(sizes.at(i) >= 256 ? 0 : sizes.at(i));
        stream << dimension << dimension << quint8(0) << quint8(0)
               << quint16(1) << quint16(32)
               << quint32(frames.at(i).size()) << offset;
        offset += quint32(frames.at(i).size());
    }
    for (const QByteArray &frame : frames) {
        data.append(frame);
    }

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    return file.write(data) == data.size();
}
