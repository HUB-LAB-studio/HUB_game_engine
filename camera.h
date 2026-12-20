#pragma once
// camera.h — 2D 相机 / 视角系统（泰拉瑞亚风格平滑跟随）
// 坐标系：X 右 / Y 下，单位像素，与 move.h 一致。
// 自包含头文件，仅依赖标准库，不与 move.h 互相引入；
// 类型放在 cam 命名空间内，与 move.h 的全局 Vec2/AABB 互不冲突。
//
// 用法：每帧先调用 cam.update()，再用 cam.worldToScreen() /
// cam.screenToWorld() 做坐标转换，或直接把 cam.offset() 传给渲染器。
// 可选功能：世界边界 clamp、速度前瞻 lookAhead、震屏 shake。

#include <cmath>
#include <algorithm>

namespace cam {

// 二维向量（X 右 / Y 下）
struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;

    constexpr Vec2() = default;
    constexpr Vec2(float x, float y) : x(x), y(y) {}

    constexpr Vec2 operator+(const Vec2& o) const { return {x + o.x, y + o.y}; }
    constexpr Vec2 operator-(const Vec2& o) const { return {x - o.x, y - o.y}; }
    constexpr Vec2 operator*(float s) const       { return {x * s,  y * s}; }
    constexpr Vec2 operator/(float s) const       { return {x / s,  y / s}; }

    Vec2& operator+=(const Vec2& o) { x += o.x; y += o.y; return *this; }
    Vec2& operator*=(float s)       { x *= s;   y *= s;   return *this; }

    constexpr bool operator==(const Vec2& o) const { return x == o.x && y == o.y; }
};

// 轴对齐包围盒
struct AABB {
    Vec2 center;
    Vec2 halfSize;

    constexpr bool overlaps(const AABB& o) const {
        return (center.x - halfSize.x) < (o.center.x + o.halfSize.x) &&
               (center.x + halfSize.x) > (o.center.x - o.halfSize.x) &&
               (center.y - halfSize.y) < (o.center.y + o.halfSize.y) &&
               (center.y + halfSize.y) > (o.center.y - o.halfSize.y);
    }
};

inline float clampf(float v, float lo, float hi) {
    return std::max(lo, std::min(v, hi));
}

inline Vec2 lerp(const Vec2& a, const Vec2& b, float t) {
    return a + (b - a) * t;
}

// 相机参数
struct CameraParams {
    // 跟随
    float lerpFactor = 0.12f;  // 相机 lerp 系数（越大越紧；0 不跟随，1 瞬移）

    // 前瞻：角色速度越快相机越前移，模拟跑步时的镜头前移
    bool  lookAheadEnabled = true;
    float lookAheadSpeed   = 12.0f;  // 速度归一化除数
    float lookAheadMul     = 22.0f;  // 前瞻像素 / 归一化速度

    // 地图边界（clamp 相机使视野不超出世界）
    bool  worldBoundsEnabled = true;
    Vec2  worldMin     = {0, 0};     // 世界左上角
    Vec2  worldMax     = {0, 0};     // 世界右下角
    Vec2  viewportSize = {1280, 720}; // 视口像素尺寸

    // 震屏
    bool  shakeEnabled = true;
    float shakeMaxMag  = 8.0f;  // 最大振幅（像素）
    float shakeDecay   = 0.90f; // 每帧衰减因子

    // 边界 padding（相机可超出世界边缘的缓冲像素）
    float margin = 0.0f;
};

// 相机（position 为视口左上角的世界坐标）
class Camera {
public:
    CameraParams params;
    Vec2 position = Vec2{};

    // 主更新。
    // targetPos: 跟随目标（角色中心）世界坐标。
    // targetVel: 目标速度（用于前瞻），不用前瞻时传 {0,0}。
    void update(const Vec2& targetPos, const Vec2& targetVel, float dt = 1.0f) {
        // 期望位置：目标居中 + 速度前瞻偏移
        Vec2 desired = targetPos;
        if (params.lookAheadEnabled) {
            float normSpeed = std::min(std::abs(targetVel.x) / params.lookAheadSpeed, 1.0f);
            desired.x += (targetVel.x >= 0.0f ? 1.0f : -1.0f) * normSpeed * params.lookAheadMul;
        }
        desired = desired - params.viewportSize * 0.5f;

        // lerp 平滑跟随
        float t = std::min(params.lerpFactor * dt, 1.0f);
        position = lerp(position, desired, t);

        if (params.worldBoundsEnabled) clampToWorld();

        updateShake();
    }

    // 世界坐标 -> 屏幕坐标
    Vec2 worldToScreen(const Vec2& world) const {
        return world - position + shakeOffset();
    }

    // 屏幕坐标 -> 世界坐标
    Vec2 screenToWorld(const Vec2& screen) const {
        return screen + position - shakeOffset();
    }

    // 渲染器平移量：相机左上角反向偏移（含震屏）
    Vec2 offset() const {
        return -position + shakeOffset();
    }

    // 当前视野覆盖的世界区域（不含震屏偏移）
    AABB viewAABB() const {
        return {position + params.viewportSize * 0.5f, params.viewportSize * 0.5f};
    }

    // 触发震屏。amount: 0~1 归一化强度，随帧衰减。
    void shake(float amount = 1.0f) {
        if (!params.shakeEnabled) return;
        shakeMag_ = amount * params.shakeMaxMag;
        if (shakeMag_ < 0.01f) shakeMag_ = 0;
    }

    // 当前帧的震屏偏移（确定性伪随机，不依赖全局随机数）
    Vec2 shakeOffset() const {
        if (shakeMag_ < 0.01f) return Vec2{};
        float ang = static_cast<float>(frame_ % 64) * 0.25f + 1.7f;
        return Vec2{std::cos(ang), std::sin(ang)} * shakeMag_;
    }

    // 瞬移到目标位置（目标居中），清零震屏
    void snapTo(const Vec2& targetPos) {
        position = targetPos - params.viewportSize * 0.5f;
        clampToWorld();
        shakeMag_ = 0;
    }

    void reset() {
        position = Vec2{};
        shakeMag_ = 0;
    }

    // 参数热更
    void setLerp(float f) {
        params.lerpFactor = clampf(f, 0.0f, 1.0f);
    }

    void setLookAhead(bool on) {
        params.lookAheadEnabled = on;
    }

    void setWorldBounds(const Vec2& mn, const Vec2& mx) {
        params.worldMin = mn;
        params.worldMax = mx;
        params.worldBoundsEnabled = true;
    }

    void setViewport(float w, float h) {
        params.viewportSize = {w, h};
    }

private:
    float shakeMag_ = 0.0f;
    int   frame_    = 0;

    void updateShake() {
        frame_++;
        if (shakeMag_ > 0.0f) {
            shakeMag_ *= params.shakeDecay;
            if (shakeMag_ < 0.01f) shakeMag_ = 0;
        }
    }

    // 把相机左上角限制在 [worldMin + margin, worldMax - viewport - margin]；
    // 世界比视口小时居中。
    void clampToWorld() {
        if (!params.worldBoundsEnabled) return;

        const Vec2  vp = params.viewportSize;
        const float m = params.margin;

        float minX = params.worldMin.x + m;
        float maxX = params.worldMax.x - vp.x - m;
        float minY = params.worldMin.y + m;
        float maxY = params.worldMax.y - vp.y - m;

        position.x = maxX < minX
            ? (params.worldMin.x + params.worldMax.x - vp.x) * 0.5f
            : clampf(position.x, minX, maxX);

        position.y = maxY < minY
            ? (params.worldMin.y + params.worldMax.y - vp.y) * 0.5f
            : clampf(position.y, minY, maxY);
    }
};

} // namespace cam
