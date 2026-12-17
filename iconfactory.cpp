#include "iconfactory.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDataStream>
#include <QFile>
#include <QImage>
#include <QHash>
#include <QPainter>
#include <QPen>
#include <QRectF>
#include <QSvgRenderer>
#include <QVector>

namespace {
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

    // Draw the pre-scaled ball 1:1 (integer pixel size) instead of letting
    // QPainter resample a 512px bitmap down to ~80px on every frame.
    const int pixels = qMax(1, qRound(diameter));
    const QPixmap art = scaledBall(pixels);
    const QRectF target(center.x() - pixels / 2.0, center.y() - pixels / 2.0,
                        pixels, pixels);
    if (art.isNull()) {
        // Artwork missing: keep the widget visible instead of drawing nothing.
        painter->setPen(QPen(ink, outline));
        painter->setBrush(QColor("#FFD447"));
        painter->drawEllipse(center, radius, radius);
        return;
    }

    painter->drawPixmap(target.topLeft(), art);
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
