#include "comicmenu.h"

#include <QLinearGradient>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QtMath>

namespace {
const QColor ink(43, 43, 58);
constexpr double kPi = 3.14159265358979323846;
constexpr qreal kRadius = 18.0;

// Four-point sparkle matching the dance / roll effects of the cat.
void drawSparkle(QPainter *painter, qreal x, qreal y, qreal radius,
                 const QColor &color, qreal rotation = 0.0)
{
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

const char *const kStyleSheet = R"(
QMenu {
    background: transparent;
    border: none;
    padding: 8px 6px;
    font-family: "Microsoft YaHei UI", "Microsoft YaHei", "Segoe UI";
    font-size: 10pt;
    font-weight: 700;
    color: #2B2B3A;
}
QMenu::item {
    padding: 7px 22px 7px 40px;
    margin: 2px 0px;
    border-radius: 11px;
    border: 2px solid transparent;
    background-color: transparent;
}
QMenu::item:selected {
    background-color: qlineargradient(x1:0, y1:0, x2:0, y2:1,
                                      stop:0 #FFE793, stop:1 #FFC94D);
    border: 2px solid #2B2B3A;
    color: #2B2B3A;
}
QMenu::item:disabled {
    color: #A9A5B0;
}
QMenu::separator {
    height: 2px;
    margin: 6px 14px;
    background-color: rgba(43, 43, 58, 55);
    border-radius: 1px;
}
QMenu::indicator {
    width: 16px;
    height: 16px;
    margin-left: 10px;
    border-radius: 10px;
    border: 2px solid #2B2B3A;
    background: qradialgradient(cx:0.5, cy:0.5, radius:0.6, fx:0.35, fy:0.35,
                                stop:0 #FFFFFF, stop:1 #FFF1D8);
}
QMenu::indicator:checked {
    border: 2px solid #2B2B3A;
    background: qradialgradient(cx:0.5, cy:0.5, radius:0.6, fx:0.35, fy:0.35,
                                stop:0 #8BE28F, stop:1 #4CAF50);
}
)";
}

ComicMenu::ComicMenu(QWidget *parent)
    : QMenu(parent)
{
    setWindowFlags(windowFlags() | Qt::FramelessWindowHint
                   | Qt::NoDropShadowWindowHint);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setStyleSheet(QString::fromLatin1(kStyleSheet));
}

void ComicMenu::paintEvent(QPaintEvent *event)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF panel = QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0);
    QLinearGradient fill(panel.topLeft(), panel.bottomLeft());
    fill.setColorAt(0.0, QColor(255, 253, 247));
    fill.setColorAt(1.0, QColor(255, 240, 214));

    // Cream panel with the same ink outline as the cat artwork.
    painter.setPen(QPen(ink, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(fill);
    painter.drawRoundedRect(panel, kRadius, kRadius);

    // Thin glossy highlight just inside the border.
    painter.setPen(QPen(QColor(255, 255, 255, 170), 1.2));
    painter.setBrush(Qt::NoBrush);
    painter.drawRoundedRect(panel.adjusted(3.0, 3.0, -3.0, -3.0),
                            kRadius - 3.0, kRadius - 3.0);

    // Corner sparkles (same colours as the cat's magic effects).
    drawSparkle(&painter, panel.left() + 17.0, panel.top() + 16.0, 5.2,
                QColor("#FFD54A"), 0.35);
    drawSparkle(&painter, panel.left() + 29.0, panel.top() + 27.0, 2.8,
                QColor("#FF8FB5"), 0.0);
    drawSparkle(&painter, panel.right() - 16.0, panel.bottom() - 14.0, 4.2,
                QColor("#8FD8FF"), 0.2);
    painter.end();

    QMenu::paintEvent(event);
}