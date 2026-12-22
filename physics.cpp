#include "physics.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace BallPhysics {

namespace {

constexpr double kRadToDeg = 180.0 / 3.14159265358979323846;
constexpr double kDegToRad = 3.14159265358979323846 / 180.0;

struct Normal
{
    double nx = 0.0;
    double ny = 0.0;
};

Normal normalFor(Edge edge)
{
    switch (edge) {
    case Edge::Left:    return {1.0, 0.0};
    case Edge::Right:   return {-1.0, 0.0};
    case Edge::Ceiling: return {0.0, 1.0};
    case Edge::Floor:   return {0.0, -1.0};
    }
    return {0.0, 0.0};
}

bool pointInRect(const QRectF &r, double x, double y)
{
    return x >= r.x() && x < r.x() + r.width()
           && y >= r.y() && y < r.y() + r.height();
}

int indexAtPoint(const QVector<QRectF> &rects, double x, double y)
{
    for (int i = 0; i < rects.size(); ++i) {
        if (pointInRect(rects.at(i), x, y)) {
            return i;
        }
    }
    return -1;
}

double distToRectSq(const QRectF &r, double x, double y)
{
    const double dx = std::max({r.x() - x, 0.0, x - (r.x() + r.width())});
    const double dy = std::max({r.y() - y, 0.0, y - (r.y() + r.height())});
    return dx * dx + dy * dy;
}

int nearestIndex(const QVector<QRectF> &rects, double x, double y)
{
    int best = -1;
    double bestD = std::numeric_limits<double>::infinity();
    for (int i = 0; i < rects.size(); ++i) {
        const double d = distToRectSq(rects.at(i), x, y);
        if (d < bestD) {
            bestD = d;
            best = i;
        }
    }
    return best;
}

void mergeContacts(QVector<Edge> &into, const QVector<Edge> &from)
{
    for (Edge edge : from) {
        if (!into.contains(edge)) {
            into.append(edge);
        }
    }
}

}  // namespace

// ---------------- 边界构造 ----------------

Bounds boundsIn(const QRectF &area, const QSizeF &bodySize)
{
    Bounds b;
    b.minX = area.x();
    b.minY = area.y();
    b.maxX = area.x() + area.width() - bodySize.width();
    b.maxY = area.y() + area.height() - bodySize.height();
    return b;
}

Space makeSpace(const QVector<QRectF> &workAreas, const QVector<QRectF> &panels,
                const QSizeF &bodySize)
{
    Space space;
    space.areas = workAreas;
    space.panels = (panels.size() == workAreas.size()) ? panels : workAreas;
    space.bodySize = bodySize;
    space.bounds.reserve(workAreas.size());
    for (const QRectF &area : workAreas) {
        space.bounds.append(boundsIn(area, bodySize));
    }
    return space;
}

int screenOfBox(const Space &space, double x, double y)
{
    if (space.areas.isEmpty()) {
        return -1;
    }
    const double cx = x + space.bodySize.width() * 0.5;
    const double cy = y + space.bodySize.height() * 0.5;
    const int hit = indexAtPoint(space.areas, cx, cy);
    return hit >= 0 ? hit : nearestIndex(space.areas, cx, cy);
}

// ---------------- 甩抛初速估算 ----------------

QVector<DragSample> trimTrail(const QVector<DragSample> &trail, double nowMs)
{
    const double cutoff = nowMs - kTrailKeepMs;
    int i = 0;
    while (i < trail.size() && trail.at(i).t < cutoff) {
        ++i;
    }
    return i == 0 ? trail : trail.mid(i);
}

QPointF throwVelocity(double angleDeg, double power)
{
    const double speed = softClampSpeed(power * kThrowSpeedAnchor);
    const double rad = angleDeg * kDegToRad;
    return QPointF(std::cos(rad) * speed, -std::sin(rad) * speed);
}

double slingshotRefDist(double bodySize)
{
    return bodySize > 0.0 ? bodySize * kSlingshotRefRatio : 0.0;
}

double slingshotPower(double pullDist, double bodySize)
{
    const double ref = slingshotRefDist(bodySize);
    if (!(ref > 0.0) || !(pullDist > 0.0) || !std::isfinite(pullDist)) {
        return 0.0;
    }
    return pullDist / ref;
}

double pullAngleDeg(double pullX, double pullY)
{
    return std::atan2(pullY, -pullX) * kRadToDeg;
}

QPointF slingshotVelocity(double angleDeg, double power, double throwPower)
{
    const double speed = kThrowSpeedAnchor * std::max(0.0, power) * std::max(0.0, throwPower);
    if (speed == 0.0) {
        return QPointF(0.0, 0.0);
    }
    const double rad = angleDeg * kDegToRad;
    return QPointF(std::cos(rad) * speed, -std::sin(rad) * speed);
}

std::optional<QPointF> estimateReleaseVelocity(const QVector<DragSample> &trail,
                                               double nowMs, const Params &params)
{
    if (trail.isEmpty()) {
        return std::nullopt;
    }
    const DragSample &last = trail.last();
    if (nowMs - last.t > kReleaseStaleMs) {
        return std::nullopt;
    }
    QVector<DragSample> win;
    win.reserve(trail.size());
    for (const DragSample &s : trail) {
        if (nowMs - s.t <= kReleaseWindowMs) {
            win.append(s);
        }
    }
    if (win.size() < 2) {
        return std::nullopt;
    }
    const DragSample &first = win.first();
    const DragSample &finalSample = win.last();
    const double spanMs = finalSample.t - first.t;
    if (spanMs < kMinSpanMs) {
        return std::nullopt;
    }
    const double baseVx = ((finalSample.x - first.x) / spanMs) * 1000.0;
    const double baseVy = ((finalSample.y - first.y) / spanMs) * 1000.0;
    const double baseSpeed = std::hypot(baseVx, baseVy);
    if (baseSpeed < 1e-6) {
        return std::nullopt;
    }

    // 分段速度（过密采样向前合并，dt 下限 SEG_MIN_DT_MS）
    struct SegSpeed
    {
        double speed;
        double tEnd;
    };
    QVector<SegSpeed> segSpeeds;
    double px = first.x;
    double py = first.y;
    double pt = first.t;
    for (int i = 1; i < win.size(); ++i) {
        const DragSample &s = win.at(i);
        const double dt = s.t - pt;
        if (dt >= kSegMinDtMs) {
            segSpeeds.append({(std::hypot(s.x - px, s.y - py) / dt) * 1000.0, s.t});
            px = s.x;
            py = s.y;
            pt = s.t;
        }
    }
    double peakSpeed = baseSpeed;
    for (const SegSpeed &seg : segSpeeds) {
        peakSpeed = std::max(peakSpeed, seg.speed);
    }
    if (segSpeeds.isEmpty()) {
        peakSpeed = baseSpeed;
    }

    // 末段加速度：末段峰值速度相对首段的斜率，仍在加速的甩动据此放大初速
    double accel = 0.0;
    if (segSpeeds.size() >= 2) {
        const SegSpeed &lastSeg = segSpeeds.last();
        const SegSpeed &firstSeg = segSpeeds.first();
        accel = (lastSeg.speed - firstSeg.speed)
                / std::max((lastSeg.tEnd - firstSeg.tEnd) / 1000.0, kMinSpanMs / 1000.0);
    }
    const double speedBeforeClamp =
        ((1.0 - kPeakWeight) * baseSpeed + kPeakWeight * peakSpeed)
        * (1.0 + std::min(std::max(accel, 0.0) / kAccelRef, 1.0) * kAccelGainMax);
    const double speed = softClampSpeed(speedBeforeClamp) * params.throwPower;
    if (speed < kDeadZoneSpeed) {
        return std::nullopt;
    }
    return QPointF((baseVx / baseSpeed) * speed, (baseVy / baseSpeed) * speed);
}

// ---------------- 弹簧 / 软钳速 ----------------

double softClampSpeed(double speed)
{
    if (speed <= 0.0) {
        return 0.0;
    }
    return kMaxThrowSpeed * (1.0 - std::exp(-speed / kMaxThrowSpeed));
}

double springStep(double v, double x, double target, double dt, double power)
{
    return v + ((target - x) * kSpringK - v * kSpringC) * power * dt;
}

// ---------------- 接触求解 ----------------

ContactResult resolveContact(QPointF v, Edge edge, const Params &params, double dt)
{
    const Normal n = normalFor(edge);
    const double nx = n.nx;
    const double ny = n.ny;
    const double tx = -ny;
    const double ty = nx;
    const double vn = v.x() * nx + v.y() * ny;
    const double vt = v.x() * tx + v.y() * ty;
    // 法向速度低于阈值就归零：否则重力持续压向同一面时每帧都被反弹回去，表现为贴面抖动。
    const double normalSpeed = std::abs(vn) < kRestNormal ? 0.0 : std::abs(vn) * params.restitution;
    // 切向只衰减、不改方向：撞墙时它是 vy，落地与撞顶时它是 vx。
    const double tangentSpeed = vt * std::max(0.0, 1.0 - params.groundFriction * dt);
    ContactResult out;
    out.v = QPointF(normalSpeed * nx + tangentSpeed * tx,
                    normalSpeed * ny + tangentSpeed * ty);
    out.normalSpeed = normalSpeed;
    out.tangentSpeed = tangentSpeed;
    return out;
}

bool isRestingOnContacts(const QVector<Edge> &contacts, QPointF v)
{
    if (contacts.isEmpty()) {
        return false;
    }
    for (Edge edge : contacts) {
        const Normal n = normalFor(edge);
        const double normal = std::abs(v.x() * n.nx + v.y() * n.ny);
        const double tangent = std::abs(v.x() * -n.ny + v.y() * n.nx);
        if (!(normal < kRestNormalEps && tangent < kRestTangent)) {
            return false;
        }
    }
    return true;
}

// ---------------- 积分 ----------------

StepResult throwStep(const BodyState &s, double dtRaw, const Bounds &b, const Params &params)
{
    const double dt = std::min(std::max(dtRaw, 0.0), kMaxStepDt);
    double x = s.x;
    double y = s.y;
    double vx = s.vx;
    double vy = s.vy;
    vy += params.gravity * dt;
    x += vx * dt;
    y += vy * dt;

    bool bounced = false;
    std::optional<ThrowHit> hit;
    QVector<Edge> contacts;
    auto record = [&](Edge edge, double speed) {
        contacts.append(edge);
        if (!hit || speed > hit->speed) {
            hit = ThrowHit{edge, speed};
        }
    };

    if (x < b.minX) {
        record(Edge::Left, std::abs(vx));
        x = b.minX;
        const ContactResult out = resolveContact(QPointF(vx, vy), Edge::Left, params, dt);
        vx = out.v.x();
        vy = out.v.y();
        bounced = true;
    } else if (x > b.maxX) {
        record(Edge::Right, std::abs(vx));
        x = b.maxX;
        const ContactResult out = resolveContact(QPointF(vx, vy), Edge::Right, params, dt);
        vx = out.v.x();
        vy = out.v.y();
        bounced = true;
    }
    if (y < b.minY) {
        // ceilingBounce=false：顶部无边界，不夹不弹——球飞出屏幕顶部，靠重力落回
        if (params.ceilingBounce) {
            record(Edge::Ceiling, std::abs(vy));
            y = b.minY;
            const ContactResult out = resolveContact(QPointF(vx, vy), Edge::Ceiling, params, dt);
            vx = out.v.x();
            vy = out.v.y();
            bounced = true;
        }
    } else if (y >= b.maxY) {
        record(Edge::Floor, std::abs(vy));
        y = b.maxY;
        const ContactResult out = resolveContact(QPointF(vx, vy), Edge::Floor, params, dt);
        vx = out.v.x();
        vy = out.v.y();
        bounced = true;
    }

    StepResult res;
    res.state = BodyState{x, y, vx, vy};
    res.bounced = bounced;
    res.atRest = isRestingOnContacts(contacts, QPointF(vx, vy));
    res.hit = hit;
    res.contacts = contacts;
    return res;
}

StepResult throwStepRegion(const BodyState &s, double dtRaw, const Space &space,
                           const Params &params, int lockScreen)
{
    const double dt = std::min(std::max(dtRaw, 0.0), kMaxStepDt);
    double x = s.x;
    double y = s.y;
    double vx = s.vx;
    double vy = s.vy;
    vy += params.gravity * dt;
    x += vx * dt;
    y += vy * dt;

    StepResult res;
    if (space.areas.isEmpty()) {
        res.state = BodyState{x, y, vx, vy};
        return res;
    }

    bool bounced = false;
    std::optional<ThrowHit> hit;
    QVector<Edge> contacts;
    auto record = [&](Edge edge, double speed) {
        contacts.append(edge);
        if (!hit || speed > hit->speed) {
            hit = ThrowHit{edge, speed};
        }
    };

    // 锁定屏（confineToScreen）：索引越界（飞行途中拔掉显示器）即视为不锁定
    const bool locked = lockScreen >= 0 && lockScreen < space.areas.size();
    auto pick = [&](int i) { return locked ? lockScreen : i; };
    auto panelAt = [&](int i) -> const QRectF & {
        const int k = pick(i);
        if (space.panels.size() == space.areas.size()) {
            return space.panels.at(k);
        }
        return space.areas.at(k);
    };

    // 横向：边界来自身体中心所在屏，放行与否看缝外同高度处有没有像素
    int cur = screenOfBox(space, x, y);
    if (cur < 0) {
        cur = 0;
    }
    const Bounds &b0 = space.bounds.at(pick(cur));
    const QRectF pa = panelAt(cur);
    const double cy = y + space.bodySize.height() * 0.5;
    if (x < b0.minX) {
        if (locked || indexAtPoint(space.panels, pa.x() - 1.0, cy) < 0) {
            record(Edge::Left, std::abs(vx));
            x = b0.minX;
            const ContactResult out = resolveContact(QPointF(vx, vy), Edge::Left, params, dt);
            vx = out.v.x();
            vy = out.v.y();
            bounced = true;
        }
    } else if (x > b0.maxX) {
        if (locked || indexAtPoint(space.panels, pa.x() + pa.width(), cy) < 0) {
            record(Edge::Right, std::abs(vx));
            x = b0.maxX;
            const ContactResult out = resolveContact(QPointF(vx, vy), Edge::Right, params, dt);
            vx = out.v.x();
            vy = out.v.y();
            bounced = true;
        }
    }

    // 纵向：横向若被夹回，身体中心可能已换屏，重新定位
    cur = screenOfBox(space, x, y);
    if (cur < 0) {
        cur = 0;
    }
    const Bounds &b1 = space.bounds.at(pick(cur));
    const QRectF pa2 = panelAt(cur);
    const double cx = x + space.bodySize.width() * 0.5;
    if (y < b1.minY) {
        // ceilingBounce=false：顶部无边界，不夹不弹——球飞出屏幕顶部，靠重力落回
        if (params.ceilingBounce
            && (locked || indexAtPoint(space.panels, cx, pa2.y() - 1.0) < 0)) {
            record(Edge::Ceiling, std::abs(vy));
            y = b1.minY;
            const ContactResult out = resolveContact(QPointF(vx, vy), Edge::Ceiling, params, dt);
            vx = out.v.x();
            vy = out.v.y();
            bounced = true;
        }
    } else if (y >= b1.maxY) {
        // 下方还有一块屏（上下排布的桌面）⇒ 不当地面，继续往下掉
        if (locked || indexAtPoint(space.panels, cx, pa2.y() + pa2.height()) < 0) {
            record(Edge::Floor, std::abs(vy));
            y = b1.maxY;
            const ContactResult out = resolveContact(QPointF(vx, vy), Edge::Floor, params, dt);
            vx = out.v.x();
            vy = out.v.y();
            bounced = true;
        }
    }

    int finalScreen = screenOfBox(space, x, y);
    res.state = BodyState{x, y, vx, vy};
    res.screen = pick(finalScreen < 0 ? 0 : finalScreen);
    res.bounced = bounced;
    res.atRest = isRestingOnContacts(contacts, QPointF(vx, vy));
    res.hit = hit;
    res.contacts = contacts;
    return res;
}

int throwSubsteps(double vx, double vy, double dt)
{
    const double travel = std::hypot(vx, vy) * std::min(std::max(dt, 0.0), kMaxStepDt);
    if (!(travel > kSubstepPx)) {
        return 1;
    }
    return std::min(kSubstepMax, int(std::ceil(travel / kSubstepPx)));
}

StepResult throwFrame(const BodyState &s, double dtRaw, const Bounds &b, const Params &params)
{
    const int substeps = throwSubsteps(s.vx, s.vy, dtRaw);
    if (substeps == 1) {
        return throwStep(s, dtRaw, b, params);
    }
    const double subDt = std::min(std::max(dtRaw, 0.0), kMaxStepDt) / substeps;
    StepResult res = throwStep(s, subDt, b, params);
    bool bounced = res.bounced;
    std::optional<ThrowHit> hit = res.hit;
    QVector<Edge> contacts = res.contacts;
    for (int i = 1; i < substeps && !res.atRest; ++i) {
        res = throwStep(res.state, subDt, b, params);
        if (res.bounced) {
            bounced = true;
        }
        if (res.hit && (!hit || res.hit->speed > hit->speed)) {
            hit = res.hit;
        }
        mergeContacts(contacts, res.contacts);
    }
    res.bounced = bounced;
    res.hit = hit;
    res.contacts = contacts;
    return res;
}

StepResult throwFrameRegion(const BodyState &s, double dtRaw, const Space &space,
                            const Params &params, int lockScreen)
{
    const int substeps = throwSubsteps(s.vx, s.vy, dtRaw);
    if (substeps == 1) {
        return throwStepRegion(s, dtRaw, space, params, lockScreen);
    }
    const double subDt = std::min(std::max(dtRaw, 0.0), kMaxStepDt) / substeps;
    StepResult res = throwStepRegion(s, subDt, space, params, lockScreen);
    bool bounced = res.bounced;
    std::optional<ThrowHit> hit = res.hit;
    QVector<Edge> contacts = res.contacts;
    for (int i = 1; i < substeps && !res.atRest; ++i) {
        res = throwStepRegion(res.state, subDt, space, params, lockScreen);
        if (res.bounced) {
            bounced = true;
        }
        if (res.hit && (!hit || res.hit->speed > hit->speed)) {
            hit = res.hit;
        }
        mergeContacts(contacts, res.contacts);
    }
    res.bounced = bounced;
    res.hit = hit;
    res.contacts = contacts;
    return res;
}

// ---------------- 姿态（挤压 / 倾斜） ----------------

double landingSquash(double impactSpeed)
{
    const double t = std::min(
        std::max((std::abs(impactSpeed) - kSquashSoftSpeed)
                     / (kSquashHardSpeed - kSquashSoftSpeed),
                 0.0),
        1.0);
    return std::min(kSquashLightDepth, 1.0 - t * (1.0 - kSquashHeavyDepth));
}

double squashScale(double u, double squash)
{
    if (u < 0.45) {
        const double p = u / 0.45;
        return 1.0 - (1.0 - squash) * p * p;
    }
    const double p = (u - 0.45) / 0.55;
    // easeOutBack 的标准过冲系数
    constexpr double c1 = 1.70158;
    constexpr double c3 = c1 + 1.0;
    const double f = 1.0 + c3 * std::pow(p - 1.0, 3) + c1 * std::pow(p - 1.0, 2);
    return std::min(1.12, squash + (1.0 - squash) * std::max(f, 0.0));
}

namespace {

double headingToTilt(double vx, double vy)
{
    double deg = std::atan2(vy, vx) * kRadToDeg + 90.0;
    while (deg > 180.0) {
        deg -= 360.0;
    }
    while (deg <= -180.0) {
        deg += 360.0;
    }
    return deg;
}

}  // namespace

double flightTiltDeg(double vx, double vy)
{
    if (vx == 0.0 && vy == 0.0) {
        return 0.0;
    }
    return headingToTilt(vx, vy);
}

double easeTiltDeg(double current, double target, double dt)
{
    const double alpha = 1.0 - std::exp(-kTiltRecoverHz * std::max(0.0, dt));
    const double next = current + (target - current) * alpha;
    return std::abs(next - target) < 0.05 ? target : next;
}

bool impactReady(double speed, bool enabled)
{
    return enabled && speed >= kImpactMinSpeed;
}

}  // namespace BallPhysics