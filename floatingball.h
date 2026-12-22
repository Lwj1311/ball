#pragma once

#include "actioncatalog.h"
#include "iconfactory.h"
#include "physics.h"

#include <QElapsedTimer>
#include <QList>
#include <QMenu>
#include <QPoint>
#include <QRectF>
#include <QSettings>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QVector>
#include <QWidget>

class QAction;
class QEnterEvent;
class QMouseEvent;
class QWheelEvent;
class QContextMenuEvent;
class QPaintEvent;
class QEvent;
class QPainter;

class FloatingBall : public QWidget
{
    Q_OBJECT

public:
    explicit FloatingBall(QWidget *parent = nullptr);
    ~FloatingBall() override;

    // Used by the preview export mode to show the radial starfield menu.
    void openRadial();

    // Windows startup (HKCU Run key) helpers.
    static bool autostartEnabled();
    static bool setAutostartEnabled(bool enabled);


protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    // Handles the "another instance was launched" notification on Windows.
    bool nativeEvent(const QByteArray &eventType, void *message,
                     qintptr *result) override;

private slots:
    void animate();
    void openExplorer();
    void openNotepad();
    void openCalculator();
    void openTaskManager();
    void showDesktop();
    void lockScreen();
    void toggleAlwaysOnTop(bool enabled);
    void setOpacityLevel(double value);
    void resetPosition();
    void setOutfit(BallOutfit outfit);
    void openDeveloperCommandPrompt(const ActionDef &action);
    void quitApp();
    void trayActivated(QSystemTrayIcon::ActivationReason reason);
    void toggleVisibleFromTray();
    void reloadActions();

private:
    void buildTray();
    void syncActions();
    void loadState();
    void saveState();
    void applyAlwaysOnTop();
    void addRipple();
    void playRandomAnimation();
    void startAnimation(BallAnimation animation);
    // Throw / flight physics.
    QPoint bodyOffset() const;
    void startFlight(const QPointF &velocity);

    // Interactive feedback particles.
    void spawnHearts(int count);
    void spawnSparkles(int count);
    void spawnDust(int count);
    void spawnPetBurst();

    // Radial starfield menu.
    void closeRadial();
    void triggerAction(int index);
    int actionAt(const QPointF &pos) const;
    void refreshActionRects();
    void paintRadial(QPainter *painter);

    QSystemTrayIcon *m_tray = nullptr;
    QAction *m_autostartAction = nullptr;

    QSettings m_settings;
    QTimer m_timer;
    QElapsedTimer m_elapsed;

    QPoint m_dragOffset;
    QPoint m_pressGlobal;
    bool m_dragging = false;
    bool m_moved = false;
    bool m_closeOnlyPress = false;

    double m_hover = 0.0;
    double m_hoverTarget = 0.0;
    double m_pressed = 0.0;
    double m_pressedTarget = 0.0;
    double m_opacity = 0.94;
    double m_opacityBeforeDim = 0.94;
    bool m_alwaysOnTop = true;
    BallOutfit m_outfit = BallOutfit::None;

    QList<qint64> m_ripples;

    // One-shot performances (walk / dance / play ball / roll).
    BallAnimation m_animation = BallAnimation::None;
    qint64 m_animationStart = 0;
    double m_animDuration = 0.0;
    qint64 m_nextAnimationAt = 0;
    double m_walkDir = 1.0;

    // Continuous idle stroll around the home anchor. Independent of the
    // performances above so the ball always drifts left/right, but only
    // within kWalkRadius of where it started.
    double m_strollDir = 1.0;
    double m_strollSpeed = 24.0;
    double m_strollCarry = 0.0;
    qint64 m_strollPauseUntil = 0;

    // Continuous walking limbs while the window moves horizontally.
    double m_walkBlend = 0.0;
    double m_walkPhase = 0.0;
    double m_walkSpeed = 0.0;
    qint64 m_lastHorizontalMoveAt = -10000;
    int m_lastTrackX = 0;
    bool m_walkTrackInit = false;

    // Idle life: blinking, gaze direction and drag / landing springs.
    qint64 m_nextBlinkAt = 0;
    qint64 m_blinkStart = -10000;
    double m_lookX = 0.0;
    double m_lookY = 0.0;
    double m_lift = 0.0;
    double m_dragVX = 0.0;
    double m_dragVXTarget = 0.0;
    double m_bounceY = 0.0;
    double m_bounceVel = 0.0;
    double m_squash = 0.0;
    qint64 m_squashStart = -1;      // start time of the curve-driven squash, -1 = idle
    double m_squashDepth = BallPhysics::kSquashHeavyDepth;
    QPoint m_lastGlobalMouse;
    QList<FxParticle> m_particles;

    // Throw physics (ported from dsh-pet): drag trail -> release velocity ->
    // airborne flight with gravity, wall bounces and body tilt.
    BallPhysics::Params m_physics;
    BallPhysics::BodyState m_flight;          // body-box coordinates while m_flying
    BallPhysics::Space m_space;               // rebuilt on every throw (picks up hot-plugged screens)
    QVector<BallPhysics::DragSample> m_dragTrail;
    QPointF m_dragTarget;                     // window top-left target while drag-springing
    QPointF m_dragFollowPos;
    double m_dragFollowVelX = 0.0;
    double m_dragFollowVelY = 0.0;
    bool m_flying = false;
    int m_flightLockScreen = -1;              // < 0 = allowed to cross screens
    bool m_wasOnFloor = false;
    double m_tiltDeg = 0.0;
    double m_airborne = 0.0;

    // Anchor ("home") spot: the idle position restored on startup and the
    // centre of the small roaming range used by the walk animation.
    QPoint m_homePos;
    // Intro pop-in: the window springs from m_introOrigin to m_homePos.
    QPoint m_introOrigin;
    qint64 m_introStart = -1;

    QSize m_normalSize = QSize(108, 108);   // ball render size
    QSize m_windowSize = QSize(176, 176);   // idle window, extra room for ripples
    QSize m_expandedSize = QSize(300, 300);
    QPoint m_savedCenter;
    // Smooth glide used when the radial window has to move to stay on screen.
    QPoint m_windowTarget;
    bool m_windowSettling = false;
    QPoint m_lastMousePos;
    bool m_radialOpen = false;
    qreal m_radialProgress = 0.0;
    // Time of the click that opened the ring, and the moment the ring starts
    // to bloom (the apex of the click hop). -1 while still waiting.
    qint64 m_radialOpenAt = 0;
    qint64 m_radialRevealStart = -1;
    qreal m_spin = 0.0;            // orbit angle, advances except while hovering a badge
    qint64 m_lastTick = 0;
    int m_hoveredAction = -1;
    int m_pressedAction = -1;
    QVector<QRectF> m_actionRects;
    QVector<ActionDef> m_actions;
};
