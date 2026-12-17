#include "floatingball.h"

#include "iconfactory.h"

#include <QAction>
#include <QApplication>
#include <QContextMenuEvent>
#include <QEnterEvent>
#include <QGuiApplication>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QProcess>
#include <QPropertyAnimation>
#include <QScreen>
#include <QWheelEvent>

#include <QtGlobal>
#include <QtMath>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {
constexpr double PI = 3.14159265358979323846;
constexpr int kActionCount = 12;

const QColor ink(43, 43, 58);

const QColor kActionColors[kActionCount] = {
    QColor("#FFD447"), QColor("#9AD9FF"), QColor("#B9E98B"),
    QColor("#FF9E9E"), QColor("#C7B3FF"), QColor("#FFC38B"),
    QColor("#8FE3D0"), QColor("#DEDEEA"), QColor("#FFB3D1"),
    QColor("#B8D8FF"), QColor("#FF8A80"), QColor("#A0E8FF")
};
}

FloatingBall::FloatingBall(QWidget *parent)
    : QWidget(parent)
    , m_settings(QCoreApplication::organizationName() + "/" +
                     QCoreApplication::applicationName(),
                 QCoreApplication::applicationName())
{
    setWindowFlags(Qt::FramelessWindowHint | Qt::Tool | Qt::WindowStaysOnTopHint);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setFixedSize(m_normalSize);
    setMouseTracking(true);
    setWindowIcon(IconFactory::makeIcon(64));

    m_actionRects.resize(kActionCount);

    loadState();
    setWindowOpacity(m_opacity);

    buildTray();

    m_elapsed.start();
    m_timer.setInterval(16);
    connect(&m_timer, &QTimer::timeout, this, &FloatingBall::animate);
    m_timer.start();
}

FloatingBall::~FloatingBall()
{
    closeRadial();
    saveState();
}

QColor FloatingBall::actionColor(int index) const
{
    if (index < 0 || index >= kActionCount) {
        return QColor(Qt::white);
    }
    return kActionColors[index];
}

void FloatingBall::loadState()
{
    m_opacity = m_settings.value(QStringLiteral("general/opacity"), 0.94).toDouble();
    m_alwaysOnTop = m_settings.value("general/alwaysOnTop", true).toBool();
    m_bounceEnabled = m_settings.value("general/bounce", true).toBool();
    m_opacity = qBound(0.30, m_opacity, 1.0);

    const QByteArray geometry = m_settings.value("geometry").toByteArray();
    if (!geometry.isEmpty() && restoreGeometry(geometry)) {
        return;
    }

    const QRect available = QGuiApplication::primaryScreen()->availableGeometry();
    move(available.right() - width() - 48, available.top() + 110);
}

void FloatingBall::saveState()
{
    m_settings.setValue("geometry", saveGeometry());
    m_settings.setValue("general/opacity", m_opacity);
    m_settings.setValue("general/alwaysOnTop", m_alwaysOnTop);
    m_settings.setValue("general/bounce", m_bounceEnabled);
    m_settings.sync();
}

void FloatingBall::buildTray()
{
    if (!QSystemTrayIcon::isSystemTrayAvailable()) {
        return;
    }

    m_tray = new QSystemTrayIcon(IconFactory::makeIcon(64), this);

    QMenu *trayMenu = new QMenu();
    QAction *toggle = trayMenu->addAction(QStringLiteral("显示 / 隐藏悬浮球"));
    connect(toggle, &QAction::triggered, this, &FloatingBall::toggleVisibleFromTray);
    trayMenu->addSeparator();
    QAction *quit = trayMenu->addAction(QStringLiteral("退出"));
    connect(quit, &QAction::triggered, this, &FloatingBall::quitApp);
    m_tray->setContextMenu(trayMenu);

    connect(m_tray, &QSystemTrayIcon::activated, this, &FloatingBall::trayActivated);
    m_tray->show();
}

void FloatingBall::applyAlwaysOnTop()
{
    Qt::WindowFlags flags = windowFlags();
    if (m_alwaysOnTop) {
        flags |= Qt::WindowStaysOnTopHint;
    } else {
        flags &= ~Qt::WindowStaysOnTopHint;
    }
    setWindowFlags(flags);
    show();
    raise();
}

void FloatingBall::setOpacityLevel(double value)
{
    m_opacity = qBound(0.30, value, 1.0);
    setWindowOpacity(m_opacity);
    m_settings.setValue("general/opacity", m_opacity);
}

void FloatingBall::toggleAlwaysOnTop(bool enabled)
{
    m_alwaysOnTop = enabled;
    applyAlwaysOnTop();
    saveState();
}

void FloatingBall::openExplorer()
{
    QProcess::startDetached(QStringLiteral("explorer.exe"));
}

void FloatingBall::openNotepad()
{
    QProcess::startDetached(QStringLiteral("notepad.exe"));
}

void FloatingBall::openCalculator()
{
    QProcess::startDetached(QStringLiteral("cmd.exe"),
                            QStringList() << "/c" << "start" << "" << "calc.exe");
}

void FloatingBall::openTaskManager()
{
    QProcess::startDetached(QStringLiteral("taskmgr.exe"));
}

void FloatingBall::showDesktop()
{
#ifdef Q_OS_WIN
    keybd_event(VK_LWIN, 0, 0, 0);
    keybd_event(0x44, 0, 0, 0);             // 'D'
    keybd_event(0x44, 0, KEYEVENTF_KEYUP, 0);
    keybd_event(VK_LWIN, 0, KEYEVENTF_KEYUP, 0);
#endif
}

void FloatingBall::lockScreen()
{
#ifdef Q_OS_WIN
    LockWorkStation();
#endif
}

void FloatingBall::resetPosition()
{
    const QRect available = QGuiApplication::primaryScreen()->availableGeometry();
    QPropertyAnimation *animation = new QPropertyAnimation(this, "pos");
    animation->setDuration(320);
    animation->setEasingCurve(QEasingCurve::OutBack);
    animation->setStartValue(pos());
    animation->setEndValue(QPoint(available.right() - width() - 48,
                                  available.top() + 110));
    animation->start(QAbstractAnimation::DeleteWhenStopped);
    addRipple();
}

void FloatingBall::showAbout()
{
    QMessageBox::about(
        this,
        QStringLiteral("关于桌面悬浮球"),
        QStringLiteral("<h3>桌面悬浮球 v1.0</h3>"
                       "<p>基于本机 <b>Qt 6.8.3 (MSVC 2022)</b> 开发。"
                       "漫画风图标与环绕星环均由 QPainter 代码实时绘制。</p>"
                       "<p><b>操作：</b><br>"
                       "左键点击：展开功能星环<br>"
                       "点击星环小图标：执行对应功能<br>"
                       "星环中的上下浮动图标：开关悬浮球上下浮动<br>"
                       "按住球体拖拽：移动，靠近边缘自动吸附<br>"
                       "鼠标滚轮：调整透明度<br>"
                       "右键：展开星环<br>"
                       "托盘图标：显示 / 隐藏、退出</p>"));
}

void FloatingBall::quitApp()
{
    closeRadial();
    saveState();
    qApp->quit();
}

void FloatingBall::trayActivated(QSystemTrayIcon::ActivationReason reason)
{
    if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) {
        toggleVisibleFromTray();
    }
}

void FloatingBall::toggleVisibleFromTray()
{
    if (isVisible()) {
        closeRadial();
        hide();
    } else {
        show();
        raise();
        addRipple();
    }
}

void FloatingBall::addRipple()
{
    m_ripples.append(m_elapsed.elapsed());
    if (m_ripples.size() > 6) {
        m_ripples.removeFirst();
    }
}

void FloatingBall::snapToEdge()
{
    QScreen *screen = QGuiApplication::screenAt(frameGeometry().center());
    if (!screen) {
        screen = QGuiApplication::primaryScreen();
    }
    if (!screen) {
        return;
    }

    const QRect available = screen->availableGeometry();
    const QRect current = frameGeometry();
    const int margin = 14;
    int x = current.left();
    int y = current.top();

    if (qAbs(current.left() - available.left()) < 90) {
        x = available.left() + margin;
    } else if (qAbs(available.right() - current.right()) < 90) {
        x = available.right() - current.width() - margin;
    }

    if (qAbs(current.top() - available.top()) < 90) {
        y = available.top() + margin;
    } else if (qAbs(available.bottom() - current.bottom()) < 90) {
        y = available.bottom() - current.height() - margin;
    }

    if (x == current.left() && y == current.top()) {
        return;
    }

    QPropertyAnimation *animation = new QPropertyAnimation(this, "pos");
    animation->setDuration(240);
    animation->setEasingCurve(QEasingCurve::OutCubic);
    animation->setStartValue(current.topLeft());
    animation->setEndValue(QPoint(x, y));
    animation->start(QAbstractAnimation::DeleteWhenStopped);
}

// ---------- Radial starfield menu ----------

void FloatingBall::openRadial()
{
    if (m_radialOpen || !isVisible()) {
        return;
    }

    m_savedCenter = frameGeometry().center();

    // Keep the whole orbit on screen when the ball is near an edge.
    QScreen *screen = QGuiApplication::screenAt(m_savedCenter);
    if (!screen) {
        screen = QGuiApplication::primaryScreen();
    }
    QPoint safeCenter = m_savedCenter;
    if (screen) {
        const QRect available = screen->availableGeometry();
        const int marginX = qMin(130, available.width() / 3);
        const int marginY = qMin(130, available.height() / 3);
        safeCenter.setX(qBound(available.left() + marginX,
                               safeCenter.x(), available.right() - marginX));
        safeCenter.setY(qBound(available.top() + marginY,
                               safeCenter.y(), available.bottom() - marginY));
    }

    setFixedSize(m_expandedSize);
    move(safeCenter - QPoint(m_expandedSize.width() / 2,
                             m_expandedSize.height() / 2));

    m_radialOpen = true;
    m_hoveredAction = -1;
    m_pressedAction = -1;
    m_radialProgress = 0.0;
    refreshActionRects();
    addRipple();
}

void FloatingBall::closeRadial()
{
    if (!m_radialOpen) {
        return;
    }

    m_radialOpen = false;
    m_radialProgress = 0.0;
    m_hoveredAction = -1;
    m_pressedAction = -1;

    setFixedSize(m_normalSize);
    move(m_savedCenter - QPoint(m_normalSize.width() / 2,
                                m_normalSize.height() / 2));
    refreshActionRects();
}

void FloatingBall::refreshActionRects()
{
    m_actionRects.resize(kActionCount);
    const QPointF center = rect().center();
    const qreal orbit = qMin(rect().width(), rect().height()) * 0.32
                        * qMax(m_radialProgress, 0.001);
    const double spin = m_elapsed.elapsed() / 1000.0 * 0.22;

    for (int i = 0; i < kActionCount; ++i) {
        const qreal angle = -PI / 2.0 + spin + i * 2.0 * PI / kActionCount;
        const QPointF pos(center.x() + qCos(angle) * orbit,
                          center.y() + qSin(angle) * orbit);
        m_actionRects[i] = QRectF(pos.x() - 22.0, pos.y() - 22.0, 44.0, 44.0);
    }
}

int FloatingBall::actionAt(const QPointF &pos) const
{
    for (int i = 0; i < m_actionRects.size(); ++i) {
        if (m_actionRects.at(i).contains(pos)) {
            return i;
        }
    }
    return -1;
}

void FloatingBall::triggerAction(int index)
{
    if (index < 0 || index >= kActionCount) {
        return;
    }

    closeRadial();

    switch (index) {
    case 0:  openExplorer(); break;
    case 1:  openNotepad(); break;
    case 2:  openCalculator(); break;
    case 3:  openTaskManager(); break;
    case 4:  showDesktop(); break;
    case 5:  lockScreen(); break;
    case 6:  toggleAlwaysOnTop(!m_alwaysOnTop); break;
    case 7: {
        const double levels[] = {0.40, 0.60, 0.80, 0.94, 1.00};
        int next = 0;
        for (int i = 0; i < 5; ++i) {
            if (qFuzzyCompare(levels[i], m_opacity)) {
                next = (i + 1) % 5;
                break;
            }
        }
        setOpacityLevel(levels[next]);
        break;
    }
    case 8:  resetPosition(); break;
    case 9:  showAbout(); break;
    case 10: quitApp(); break;
    case 11:
        m_bounceEnabled = !m_bounceEnabled;
        m_settings.setValue("general/bounce", m_bounceEnabled);
        addRipple();
        break;
    default: break;
    }
}

void FloatingBall::paintRadial(QPainter *painter)
{
    if (m_radialProgress < 0.01) {
        return;
    }

    const QPointF center = rect().center();
    const qreal orbit = qMin(rect().width(), rect().height()) * 0.32;
    const double phase = m_elapsed.elapsed() / 1000.0;

    // Faint dashed orbit.
    painter->save();
    painter->setPen(QPen(QColor(ink.red(), ink.green(), ink.blue(), 72),
                         1.2, Qt::DashLine));
    painter->setBrush(Qt::NoBrush);
    painter->drawEllipse(center, orbit, orbit);

    // Tiny twinkling stars around the orbit.
    painter->setPen(Qt::NoPen);
    for (int i = 0; i < 30; ++i) {
        const qreal angle = i * 2.0 * PI / 30.0 + phase * 0.08;
        const qreal distance = orbit * (0.76 + 0.34 * ((i * 7 % 10) / 9.0));
        const QPointF star(center.x() + qCos(angle) * distance,
                           center.y() + qSin(angle) * distance);
        const int alpha = 55 + qRound(80 * qAbs(qSin(phase * 2.0 + i)));
        painter->setBrush(QColor(ink.red(), ink.green(), ink.blue(), alpha));
        painter->drawEllipse(star, 1.6, 1.6);
    }
    painter->restore();

    refreshActionRects();

    for (int i = 0; i < kActionCount; ++i) {
        const bool hovered = (i == m_hoveredAction);
        const qreal scale = m_radialProgress * (hovered ? 1.16 : 1.0);
        const qreal badgeRadius = 20.0 * scale;
        if (badgeRadius < 1.0) {
            continue;
        }

        const QPointF pos = m_actionRects.at(i).center();

        if (hovered) {
            painter->setPen(QPen(QColor(255, 255, 255, 190), 2.0));
            painter->setBrush(Qt::NoBrush);
            painter->drawEllipse(pos, badgeRadius + 4.0, badgeRadius + 4.0);
        }

        painter->setPen(QPen(ink, qMax(1.4, 2.0 * scale),
                             Qt::SolidLine, Qt::RoundCap));
        painter->setBrush(actionColor(i));
        painter->drawEllipse(pos, badgeRadius, badgeRadius);

        drawActionGlyph(painter, i, pos, badgeRadius * 0.62);

        // Small green dot marks the enabled "always on top" action.
        if ((i == 6 && m_alwaysOnTop) || (i == 11 && m_bounceEnabled)) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(QColor("#4CAF50"));
            painter->drawEllipse(QPointF(pos.x() + badgeRadius * 0.62,
                                         pos.y() - badgeRadius * 0.62),
                                 3.0, 3.0);
        }
    }
}

void FloatingBall::drawActionGlyph(QPainter *painter, int index,
                                   const QPointF &pos, qreal r) const
{
    painter->save();
    painter->translate(pos.x(), pos.y());
    painter->setPen(QPen(ink, qMax(1.0, r * 0.16),
                         Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter->setBrush(Qt::NoBrush);

    switch (index) {
    case 0: { // folder
        QPainterPath path;
        path.moveTo(-r * 0.85, -r * 0.45);
        path.lineTo(-r * 0.25, -r * 0.45);
        path.lineTo(-r * 0.05, -r * 0.20);
        path.lineTo(r * 0.85, -r * 0.20);
        path.lineTo(r * 0.85, r * 0.70);
        path.lineTo(-r * 0.85, r * 0.70);
        path.closeSubpath();
        painter->drawPath(path);
        break;
    }
    case 1: { // notepad
        painter->drawRect(QRectF(-r * 0.55, -r * 0.80, r * 1.10, r * 1.60));
        painter->drawLine(QPointF(-r * 0.30, -r * 0.35), QPointF(r * 0.35, -r * 0.35));
        painter->drawLine(QPointF(-r * 0.30, r * 0.02), QPointF(r * 0.35, r * 0.02));
        painter->drawLine(QPointF(-r * 0.30, r * 0.39), QPointF(r * 0.10, r * 0.39));
        break;
    }
    case 2: { // calculator
        painter->drawRoundedRect(QRectF(-r * 0.55, -r * 0.78, r * 1.10, r * 1.56),
                                 r * 0.12, r * 0.12);
        painter->drawLine(QPointF(-r * 0.55, -r * 0.25), QPointF(r * 0.55, -r * 0.25));
        painter->setPen(Qt::NoPen);
        painter->setBrush(ink);
        for (int row = 0; row < 2; ++row) {
            for (int col = 0; col < 3; ++col) {
                painter->drawEllipse(QPointF(-r * 0.33 + col * r * 0.33,
                                             r * 0.08 + row * r * 0.36),
                                     r * 0.07, r * 0.07);
            }
        }
        break;
    }
    case 3: { // task manager
        painter->drawRect(QRectF(-r * 0.78, -r * 0.68, r * 1.56, r * 1.36));
        painter->drawLine(QPointF(-r * 0.45, -r * 0.32),
                          QPointF(r * 0.10, -r * 0.32));
        painter->drawLine(QPointF(-r * 0.45, r * 0.05),
                          QPointF(r * 0.30, r * 0.05));
        painter->drawLine(QPointF(-r * 0.45, r * 0.42),
                          QPointF(r * 0.48, r * 0.42));
        break;
    }
    case 4: { // monitor
        painter->drawRect(QRectF(-r * 0.80, -r * 0.65, r * 1.60, r * 1.05));
        painter->drawLine(QPointF(0, r * 0.40), QPointF(0, r * 0.70));
        painter->drawLine(QPointF(-r * 0.45, r * 0.70), QPointF(r * 0.45, r * 0.70));
        break;
    }
    case 5: { // padlock
        painter->drawArc(QRectF(-r * 0.45, -r * 0.58, r * 0.90, r * 0.72),
                         180 * 16, -180 * 16);
        painter->drawRect(QRectF(-r * 0.60, -r * 0.10, r * 1.20, r * 0.90));
        painter->setPen(Qt::NoPen);
        painter->setBrush(ink);
        painter->drawEllipse(QPointF(0, r * 0.28), r * 0.10, r * 0.10);
        break;
    }
    case 6: { // pin
        painter->drawLine(QPointF(-r * 0.58, r * 0.58), QPointF(r * 0.38, -r * 0.38));
        painter->setPen(Qt::NoPen);
        painter->setBrush(ink);
        painter->drawEllipse(QPointF(r * 0.45, -r * 0.45), r * 0.18, r * 0.18);
        break;
    }
    case 7: { // opacity: half-filled circle
        painter->drawEllipse(QPointF(0, 0), r * 0.70, r * 0.70);
        painter->save();
        painter->setClipRect(QRectF(-r, -r, r * 2, r));
        painter->setPen(Qt::NoPen);
        painter->setBrush(ink);
        painter->drawEllipse(QPointF(0, 0), r * 0.70, r * 0.70);
        painter->restore();
        break;
    }
    case 8: { // arrow to top-right corner
        painter->drawLine(QPointF(-r * 0.60, r * 0.60), QPointF(r * 0.52, -r * 0.52));
        painter->drawLine(QPointF(r * 0.05, -r * 0.58), QPointF(r * 0.58, -r * 0.58));
        painter->drawLine(QPointF(r * 0.58, -r * 0.58), QPointF(r * 0.58, -r * 0.05));
        break;
    }
    case 9: { // info
        painter->drawEllipse(QPointF(0, 0), r * 0.70, r * 0.70);
        painter->setPen(Qt::NoPen);
        painter->setBrush(ink);
        painter->drawEllipse(QPointF(0, -r * 0.36), r * 0.09, r * 0.09);
        painter->setPen(QPen(ink, qMax(1.0, r * 0.16), Qt::SolidLine, Qt::RoundCap));
        painter->setBrush(Qt::NoBrush);
        painter->drawLine(QPointF(0, -r * 0.15), QPointF(0, r * 0.50));
        break;
    }
    case 10: { // power
        painter->drawArc(QRectF(-r * 0.62, -r * 0.62, r * 1.24, r * 1.24),
                         45 * 16, 270 * 16);
        painter->drawLine(QPointF(0, -r * 0.78), QPointF(0, -r * 0.05));
        break;
    }
    case 11: { // up/down floating toggle
        painter->drawLine(QPointF(0, -r * 0.75), QPointF(0, r * 0.75));
        painter->drawLine(QPointF(-r * 0.34, -r * 0.42), QPointF(0, -r * 0.75));
        painter->drawLine(QPointF(r * 0.34, -r * 0.42), QPointF(0, -r * 0.75));
        painter->drawLine(QPointF(-r * 0.34, r * 0.42), QPointF(0, r * 0.75));
        painter->drawLine(QPointF(r * 0.34, r * 0.42), QPointF(0, r * 0.75));
        break;
    }
    default:
        break;
    }

    painter->restore();
}

// ---------- Events ----------

void FloatingBall::animate()
{
    const qint64 now = m_elapsed.elapsed();
    m_hover += (m_hoverTarget - m_hover) * 0.18;
    m_pressed += (m_pressedTarget - m_pressed) * 0.28;

    const double target = m_radialOpen ? 1.0 : 0.0;
    m_radialProgress += (target - m_radialProgress) * 0.22;

    if (m_radialOpen) {
        const int index = actionAt(m_lastMousePos);
        if (index != m_hoveredAction) {
            m_hoveredAction = index;
        }
    }

    for (int i = m_ripples.size() - 1; i >= 0; --i) {
        if (now - m_ripples.at(i) > 620) {
            m_ripples.removeAt(i);
        }
    }
    update();
}

void FloatingBall::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);

    BallRenderState state;
    state.phase = m_elapsed.elapsed() / 1000.0;
    state.hover = m_hover;
    state.pressed = m_pressed;
    state.bounce = m_bounceEnabled;
    const qint64 now = m_elapsed.elapsed();
    for (qint64 start : m_ripples) {
        state.ripples.append((now - start) / 1000.0);
    }

    QPainter painter(this);
    if (m_radialOpen || m_radialProgress > 0.01) {
        paintRadial(&painter);
    }

    const QPointF center = rect().center();
    const QRectF ballRect(center.x() - m_normalSize.width() / 2.0,
                          center.y() - m_normalSize.height() / 2.0,
                          m_normalSize.width(), m_normalSize.height());
    IconFactory::renderBall(&painter, ballRect, state);
}

void FloatingBall::mousePressEvent(QMouseEvent *event)
{
    m_lastMousePos = event->pos();

    if (m_radialOpen) {
        m_pressedAction = actionAt(event->pos());
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton) {
        m_dragging = true;
        m_moved = false;
        m_pressGlobal = event->globalPosition().toPoint();
        m_dragOffset = m_pressGlobal - frameGeometry().topLeft();
        m_pressedTarget = 1.0;
        event->accept();
    }
}

void FloatingBall::mouseMoveEvent(QMouseEvent *event)
{
    m_lastMousePos = event->pos();

    if (m_radialOpen) {
        const int index = actionAt(m_lastMousePos);
        if (index != m_hoveredAction) {
            m_hoveredAction = index;
        }
        return;
    }

    if (!m_dragging) {
        return;
    }

    const QPoint global = event->globalPosition().toPoint();
    if ((global - m_pressGlobal).manhattanLength() > 6) {
        m_moved = true;
    }

    QScreen *screen = QGuiApplication::screenAt(global);
    if (!screen) {
        screen = QGuiApplication::primaryScreen();
    }
    if (!screen) {
        return;
    }

    const QRect available = screen->availableGeometry();
    QPoint next = global - m_dragOffset;
    next.setX(qBound(available.left() - width() / 3, next.x(),
                     available.right() - width() * 2 / 3));
    next.setY(qBound(available.top() - height() / 3, next.y(),
                     available.bottom() - height() * 2 / 3));
    move(next);
}

void FloatingBall::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_radialOpen) {
        if (event->button() != Qt::LeftButton) {
            return;
        }
        const int released = actionAt(event->pos());
        if (released >= 0 && released == m_pressedAction) {
            triggerAction(released);
        } else {
            closeRadial();
        }
        m_pressedAction = -1;
        event->accept();
        return;
    }

    if (event->button() != Qt::LeftButton) {
        return;
    }

    m_dragging = false;
    m_pressedTarget = 0.0;

    if (!m_moved) {
        openRadial();
    } else {
        snapToEdge();
    }
    saveState();
}

void FloatingBall::contextMenuEvent(QContextMenuEvent *event)
{
    openRadial();
    event->accept();
}

void FloatingBall::wheelEvent(QWheelEvent *event)
{
    const double step = event->angleDelta().y() > 0 ? 0.05 : -0.05;
    setOpacityLevel(m_opacity + step);
    event->accept();
}

void FloatingBall::enterEvent(QEnterEvent *event)
{
    Q_UNUSED(event);
    m_hoverTarget = 1.0;
}

void FloatingBall::leaveEvent(QEvent *event)
{
    Q_UNUSED(event);
    m_hoverTarget = 0.0;
    m_pressedTarget = 0.0;
    if (m_radialOpen && !m_dragging) {
        closeRadial();
    }
}
