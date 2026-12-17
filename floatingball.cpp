#include "floatingball.h"

#include "iconfactory.h"

#include <QAction>
#include <QApplication>
#include <QContextMenuEvent>
#include <QCursor>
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
#include <QRandomGenerator>
#include <QScreen>
#include <QWheelEvent>

#include <QtGlobal>
#include <QtMath>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {
constexpr double PI = 3.14159265358979323846;
constexpr int kActionCount = 11;
// The window is wider than the ball so click ripples are not clipped; the
// inset keeps the ball itself the same distance from the screen edge.
constexpr int kEdgeInset = 14;

const QColor ink(43, 43, 58);
}

FloatingBall::FloatingBall(QWidget *parent)
    : QWidget(parent)
    , m_settings(QCoreApplication::organizationName() + "/" +
                     QCoreApplication::applicationName(),
                 QCoreApplication::applicationName())
{
    setWindowFlags(Qt::FramelessWindowHint | Qt::Tool | Qt::WindowStaysOnTopHint);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setFixedSize(m_windowSize);
    setMouseTracking(true);
    setWindowIcon(IconFactory::makeIcon(64));

    m_actionRects.resize(kActionCount);

    loadState();
    setWindowOpacity(m_opacity);

    buildTray();

    m_elapsed.start();
    m_nextAnimationAt = 3500;
    m_nextBlinkAt = 2200;
    m_timer.setInterval(16);
    connect(&m_timer, &QTimer::timeout, this, &FloatingBall::animate);
    m_timer.start();
}

FloatingBall::~FloatingBall()
{
    closeRadial();
    saveState();
}

void FloatingBall::loadState()
{
    m_opacity = m_settings.value(QStringLiteral("general/opacity"), 0.94).toDouble();
    m_alwaysOnTop = m_settings.value("general/alwaysOnTop", true).toBool();
    m_opacity = qBound(0.30, m_opacity, 1.0);

    const QByteArray geometry = m_settings.value("geometry").toByteArray();
    if (!geometry.isEmpty() && restoreGeometry(geometry)) {
        // Never inherit the expanded radial size as the idle window size.
        setFixedSize(m_windowSize);
        return;
    }

    const QRect available = QGuiApplication::primaryScreen()->availableGeometry();
    move(available.right() - width() - kEdgeInset, available.top() + 110);
}

void FloatingBall::saveState()
{
    m_settings.setValue("geometry", saveGeometry());
    m_settings.setValue("general/opacity", m_opacity);
    m_settings.setValue("general/alwaysOnTop", m_alwaysOnTop);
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
    QAction *perform = trayMenu->addAction(QStringLiteral("让小猫表演"));
    connect(perform, &QAction::triggered, this, &FloatingBall::playRandomAnimation);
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
    animation->setEndValue(QPoint(available.right() - width() - kEdgeInset,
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
                       "左键点击：摸摸小猫并展开功能星环<br>"
                       "点击星环小图标：执行对应功能<br>"
                       "按住球体拖拽：移动，松手会弹一下并扬起灰尘<br>"
                       "空闲时：小猫会自己散步、跳舞、玩球、打滚和眨眼<br>"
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

void FloatingBall::startAnimation(BallAnimation animation)
{
    m_animation = animation;
    m_animationStart = m_elapsed.elapsed();
    m_animDuration = IconFactory::animationDuration(animation);
    m_walkMoving = false;
    m_walkCarry = 0.0;

    if (animation == BallAnimation::Walk) {
        // Walk for real: move the window along the screen instead of waddling
        // in place. Pick whichever side has more free space.
        QScreen *screen = QGuiApplication::screenAt(frameGeometry().center());
        if (!screen) {
            screen = QGuiApplication::primaryScreen();
        }
        const QRect available = screen ? screen->availableGeometry()
                                       : QRect(0, 0, 1920, 1080);
        const QRect current = frameGeometry();
        const int leftSpace = current.left() - available.left();
        const int rightSpace = available.right() - current.right();
        int dir = leftSpace >= rightSpace ? -1 : 1;
        if ((dir < 0 && leftSpace < 24) || (dir > 0 && rightSpace < 24)) {
            dir = -dir;
        }
        m_walkDir = double(dir);
        const int space = dir < 0 ? leftSpace : rightSpace;
        if (space < 24) {
            // No room on the screen edge: just waddle in place.
            m_walkMoving = false;
            m_animDuration = 1.8;
        } else {
            const double speed = 55.0;    // px per second
            const double want = 120.0 + QRandomGenerator::global()->bounded(110);
            const double dist = qMin(want, double(space - 4));
            m_walkMoving = true;
            m_animDuration = qBound(1.6, dist / speed, 3.6);
        }
    }
}

void FloatingBall::playRandomAnimation()
{
    if (m_dragging || m_radialOpen) {
        return;
    }
    const BallAnimation kinds[] = {
        BallAnimation::Walk, BallAnimation::Dance,
        BallAnimation::PlayBall, BallAnimation::Roll
    };
    int index = QRandomGenerator::global()->bounded(4);
    if (kinds[index] == m_animation) {
        index = (index + 1) % 4;
    }
    startAnimation(kinds[index]);
}

void FloatingBall::spawnHearts(int count)
{
    for (int i = 0; i < count; ++i) {
        FxParticle pt;
        pt.kind = 0;
        pt.color = QRandomGenerator::global()->bounded(3);
        pt.x = -16.0 + 32.0 * QRandomGenerator::global()->generateDouble();
        pt.y = 4.0 + 14.0 * QRandomGenerator::global()->generateDouble();
        pt.vx = -12.0 + 24.0 * QRandomGenerator::global()->generateDouble();
        pt.vy = -24.0 - 16.0 * QRandomGenerator::global()->generateDouble();
        pt.life = 1.1 + 0.5 * QRandomGenerator::global()->generateDouble();
        pt.size = 4.2 + 2.2 * QRandomGenerator::global()->generateDouble();
        pt.rot = -15.0 + 30.0 * QRandomGenerator::global()->generateDouble();
        m_particles.append(pt);
    }
}

void FloatingBall::spawnSparkles(int count)
{
    for (int i = 0; i < count; ++i) {
        FxParticle pt;
        pt.kind = 1;
        pt.color = QRandomGenerator::global()->bounded(5);
        pt.x = -28.0 + 56.0 * QRandomGenerator::global()->generateDouble();
        pt.y = -26.0 + 36.0 * QRandomGenerator::global()->generateDouble();
        pt.vx = -16.0 + 32.0 * QRandomGenerator::global()->generateDouble();
        pt.vy = -12.0 - 14.0 * QRandomGenerator::global()->generateDouble();
        pt.life = 0.7 + 0.4 * QRandomGenerator::global()->generateDouble();
        pt.size = 4.0 + 3.0 * QRandomGenerator::global()->generateDouble();
        pt.rot = 6.28 * QRandomGenerator::global()->generateDouble();
        m_particles.append(pt);
    }
}

void FloatingBall::spawnDust(int count)
{
    for (int i = 0; i < count; ++i) {
        FxParticle pt;
        pt.kind = 3;
        pt.x = -14.0 + 28.0 * QRandomGenerator::global()->generateDouble();
        pt.y = 30.0 + 4.0 * QRandomGenerator::global()->generateDouble();
        pt.vx = (pt.x < 0.0 ? -26.0 : 26.0)
                * (0.6 + 0.8 * QRandomGenerator::global()->generateDouble());
        pt.vy = -4.0 - 8.0 * QRandomGenerator::global()->generateDouble();
        pt.life = 0.55 + 0.35 * QRandomGenerator::global()->generateDouble();
        pt.size = 4.5 + 3.0 * QRandomGenerator::global()->generateDouble();
        m_particles.append(pt);
    }
}

void FloatingBall::spawnPetBurst()
{
    spawnHearts(4);
    spawnSparkles(3);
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

    m_animation = BallAnimation::None;
    m_walkMoving = false;
    m_walkCarry = 0.0;
    m_savedCenter = frameGeometry().center();

    // Keep the whole orbit on screen when the ball is near an edge.
    QScreen *screen = QGuiApplication::screenAt(m_savedCenter);
    if (!screen) {
        screen = QGuiApplication::primaryScreen();
    }
    QPoint safeCenter = m_savedCenter;
    if (screen) {
        const QRect available = screen->availableGeometry();
        const int marginX = qMin(m_expandedSize.width() / 2,
                                 available.width() / 3);
        const int marginY = qMin(m_expandedSize.height() / 2,
                                 available.height() / 3);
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
    m_spin = 0.0;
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

    setFixedSize(m_windowSize);
    move(m_savedCenter - QPoint(m_windowSize.width() / 2,
                                m_windowSize.height() / 2));
    refreshActionRects();
    // Give the cat a short breather before the next spontaneous performance.
    m_nextAnimationAt = m_elapsed.elapsed() + 2500
                        + QRandomGenerator::global()->bounded(3500);
}

void FloatingBall::refreshActionRects()
{
    m_actionRects.resize(kActionCount);
    const QPointF center = rect().center();
    const qreal orbit = qMin(rect().width(), rect().height()) * 0.32
                        * qMax(m_radialProgress, 0.001);

    for (int i = 0; i < kActionCount; ++i) {
        const qreal angle = -PI / 2.0 + m_spin + i * 2.0 * PI / kActionCount;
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

    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setRenderHint(QPainter::SmoothPixmapTransform, true);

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

        IconFactory::drawBadge(painter, i,
                               QRectF(pos.x() - badgeRadius, pos.y() - badgeRadius,
                                      badgeRadius * 2.0, badgeRadius * 2.0));

        // Small green dot marks the enabled "always on top" action.
        if (i == 6 && m_alwaysOnTop) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(QColor("#4CAF50"));
            painter->drawEllipse(QPointF(pos.x() + badgeRadius * 0.62,
                                         pos.y() - badgeRadius * 0.62),
                                 3.0, 3.0);
        }
    }
}

// ---------- Events ----------

void FloatingBall::animate()
{
    const qint64 now = m_elapsed.elapsed();
    const qreal delta = qBound(0.0, (now - m_lastTick) / 1000.0, 0.1);
    m_lastTick = now;

    // A real walk nudges the whole window along the screen instead of waddling
    // in place; stop at the screen edge.
    if (m_animation == BallAnimation::Walk && m_walkMoving
        && !m_radialOpen && !m_dragging) {
        QScreen *screen = QGuiApplication::screenAt(frameGeometry().center());
        if (!screen) {
            screen = QGuiApplication::primaryScreen();
        }
        if (screen) {
            const QRect available = screen->availableGeometry();
            m_walkCarry += m_walkDir * 55.0 * delta;
            const int step = int(m_walkCarry);
            if (step != 0) {
                m_walkCarry -= step;
                QPoint next = pos();
                next.setX(next.x() + step);
                const int minX = available.left();
                const int maxX = available.right() - width();
                if (next.x() <= minX || next.x() >= maxX) {
                    next.setX(qBound(minX, next.x(), maxX));
                    move(next);
                    m_animation = BallAnimation::None;
                    m_walkMoving = false;
                    saveState();
                } else {
                    move(next);
                }
            }
        }
    }

    // Idle animations: play one at random every few seconds; dragging or
    // opening the radial menu interrupts the current performance.
    if (m_animation != BallAnimation::None) {
        const double seconds = (now - m_animationStart) / 1000.0;
        if (m_radialOpen || m_dragging || seconds >= m_animDuration) {
            if (m_walkMoving) {
                saveState();
            }
            m_animation = BallAnimation::None;
            m_walkMoving = false;
            if (m_nextAnimationAt <= now) {
                m_nextAnimationAt =
                    now + 3500 + QRandomGenerator::global()->bounded(4500);
            }
        }
    } else if (!m_radialOpen && !m_dragging && now >= m_nextAnimationAt) {
        playRandomAnimation();
    }

    // Random blinking, sometimes followed by a quick double blink.
    if (now >= m_nextBlinkAt && !m_radialOpen) {
        m_blinkStart = now;
        m_nextBlinkAt = now + 2300 + QRandomGenerator::global()->bounded(3600);
        if (QRandomGenerator::global()->bounded(4) == 0) {
            m_nextBlinkAt = now + 280;
        }
    }

    m_hover += (m_hoverTarget - m_hover) * 0.18;
    m_pressed += (m_pressedTarget - m_pressed) * 0.28;

    // Smoothed gaze direction: towards the hovered badge or the cursor.
    double lookTargetX = 0.0;
    double lookTargetY = 0.0;
    if (m_radialOpen && m_hoveredAction >= 0
        && m_hoveredAction < m_actionRects.size()) {
        const QPointF d = m_actionRects.at(m_hoveredAction).center()
                          - QPointF(rect().center());
        const qreal len = qSqrt(d.x() * d.x() + d.y() * d.y());
        if (len > 1.0) {
            const qreal gain = qMin(1.0, len / 70.0);
            lookTargetX = d.x() / len * gain;
            lookTargetY = d.y() / len * gain;
        }
    } else if (!m_radialOpen && m_hover > 0.05) {
        const QPoint local = mapFromGlobal(QCursor::pos());
        const QPointF d = QPointF(local) - QPointF(rect().center());
        lookTargetX = qBound(-1.0, d.x() / 46.0, 1.0);
        lookTargetY = qBound(-1.0, d.y() / 46.0, 1.0);
    }
    m_lookX += (lookTargetX - m_lookX) * 0.12;
    m_lookY += (lookTargetY - m_lookY) * 0.12;

    // Lift / drag velocity follows the mouse; decays when released.
    const double liftTarget = (m_dragging && m_moved) ? 1.0
                                                      : (m_dragging ? 0.35 : 0.0);
    m_lift += (liftTarget - m_lift) * 0.20;
    m_dragVX += (m_dragVXTarget - m_dragVX) * 0.25;
    m_dragVXTarget *= 0.82;

    // Springy bounce and squash so landings / clicks feel bouncy.
    m_bounceVel += (-170.0 * m_bounceY - 11.0 * m_bounceVel) * delta;
    m_bounceY += m_bounceVel * delta;
    m_squashVel += (-200.0 * m_squash - 14.0 * m_squashVel) * delta;
    m_squash += m_squashVel * delta;

    // Update interactive particles.
    for (int i = m_particles.size() - 1; i >= 0; --i) {
        FxParticle &pt = m_particles[i];
        pt.age += delta;
        if (pt.age >= pt.life) {
            m_particles.removeAt(i);
            continue;
        }
        pt.x += pt.vx * delta;
        pt.y += pt.vy * delta;
        if (pt.kind == 3) {
            pt.vx *= (1.0 - 2.2 * delta);
            pt.vy *= (1.0 - 1.6 * delta);
        }
    }

    const double target = m_radialOpen ? 1.0 : 0.0;
    m_radialProgress += (target - m_radialProgress) * 0.22;

    if (m_radialOpen) {
        // The area around the orbit is transparent, so Windows sends the mouse
        // to whatever sits underneath and no move/leave events reach the ball.
        // Track the global cursor instead of closing on leave, otherwise the
        // ring disappears as soon as the pointer leaves the ball to pick a badge.
        const QPoint cursor = mapFromGlobal(QCursor::pos());
        m_hoveredAction = actionAt(cursor);

        // Badges orbit by themselves, but freeze while one of them is hovered
        // so the pointer can actually land on the icon it is aiming at.
        if (m_hoveredAction < 0) {
            m_spin += delta * 0.22;
        }

        const QPointF offset = QPointF(cursor) - QPointF(rect().center());
        const qreal distance = qSqrt(offset.x() * offset.x() + offset.y() * offset.y());
        // A generous radius: the window may have been nudged to stay on screen
        // right after opening, which briefly puts the pointer away from center.
        if (distance > qMin(rect().width(), rect().height()) * 0.72) {
            closeRadial();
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
    state.hover = m_hover;
    state.pressed = m_pressed;
    const qint64 now = m_elapsed.elapsed();
    state.animation = m_animation;
    if (m_animation != BallAnimation::None) {
        state.animationTime = (now - m_animationStart) / 1000.0;
    }
    for (qint64 start : m_ripples) {
        state.ripples.append((now - start) / 1000.0);
    }

    state.idleTime = now / 1000.0;
    state.walkDir = m_walkDir;
    state.lookX = m_lookX;
    state.lookY = m_lookY;
    state.lift = m_lift;
    state.dragVX = m_dragVX;
    state.bounceY = m_bounceY;
    state.squash = m_squash;
    state.particles = m_particles;

    const qint64 blinkDt = now - m_blinkStart;
    if (blinkDt >= 0 && blinkDt <= 190) {
        const double k = blinkDt / 190.0;
        // Quick close then slightly slower open: reads as a natural blink.
        state.blink = k < 0.42 ? k / 0.42 : (1.0 - k) / 0.58;
        state.blink = qBound(0.0, state.blink, 1.0);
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
        m_animation = BallAnimation::None;
        m_walkMoving = false;
        m_walkCarry = 0.0;
        m_dragging = true;
        m_moved = false;
        m_pressGlobal = event->globalPosition().toPoint();
        m_lastGlobalMouse = m_pressGlobal;
        m_dragOffset = m_pressGlobal - frameGeometry().topLeft();
        m_dragVXTarget = 0.0;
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
    const QPoint mouseDelta = global - m_lastGlobalMouse;
    m_lastGlobalMouse = global;
    const double targetVX = qBound(-1.0, mouseDelta.x() / 16.0, 1.0);
    m_dragVXTarget += (targetVX - m_dragVXTarget) * 0.55;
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
    m_dragVXTarget = 0.0;

    if (!m_moved) {
        // A little pat on the head: bouncy hop, hearts and sparkles.
        m_bounceVel = -78.0;
        spawnPetBurst();
        openRadial();
    } else {
        // Landing: squash (the spring rebounds) and kick up some dust.
        m_squash = 0.18;
        spawnDust(6);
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
    spawnSparkles(1);
    event->accept();
}

void FloatingBall::enterEvent(QEnterEvent *event)
{
    Q_UNUSED(event);
    m_hoverTarget = 1.0;
    // Friendly little hop and some sparkles when the pointer comes near.
    if (!m_radialOpen && !m_dragging) {
        m_bounceVel = -55.0;
        spawnSparkles(3);
    }
}

void FloatingBall::leaveEvent(QEvent *event)
{
    Q_UNUSED(event);
    m_hoverTarget = 0.0;
    m_pressedTarget = 0.0;
    // The radial menu stays open on purpose: leaving the ball area must not
    // cancel it, otherwise the badges can never be reached.
}
