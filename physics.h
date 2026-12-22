#pragma once
// physics.h — 悬浮球物理层（移植自 dsh-pet shared/physics，仅依赖 Qt Core）
//
// 坐标约定：
//   · 物理层只认「球体盒」(body box) 左上角，单位 px，全局屏幕坐标（逻辑像素）；
//   · 与 FloatingBall 窗口左上角的换算：
//       bodyTopLeft = windowTopLeft + (m_windowSize - m_normalSize) / 2  // (34, 34)
//     所以窗口位置 = bodyTopLeft - (34, 34)，允许窗口透明余量伸出屏幕边缘；
//   · 速度 px/s，时间 s；所有函数无状态、不读时钟，同一输入必得同一输出。

#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QVector>

#include <optional>

namespace BallPhysics {

// ---------------- 默认常量（与 dsh-pet 保持一致；运行期以 Params 为准） ----------------
inline constexpr double kSpringK           = 200.0;   // 拖拽弹簧刚度
inline constexpr double kSpringC           = 30.0;    // 拖拽弹簧阻尼（ζ≈1.06，过阻尼不超调）
inline constexpr double kTrailKeepMs       = 200.0;   // 拖拽轨迹保留窗口
inline constexpr double kReleaseWindowMs   = 150.0;   // 初速估算窗口
inline constexpr double kReleaseStaleMs    = 150.0;   // 松手前停顿超过它 → 温柔放下
inline constexpr double kMinSpanMs         = 20.0;    // 窗口太短不可估算
inline constexpr double kSegMinDtMs        = 8.0;     // 分段速度最小 dt，防高频鼠标抖动放大
inline constexpr double kDeadZoneSpeed     = 500.0;   // 低于此速度不抛（px/s）
inline constexpr double kMaxThrowSpeed     = 3600.0;  // 软钳速渐近上限（px/s）
inline constexpr double kPeakWeight        = 0.5;     // 初速 = 端点均值 0.5 + 窗口峰值 0.5
inline constexpr double kAccelRef          = 8000.0;  // 参考加速度（px/s²）
inline constexpr double kAccelGainMax      = 0.6;     // 仍在加速时最多放大 60%
inline constexpr double kThrowSpeedAnchor  = 1200.0;  // 指令 / 弹弓 power=1 的锚点速度
inline constexpr double kSlingshotRefRatio = 0.6;     // 一倍弹弓力度 = 球体尺寸 × 0.6
inline constexpr double kSlingshotDoubleMs = 200.0;   // 两次按下的间隔小于它按弹弓算
inline constexpr double kRestNormal        = 40.0;    // 法向速度低于它贴面归零（防贴地抖动）
inline constexpr double kRestTangent       = 15.0;    // 切向低速即静止（px/s）
inline constexpr double kRestNormalEps     = 1.0;     // 判静止时法向容差
inline constexpr double kMaxStepDt         = 0.05;    // 单步最大 dt（s），防卡顿后巨帧
inline constexpr double kSubstepPx         = 8.0;     // 单帧位移超过它就拆子步
inline constexpr int    kSubstepMax        = 64;
inline constexpr double kSquashDurationMs  = 220.0;   // 一次压扁曲线总时长
inline constexpr double kSquashHeavyDepth  = 0.55;    // “重砸”压到 55% 高度
inline constexpr double kSquashLightDepth  = 0.80;    // “轻落”压到 80% 高度
inline constexpr double kSquashSoftSpeed   = 300.0;   // 低于它按轻落下限
inline constexpr double kSquashHardSpeed   = 1500.0;  // 达到它吃满最大下压
inline constexpr double kTiltRecoverHz     = 18.0;    // 落定后回正响应
inline constexpr double kImpactMinSpeed    = 1200.0;  // 撞击反馈门槛（可选）

// 运行期可调参数（建议 QSettings "physics/*" 持久化，或后续并入 actions.json 风格配置）
struct Params
{
    double gravity        = 1400.0;  // px/s²
    double restitution    = 0.78;    // 碰边恢复系数
    double groundFriction = 2.5;     // 接触面切向摩擦 /s
    bool   ceilingBounce  = true;    // 顶部是否反弹（false 可飞出屏顶再落回）
    double throwPower     = 1.0;     // 总力度：弹簧 K/C、甩抛初速整体缩放
    bool   dragSpring     = true;    // true=过阻尼弹簧跟手；false=刚性贴指针
    bool   flightTilt     = true;    // 飞行时身体朝速度向量倾斜
};

// ---------------- 基础类型 ----------------

// 一次指针采样：t 为毫秒（与 QElapsedTimer 同一时钟），x/y 为全局屏幕坐标
struct DragSample
{
    double t = 0.0;
    double x = 0.0;
    double y = 0.0;
};

// 球体盒左上角的允许活动范围
struct Bounds
{
    double minX = 0.0;
    double minY = 0.0;
    double maxX = 0.0;
    double maxY = 0.0;
};

// 抛体状态：x/y = 球体盒左上角；vx/vy = px/s
struct BodyState
{
    double x = 0.0;
    double y = 0.0;
    double vx = 0.0;
    double vy = 0.0;
};

enum class Edge
{
    Left,
    Right,
    Ceiling,
    Floor
};

struct ContactResult
{
    QPointF v;
    double normalSpeed = 0.0;   // 出射法向速度（≥0，沿法向外）
    double tangentSpeed = 0.0;  // 出射切向速度（带符号）
};

struct ThrowHit
{
    Edge edge = Edge::Floor;
    double speed = 0.0;         // 撞击前的法向速度绝对值（px/s）
};

struct StepResult
{
    BodyState state;
    int screen = -1;            // 身体中心所在屏（region 版本有效；单屏版本为 -1）
    bool bounced = false;
    bool atRest = false;        // 所有接触面贴住且切向低速 → 停止积分
    std::optional<ThrowHit> hit; // 同一步撞多条边时留最重的
    QVector<Edge> contacts;     // 本步接触到的边（落地压扁看 Floor）
};

// 多屏抛掷空间：逐屏 AABB（不用整个桌面外接矩形，不规则布局的空洞会变墙）
struct Space
{
    QVector<Bounds> bounds;   // 逐屏的球体盒允许范围（与 areas 同序）
    QVector<QRectF> areas;    // 逐屏 availableGeometry()
    QVector<QRectF> panels;   // 逐屏 geometry()（含任务栏带），缺省 = areas
    QSizeF bodySize;          // 球体盒尺寸
};

// ---------------- 边界构造 ----------------
Bounds boundsIn(const QRectF &area, const QSizeF &bodySize);
Space  makeSpace(const QVector<QRectF> &workAreas, const QVector<QRectF> &panels,
                 const QSizeF &bodySize);
// 球体盒中心所在屏，落空洞取最近屏；areas 为空返回 -1
int    screenOfBox(const Space &space, double x, double y);

// ---------------- 甩抛初速估算 ----------------
QVector<DragSample> trimTrail(const QVector<DragSample> &trail, double nowMs);
// 返回 nullopt = 温柔放下（轨迹空 / 停顿>150ms / 窗口<20ms / 速度<500px/s）
std::optional<QPointF> estimateReleaseVelocity(const QVector<DragSample> &trail,
                                               double nowMs,
                                               const Params &params = {});
// 指令抛掷：angleDeg 0=正右、逆时针为正；初速 = softClamp(power × 1200)
QPointF throwVelocity(double angleDeg, double power);

// ---------------- 弹弓（双击进入拉弓） ----------------
double  slingshotRefDist(double bodySize);                    // bodySize × 0.6
double  slingshotPower(double pullDist, double bodySize);     // 拉距 / 参考拉距，不设上限
double  pullAngleDeg(double pullX, double pullY);             // 拉向量 → 弹射方向（反向）
QPointF slingshotVelocity(double angleDeg, double power, double throwPower = 1.0);

// ---------------- 弹簧 / 软钳速 ----------------
double softClampSpeed(double speed);                          // cap×(1-e^(-s/cap))
double springStep(double v, double x, double target, double dt, double power = 1.0);

// ---------------- 接触求解与积分 ----------------
ContactResult resolveContact(QPointF v, Edge edge, const Params &params, double dt);
bool isRestingOnContacts(const QVector<Edge> &contacts, QPointF v);
int  throwSubsteps(double vx, double vy, double dt);
StepResult throwStep(const BodyState &s, double dt, const Bounds &b,
                     const Params &params = {});
StepResult throwStepRegion(const BodyState &s, double dt, const Space &space,
                           const Params &params = {}, int lockScreen = -1);
StepResult throwFrame(const BodyState &s, double dt, const Bounds &b,
                      const Params &params = {});
StepResult throwFrameRegion(const BodyState &s, double dt, const Space &space,
                            const Params &params = {}, int lockScreen = -1);

// ---------------- 姿态（挤压 / 倾斜） ----------------
double landingSquash(double impactSpeed);                // 冲击速度 → 压扁深度 0.55~0.80
double squashScale(double u, double squash = 0.55);      // u∈[0,1] 进度 → scaleY 系数
double flightTiltDeg(double vx, double vy);              // 头朝速度向量的角度，(-180,180]
double easeTiltDeg(double current, double target, double dt);
bool   impactReady(double speed, bool enabled = true);   // 撞击反馈门槛

}  // namespace BallPhysics