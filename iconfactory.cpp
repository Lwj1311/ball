#include "iconfactory.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDataStream>
#include <QFile>
#include <QImage>
#include <QHash>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QRadialGradient>
#include <QRectF>
#include <QSvgRenderer>
#include <QVector>
#include <QtMath>

namespace {
constexpr double kPi = 3.14159265358979323846;

// Durations (seconds) for the one-shot ball animations.
constexpr double kWalkDuration = 3.6;
constexpr double kDanceDuration = 4.0;
constexpr double kPlayBallDuration = 4.0;
constexpr double kRollDuration = 2.8;
const QColor ink(43, 43, 58);
constexpr int kBadgeCount = 11;

const char *badgeFiles[kBadgeCount] = {
    "icons/explorer.svg", "icons/notepad.svg", "icons/calculator.svg",
    "icons/taskmanager.svg", "icons/desktop.svg", "icons/lock.svg",
    "icons/pintop.svg", "icons/opacity.svg", "icons/reset.svg",
    "icons/about.svg", "icons/power.svg"
};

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

QSvgRenderer *badgeRenderer(int index)
{
    static QVector<QSvgRenderer *> renderers;
    if (renderers.isEmpty()) {
        renderers.resize(kBadgeCount);
        for (int i = 0; i < kBadgeCount; ++i) {
            renderers[i] = new QSvgRenderer(
                assetPath(QString::fromLatin1(badgeFiles[i])));
        }
    }
    if (index < 0 || index >= kBadgeCount) {
        return nullptr;
    }
    QSvgRenderer *renderer = renderers.at(index);
    return (renderer && renderer->isValid()) ? renderer : nullptr;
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
void drawToyBall(QPainter *painter, qreal x, qreal y, qreal radius)
{
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    // Ground shadow.
    painter->setPen(Qt::NoPen);
    painter->setBrush(QColor(107, 62, 30, 46));
    painter->drawEllipse(QPointF(x, 34.0), radius * 1.05, radius * 0.32);

    // Body.
    QRadialGradient grad(QPointF(x - radius * 0.35, y - radius * 0.4),
                         radius * 1.7);
    grad.setColorAt(0.0, QColor("#FFF3C4"));
    grad.setColorAt(0.45, QColor("#FF9DBB"));
    grad.setColorAt(1.0, QColor("#FF6F9C"));
    painter->setBrush(grad);
    painter->setPen(QPen(QColor("#6B3E1E"), 2.4));
    painter->drawEllipse(QPointF(x, y), radius, radius);

    // White stripes, clipped to the ball.
    QPainterPath clip;
    clip.addEllipse(QPointF(x, y), radius - 1.0, radius - 1.0);
    painter->setClipPath(clip);
    painter->setPen(QPen(QColor(255, 255, 255, 220), radius * 0.30));
    painter->drawArc(QRectF(x - radius * 1.25, y - radius * 0.95,
                            radius * 2.5, radius * 1.9),
                     205 * 16, 130 * 16);
    painter->setPen(QPen(QColor(255, 255, 255, 200), radius * 0.22));
    painter->drawArc(QRectF(x - radius * 0.7, y - radius * 1.4,
                            radius * 1.4, radius * 2.8),
                     20 * 16, 140 * 16);
    painter->setClipping(false);

    // Highlight.
    painter->setPen(Qt::NoPen);
    painter->setBrush(QColor(255, 255, 255, 210));
    painter->drawEllipse(QPointF(x - radius * 0.38, y - radius * 0.42),
                         radius * 0.22, radius * 0.15);

    painter->setPen(QPen(QColor("#6B3E1E"), 2.4));
    painter->setBrush(Qt::NoBrush);
    painter->drawEllipse(QPointF(x, y), radius, radius);
    painter->restore();
}

struct AnimationPose
{
    qreal offsetX = 0.0;
    qreal offsetY = 0.0;
    qreal angle = 0.0;
    qreal scaleX = 1.0;
    qreal scaleY = 1.0;
    bool flipX = false;
};

AnimationPose poseFor(BallAnimation animation, double t)
{
    AnimationPose pose;
    switch (animation) {
    case BallAnimation::Walk: {
        // Waddle to the right, then waddle back to the left.
        const double p = qBound(0.0, t / kWalkDuration, 1.0);
        pose.offsetX = 26.0 * qSin(2.0 * kPi * p);
        pose.flipX = qCos(2.0 * kPi * p) < 0.0;
        const double step = qSin(2.0 * kPi * 3.0 * p);
        pose.offsetY = -3.0 * qAbs(step);
        pose.angle = 7.0 * step;
        pose.scaleY = 1.0 + 0.03 * qAbs(step);
        break;
    }
    case BallAnimation::Dance: {
        const double beat = qSin(2.0 * kPi * 2.2 * t);
        pose.offsetX = 7.0 * qSin(2.0 * kPi * 1.1 * t);
        pose.offsetY = -5.0 * qAbs(qSin(2.0 * kPi * 2.2 * t));
        pose.angle = 11.0 * qSin(2.0 * kPi * 1.1 * t);
        pose.scaleX = 1.0 - 0.05 * beat;
        pose.scaleY = 1.0 + 0.06 * beat;
        break;
    }
    case BallAnimation::PlayBall: {
        const double swing = qSin(2.0 * kPi * 0.9 * t);
        pose.offsetX = 10.0 + 4.0 * swing;
        pose.offsetY = -4.0 * qAbs(qSin(2.0 * kPi * 1.8 * t));
        pose.angle = 6.0 * swing;
        pose.scaleY = 1.0 - 0.04 * qCos(2.0 * kPi * 2.0 * t);
        break;
    }
    case BallAnimation::Roll: {
        const double p = qBound(0.0, t / kRollDuration, 1.0);
        pose.angle = 720.0 * p;
        pose.offsetX = 24.0 * qSin(2.0 * kPi * p);
        pose.offsetY = -2.0 * qAbs(qSin(2.0 * kPi * 2.0 * p));
        pose.scaleX = 0.97;
        pose.scaleY = 1.03;
        break;
    }
    case BallAnimation::None:
    default:
        break;
    }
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
}

QPixmap IconFactory::makeIcon(int size)
{
    return render(size, BallRenderState());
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

    const int pixels = qMax(1, qRound(diameter));
    const bool animated = state.animation != BallAnimation::None;

    if (animated) {
        // Supersampled (2x) sprite is rotated / scaled down by the painter,
        // which keeps the animated frames noticeably crisper than rotating a
        // display-sized bitmap.
        const AnimationPose pose = poseFor(state.animation, state.animationTime);
        const QPixmap art = scaledBall(pixels * 2);
        if (art.isNull()) {
            painter->setPen(QPen(ink, outline));
            painter->setBrush(QColor("#FFD447"));
            painter->drawEllipse(center, radius, radius);
            return;
        }

        painter->save();
        painter->translate(center.x() + pose.offsetX, center.y() + pose.offsetY);
        painter->rotate(pose.angle);
        painter->scale((pose.flipX ? -1.0 : 1.0) * pose.scaleX, pose.scaleY);
        const QRectF local(-pixels / 2.0, -pixels / 2.0, pixels, pixels);
        painter->drawPixmap(local, art, QRectF(art.rect()));
        painter->restore();
    } else {
        // Draw the pre-scaled ball 1:1 (integer pixel size) instead of letting
        // QPainter resample a large bitmap down on every frame.
        const QPixmap art = scaledBall(pixels);
        if (art.isNull()) {
            // Artwork missing: keep the widget visible instead of drawing nothing.
            painter->setPen(QPen(ink, outline));
            painter->setBrush(QColor("#FFD447"));
            painter->drawEllipse(center, radius, radius);
            return;
        }
        const QRectF target(center.x() - pixels / 2.0, center.y() - pixels / 2.0,
                            pixels, pixels);
        painter->drawPixmap(target.topLeft(), art);
    }

    // Decorative vector effects for the animations (crisp at any size).
    const double t = state.animationTime;
    if (state.animation == BallAnimation::Dance) {
        static const QColor colors[5] = {
            QColor("#FFD54A"), QColor("#FF8FB5"), QColor("#8FD8FF"),
            QColor("#FFB86B"), QColor("#C4A8FF")
        };
        painter->save();
        painter->translate(center);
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
        painter->restore();
    } else if (state.animation == BallAnimation::Roll) {
        const double p = qBound(0.0, t / kRollDuration, 1.0);
        const int fade = qRound(170.0 * qSin(kPi * p));
        painter->save();
        painter->translate(center);
        for (int i = 0; i < 3; ++i) {
            const qreal angle = t * 3.0 + i * 2.0 * kPi / 3.0;
            const qreal x = qCos(angle) * 46.0;
            const qreal y = qSin(angle) * 40.0;
            QColor color = (i == 0) ? QColor("#FFD54A") : (i == 1 ? QColor("#FF9DBB") : QColor("#9ADCFF"));
            color.setAlpha(qBound(0, fade, 255));
            drawSparkle(painter, x, y, 4.2, color, angle);
        }
        painter->restore();
    } else if (state.animation == BallAnimation::PlayBall) {
        // A little toy ball bounces up and down beside the cat.
        const qreal ballX = 30.0 + 11.0 * qSin(2.0 * kPi * 0.8 * t);
        const qreal ballY = 30.0 - 58.0 * qAbs(qSin(kPi * 2.0 * t));
        painter->save();
        painter->translate(center);
        drawToyBall(painter, ballX, ballY, 9.5);
        painter->restore();
    }
}

double IconFactory::animationDuration(BallAnimation animation)
{
    switch (animation) {
    case BallAnimation::Walk: return kWalkDuration;
    case BallAnimation::Dance: return kDanceDuration;
    case BallAnimation::PlayBall: return kPlayBallDuration;
    case BallAnimation::Roll: return kRollDuration;
    case BallAnimation::None:
    default: return 0.0;
    }
}

void IconFactory::drawBadge(QPainter *painter, int index, const QRectF &target)
{
    if (!painter || target.isEmpty()) {
        return;
    }
    QSvgRenderer *renderer = badgeRenderer(index);
    if (!renderer) {
        return;
    }

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setRenderHint(QPainter::SmoothPixmapTransform, true);
    renderer->render(painter, target);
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
