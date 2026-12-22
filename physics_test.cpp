// physics_test.cpp — QtTest unit tests for the ported desktop-pet physics layer.
#include "physics.h"

#include <QtTest>

#include <cmath>

using namespace BallPhysics;

namespace {

constexpr double kEps = 1e-6;

DragSample sample(double t, double x, double y)
{
    return DragSample{t, x, y};
}

}  // namespace

class PhysicsTest : public QObject
{
    Q_OBJECT

private slots:
    void trimTrailDropsOldSamples();
    void releaseStaleHoldIsGentle();
    void releaseSlowDragIsGentle();
    void releaseFastFlickDirectionAndSpeed();
    void releaseSpeedIsMonotonicAndClamped();
    void releaseDirectionIsNormalised();
    void floorContactBouncesAndAppliesFriction();
    void wallContactKeepsTangentSpeed();
    void lowNormalSpeedSticksToSurface();
    void restingDetectionOnContacts();
    void throwStepGravityAndFloorClamp();
    void throwStepCeilingCanBeDisabled();
    void throwFrameSubstepsPreventTunnelling();
    void multiScreenAllowsCrossingSeam();
    void singleScreenBouncesAtEdge();
    void lockScreenConfinesToChosenScreen();
    void outOfRangeLockScreenIsIgnored();
    void landingSquashMapping();
    void squashCurveShape();
    void flightTiltAngles();
    void tiltRecoveryConverges();
    void slingshotScaling();
    void throwVelocityUsesAnchorAndSoftClamp();
    void impactThreshold();
    void springStepOverdamped();
};

void PhysicsTest::trimTrailDropsOldSamples()
{
    const QVector<DragSample> trail = {
        sample(0, 0, 0), sample(60, 10, 0), sample(120, 30, 0), sample(190, 60, 0)
    };
    const QVector<DragSample> trimmed = trimTrail(trail, 210.0);   // cutoff = 10 ms -> drops t=0
    QCOMPARE(trimmed.size(), 3);
    QCOMPARE(trimmed.first().t, 60.0);
    // Nothing to drop returns the input untouched.
    const QVector<DragSample> all = trimTrail(trail, 150.0);
    QCOMPARE(all.size(), 4);
}

void PhysicsTest::releaseStaleHoldIsGentle()
{
    // Pointer stopped moving 250 ms before release -> no residual velocity.
    const QVector<DragSample> trail = {
        sample(0, 0, 0), sample(40, 120, 0), sample(80, 260, 0)
    };
    QVERIFY(!estimateReleaseVelocity(trail, 400.0).has_value());
    QVERIFY(!estimateReleaseVelocity({}, 100.0).has_value());
    // Too short a window cannot be estimated either.
    const QVector<DragSample> tiny = {sample(90, 0, 0), sample(95, 40, 0)};
    QVERIFY(!estimateReleaseVelocity(tiny, 95.0).has_value());
}

void PhysicsTest::releaseSlowDragIsGentle()
{
    // 40 px in 150 ms -> well below the 500 px/s dead zone.
    const QVector<DragSample> trail = {
        sample(0, 0, 0), sample(50, 10, 0), sample(100, 20, 0), sample(150, 40, 0)
    };
    QVERIFY(!estimateReleaseVelocity(trail, 160.0).has_value());
}

void PhysicsTest::releaseFastFlickDirectionAndSpeed()
{
    // 300 px to the right in 100 ms = 3000 px/s raw; soft clamp caps it at
    // 3600*(1-e^(-3000/3600)) ~= 2035 px/s.
    const QVector<DragSample> trail = {
        sample(0, 0, 0), sample(25, 75, 0), sample(50, 150, 0),
        sample(75, 225, 0), sample(100, 300, 0)
    };
    const auto v = estimateReleaseVelocity(trail, 110.0);
    QVERIFY(v.has_value());
    QVERIFY(v->x() > 1500.0);
    QVERIFY(v->x() <= kMaxThrowSpeed + kEps);
    QVERIFY(qAbs(v->y()) < 1e-9);
    const double speed = std::hypot(v->x(), v->y());
    QVERIFY(qAbs(speed - softClampSpeed(3000.0)) < 1.0);
}

void PhysicsTest::releaseSpeedIsMonotonicAndClamped()
{
    QVector<DragSample> medium;
    QVector<DragSample> fast;
    QVector<DragSample> insane;
    for (int i = 0; i <= 4; ++i) {
        const double t = i * 25.0;
        medium.append(sample(t, i * 40.0, 0));       // 1600 px/s
        fast.append(sample(t, i * 75.0, 0));         // 3000 px/s
        insane.append(sample(t, i * 20000.0, 0));    // absurd speed
    }
    const auto vm = estimateReleaseVelocity(medium, 105.0);
    const auto vf = estimateReleaseVelocity(fast, 105.0);
    const auto vi = estimateReleaseVelocity(insane, 105.0);
    QVERIFY(vm && vf && vi);
    QVERIFY(std::hypot(vf->x(), vf->y()) > std::hypot(vm->x(), vm->y()));
    // Even an absurd flick stays below the soft cap (throwPower = 1).
    QVERIFY(std::hypot(vi->x(), vi->y()) <= kMaxThrowSpeed + kEps);

    // throwPower scales the launch speed linearly.
    Params strong;
    strong.throwPower = 1.5;
    const auto vfStrong = estimateReleaseVelocity(fast, 105.0, strong);
    QVERIFY(vfStrong.has_value());
    QVERIFY(qAbs(std::hypot(vfStrong->x(), vfStrong->y())
                 - std::hypot(vf->x(), vf->y()) * 1.5) < 0.01);
}

void PhysicsTest::releaseDirectionIsNormalised()
{
    // 3-4-5 triangle: 300 px right, 400 px down in 100 ms.
    QVector<DragSample> trail;
    for (int i = 0; i <= 4; ++i) {
        const double k = i / 4.0;
        trail.append(sample(i * 25.0, 300.0 * k, 400.0 * k));
    }
    const auto v = estimateReleaseVelocity(trail, 105.0);
    QVERIFY(v.has_value());
    const double len = std::hypot(v->x(), v->y());
    QVERIFY(len > kDeadZoneSpeed);
    QVERIFY(qAbs(v->x() / len - 0.6) < 1e-6);
    QVERIFY(qAbs(v->y() / len - 0.8) < 1e-6);
}

void PhysicsTest::floorContactBouncesAndAppliesFriction()
{
    Params p;
    const double dt = 0.016;
    const ContactResult r = resolveContact(QPointF(100.0, 1000.0), Edge::Floor, p, dt);
    QVERIFY(qAbs(r.v.y() + 780.0) < 1e-6);                       // 1000 * 0.78 upwards
    QVERIFY(qAbs(r.v.x() - 100.0 * (1.0 - 2.5 * dt)) < 1e-6);    // friction decay
    QVERIFY(qAbs(r.normalSpeed - 780.0) < 1e-6);
    QVERIFY(qAbs(r.tangentSpeed - 96.0) < 1e-6);
}

void PhysicsTest::wallContactKeepsTangentSpeed()
{
    Params p;
    const double dt = 0.016;
    const ContactResult r = resolveContact(QPointF(-800.0, 300.0), Edge::Left, p, dt);
    QVERIFY(qAbs(r.v.x() - 624.0) < 1e-6);                       // bounced to the right
    QVERIFY(qAbs(r.v.y() - 300.0 * (1.0 - 2.5 * dt)) < 1e-6);    // vertical decays as tangent
}

void PhysicsTest::lowNormalSpeedSticksToSurface()
{
    Params p;
    // Normal component below 40 px/s is zeroed so resting bodies do not jitter.
    const ContactResult r = resolveContact(QPointF(0.0, 30.0), Edge::Floor, p, 0.016);
    QVERIFY(qAbs(r.v.y()) < 1e-9);
    QVERIFY(qAbs(r.normalSpeed) < 1e-9);
}

void PhysicsTest::restingDetectionOnContacts()
{
    QVERIFY(isRestingOnContacts({Edge::Floor}, QPointF(0.0, -0.5)));
    QVERIFY(!isRestingOnContacts({}, QPointF(0.0, 0.0)));
    QVERIFY(!isRestingOnContacts({Edge::Floor}, QPointF(20.0, 0.0)));    // sliding too fast
    QVERIFY(!isRestingOnContacts({Edge::Floor}, QPointF(0.0, -2.0)));    // still bouncing
    QVERIFY(isRestingOnContacts({Edge::Floor, Edge::Left}, QPointF(0.2, -0.2)));
}

void PhysicsTest::throwStepGravityAndFloorClamp()
{
    const Bounds b{0.0, 0.0, 500.0, 300.0};
    Params p;
    // Starts mid-air, moving right and slightly up: gravity must pull it down.
    const StepResult r = throwStep(BodyState{100.0, 100.0, 200.0, -100.0}, 0.016, b, p);
    QVERIFY(r.state.x > 100.0);
    QVERIFY(r.state.vy > -100.0);
    QVERIFY(!r.bounced);

    // Falls past the floor: clamped to maxY, bounces upward, floor recorded.
    const StepResult hit = throwStep(BodyState{100.0, 295.0, 0.0, 900.0}, 0.016, b, p);
    QVERIFY(qAbs(hit.state.y - b.maxY) < 1e-9);
    QVERIFY(hit.bounced);
    QVERIFY(hit.contacts.contains(Edge::Floor));
    QVERIFY(hit.hit.has_value());
    QCOMPARE(hit.hit->edge, Edge::Floor);
    QVERIFY(hit.hit->speed > 900.0);       // gravity was added before contact
    QVERIFY(hit.state.vy < 0.0);
    QVERIFY(!hit.atRest);
}

void PhysicsTest::throwStepCeilingCanBeDisabled()
{
    const Bounds b{0.0, 100.0, 500.0, 400.0};
    Params bounce;
    bounce.ceilingBounce = true;
    const StepResult r1 = throwStep(BodyState{100.0, 101.0, 0.0, -500.0}, 0.016, b, bounce);
    QVERIFY(r1.bounced);
    QVERIFY(r1.state.y >= b.minY - 1e-9);
    QVERIFY(r1.state.vy > 0.0);

    Params flyOut;
    flyOut.ceilingBounce = false;
    const StepResult r2 = throwStep(BodyState{100.0, 101.0, 0.0, -500.0}, 0.016, b, flyOut);
    QVERIFY(!r2.bounced);
    QVERIFY(r2.state.y < b.minY);
}

void PhysicsTest::throwFrameSubstepsPreventTunnelling()
{
    QCOMPARE(throwSubsteps(3000.0, 0.0, 0.016), 6);      // 48 px travel / 8 px
    QCOMPARE(throwSubsteps(100.0, 50.0, 0.016), 1);
    QCOMPARE(throwSubsteps(0.0, 0.0, 0.016), 1);
    QCOMPARE(throwSubsteps(1e9, 0.0, 0.016), kSubstepMax);

    const Bounds b{0.0, 0.0, 300.0, 200.0};
    Params p;
    // 48 px frame from x=280 would tunnel past maxX=192 without substeps.
    const StepResult r = throwFrame(BodyState{280.0, 50.0, 3000.0, 0.0}, 0.016, b, p);
    QVERIFY(r.bounced);
    QVERIFY(r.contacts.contains(Edge::Right));
    QVERIFY(r.state.x <= b.maxX + 1e-9);
    QVERIFY(r.state.x >= b.minX - 1e-9);
    QVERIFY(r.state.vx < 0.0);
}

void PhysicsTest::multiScreenAllowsCrossingSeam()
{
    const QVector<QRectF> areas = {
        QRectF(0, 0, 1920, 1040), QRectF(1920, 0, 1920, 1040)
    };
    const Space space = makeSpace(areas, areas, QSizeF(108, 108));
    Params p;
    p.gravity = 0.0;   // isolate horizontal behaviour
    // Body centre sits on screen 0, right edge crosses the seam: must pass through.
    const StepResult r = throwStepRegion(BodyState{1810.0, 300.0, 1000.0, 0.0}, 0.016,
                                         space, p);
    QVERIFY(!r.bounced);
    QVERIFY(r.state.x > 1812.0);
    QVERIFY(!r.contacts.contains(Edge::Right));

    // A few frames later the body centre crosses onto screen 1 and keeps flying right.
    StepResult cur = r;
    for (int i = 0; i < 3; ++i) {
        cur = throwStepRegion(cur.state, 0.016, space, p);
        QVERIFY(!cur.bounced);
    }
    QCOMPARE(cur.screen, 1);
    QVERIFY(cur.state.x > 1860.0);
}

void PhysicsTest::singleScreenBouncesAtEdge()
{
    const QRectF area(0, 0, 1920, 1040);
    const Space space = makeSpace({area}, {}, QSizeF(108, 108));
    Params p;
    p.gravity = 0.0;
    QCOMPARE(space.panels.size(), 1);           // falls back to areas
    QCOMPARE(screenOfBox(space, 100, 100), 0);
    const StepResult r = throwStepRegion(BodyState{1810.0, 300.0, 1000.0, 0.0}, 0.016,
                                         space, p);
    QVERIFY(r.bounced);
    QVERIFY(r.contacts.contains(Edge::Right));
    QVERIFY(r.hit.has_value());
    QCOMPARE(r.hit->edge, Edge::Right);
    QVERIFY(qAbs(r.state.x - 1812.0) < 1e-9);     // single step clamps to 1920 - 108 = 1812
    QVERIFY(qAbs(r.state.vx + 780.0) < 1e-6);

    // The multi-substep frame path moves away from the wall in the same frame.
    const StepResult f = throwFrame(BodyState{1810.0, 300.0, 1000.0, 0.0}, 0.016, boundsIn(area, QSizeF(108, 108)), p);
    QVERIFY(f.bounced);
    QVERIFY(f.state.x < 1812.0);
}

void PhysicsTest::lockScreenConfinesToChosenScreen()
{
    const QVector<QRectF> areas = {
        QRectF(0, 0, 1920, 1040), QRectF(1920, 0, 1920, 1040)
    };
    const Space space = makeSpace(areas, areas, QSizeF(108, 108));
    Params p;
    p.gravity = 0.0;
    // Locked to screen 0: the seam acts like a wall even though screen 1 exists.
    const StepResult r = throwStepRegion(BodyState{1800.0, 300.0, 3000.0, 0.0}, 0.016,
                                         space, p, 0);
    QVERIFY(r.bounced);
    QVERIFY(r.contacts.contains(Edge::Right));
    QVERIFY(r.state.x <= 1812.0 + 1e-9);
    QVERIFY(qAbs(r.state.vx + 2340.0) < 1e-6);   // 3000 * 0.78, mirrored
}

void PhysicsTest::outOfRangeLockScreenIsIgnored()
{
    const QVector<QRectF> areas = {
        QRectF(0, 0, 1920, 1040), QRectF(1920, 0, 1920, 1040)
    };
    const Space space = makeSpace(areas, areas, QSizeF(108, 108));
    Params p;
    p.gravity = 0.0;
    // Monitor unplugged mid-flight: fall back to unlocked crossing.
    const StepResult r = throwStepRegion(BodyState{1810.0, 300.0, 1000.0, 0.0}, 0.016,
                                         space, p, 7);
    QVERIFY(!r.bounced);
    QVERIFY(r.state.x > 1812.0);
}

void PhysicsTest::landingSquashMapping()
{
    QVERIFY(qAbs(landingSquash(0.0) - 0.80) < kEps);
    QVERIFY(qAbs(landingSquash(300.0) - 0.80) < kEps);
    QVERIFY(qAbs(landingSquash(900.0) - 0.775) < kEps);
    QVERIFY(qAbs(landingSquash(1500.0) - 0.55) < kEps);
    QVERIFY(qAbs(landingSquash(5000.0) - 0.55) < kEps);
    // Monotonic non-increasing between soft and hard speed.
    double prev = landingSquash(0.0);
    for (double s = 100.0; s <= 2000.0; s += 100.0) {
        const double cur = landingSquash(s);
        QVERIFY(cur <= prev + kEps);
        QVERIFY(cur >= 0.55 - kEps && cur <= 0.80 + kEps);
        prev = cur;
    }
}

void PhysicsTest::squashCurveShape()
{
    const double depth = 0.55;
    QVERIFY(qAbs(squashScale(0.0, depth) - 1.0) < kEps);
    QVERIFY(qAbs(squashScale(0.45, depth) - depth) < kEps);
    QVERIFY(qAbs(squashScale(1.0, depth) - 1.0) < kEps);
    // Compression phase decreases monotonically.
    double prev = squashScale(0.0, depth);
    for (double u = 0.05; u <= 0.45; u += 0.05) {
        const double cur = squashScale(u, depth);
        QVERIFY(cur < prev + kEps);
        prev = cur;
    }
    // Rebound overshoots slightly above 1 and never exceeds the 1.12 cap.
    double peak = 0.0;
    for (double u = 0.45; u <= 1.0; u += 0.01) {
        peak = std::max(peak, squashScale(u, depth));
    }
    QVERIFY(peak > 1.0);
    QVERIFY(peak <= 1.12 + kEps);
    // The lighter landing (depth 0.8) is shallower throughout.
    QVERIFY(squashScale(0.45, 0.80) > squashScale(0.45, 0.55));
}

void PhysicsTest::flightTiltAngles()
{
    QVERIFY(qAbs(flightTiltDeg(1000.0, 0.0) - 90.0) < kEps);      // flying right -> head right
    QVERIFY(qAbs(flightTiltDeg(-1000.0, 0.0) + 90.0) < kEps);     // flying left
    QVERIFY(qAbs(flightTiltDeg(0.0, -1000.0)) < kEps);            // flying up -> upright
    QVERIFY(qAbs(std::abs(flightTiltDeg(0.0, 1000.0)) - 180.0) < kEps); // straight down
    QVERIFY(qAbs(flightTiltDeg(0.0, 0.0)) < kEps);                // no velocity -> upright
    // Only direction matters, not magnitude.
    QVERIFY(qAbs(flightTiltDeg(50.0, 50.0) - flightTiltDeg(2000.0, 2000.0)) < kEps);
}

void PhysicsTest::tiltRecoveryConverges()
{
    const double oneStep = easeTiltDeg(90.0, 0.0, 1.0 / 60.0);
    QVERIFY(oneStep < 90.0 && oneStep > 50.0);
    double tilt = 90.0;
    for (int i = 0; i < 120; ++i) {
        tilt = easeTiltDeg(tilt, 0.0, 1.0 / 60.0);
    }
    QVERIFY(qAbs(tilt) < 0.05);
    QCOMPARE(tilt, 0.0);
    // Negative dt never moves backwards.
    QCOMPARE(easeTiltDeg(45.0, 0.0, -1.0), 45.0);
}

void PhysicsTest::slingshotScaling()
{
    QVERIFY(qAbs(slingshotRefDist(108.0) - 64.8) < kEps);
    QVERIFY(qAbs(slingshotPower(64.8, 108.0) - 1.0) < kEps);
    QVERIFY(qAbs(slingshotPower(129.6, 108.0) - 2.0) < kEps);
    QCOMPARE(slingshotPower(0.0, 108.0), 0.0);
    QCOMPARE(slingshotPower(50.0, 0.0), 0.0);

    // Pulling left launches right; pulling down launches up.
    QVERIFY(qAbs(pullAngleDeg(-100.0, 0.0)) < kEps);
    QVERIFY(qAbs(pullAngleDeg(0.0, 100.0) - 90.0) < kEps);

    const QPointF up = slingshotVelocity(90.0, 1.0, 1.0);
    QVERIFY(qAbs(up.x()) < 1e-6);
    QVERIFY(qAbs(up.y() + 1200.0) < 1e-6);
    const QPointF up2 = slingshotVelocity(90.0, 2.0, 1.0);
    QVERIFY(qAbs(up2.y() + 2400.0) < 1e-6);
    const QPointF zero = slingshotVelocity(45.0, 0.0, 1.0);
    QCOMPARE(zero.x(), 0.0);
    QCOMPARE(zero.y(), 0.0);
}

void PhysicsTest::throwVelocityUsesAnchorAndSoftClamp()
{
    const QPointF right = throwVelocity(0.0, 1.0);
    QVERIFY(qAbs(right.x() - softClampSpeed(1200.0)) < 1e-6);
    QVERIFY(qAbs(right.y()) < 1e-6);
    const QPointF up = throwVelocity(90.0, 1.0);
    QVERIFY(qAbs(up.y() + softClampSpeed(1200.0)) < 1e-6);
    QVERIFY(softClampSpeed(1200.0) < 1200.0);   // soft clamp always bites
    QVERIFY(softClampSpeed(1e9) <= kMaxThrowSpeed + kEps);
    QVERIFY(softClampSpeed(1e9) > kMaxThrowSpeed - 1.0);
    QCOMPARE(softClampSpeed(0.0), 0.0);
    QCOMPARE(softClampSpeed(-10.0), 0.0);
}

void PhysicsTest::impactThreshold()
{
    QVERIFY(!impactReady(1199.0));
    QVERIFY(impactReady(1200.0));
    QVERIFY(impactReady(5000.0));
    QVERIFY(!impactReady(5000.0, false));
}

void PhysicsTest::springStepOverdamped()
{
    // Overdamped spring: no overshoot, converges to the target.
    double x = 0.0;
    double v = 0.0;
    const double dt = 1.0 / 60.0;
    double maxX = 0.0;
    for (int i = 0; i < 120; ++i) {
        v = springStep(v, x, 100.0, dt, 1.0);
        x += v * dt;
        maxX = std::max(maxX, x);
    }
    QVERIFY(x > 99.0 && x <= 100.0 + 1e-6);
    QVERIFY(maxX <= 100.0 + 1e-6);
}

QTEST_GUILESS_MAIN(PhysicsTest)
#include "physics_test.moc"