#pragma once
// move.h — 2D 平台游戏移动组件
// 坐标系：X 向右为正，Y 向下为正（godot 习惯）；单位：像素
// 自包含头文件，仅依赖标准库，可直接 #include "move.h"

#include <cmath>
#include <algorithm>
#include <cstdint>

// 二维向量
struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;

    constexpr Vec2() = default;
    constexpr Vec2(float x, float y) : x(x), y(y) {}

    constexpr Vec2 operator+(const Vec2& o) const { return {x + o.x, y + o.y}; }
    constexpr Vec2 operator-(const Vec2& o) const { return {x - o.x, y - o.y}; }
    constexpr Vec2 operator*(float s) const       { return {x * s,  y * s}; }
    constexpr Vec2 operator/(float s) const       { return {x / s,  y / s}; }
    constexpr Vec2 operator-() const              { return {-x, -y}; }

    Vec2& operator+=(const Vec2& o) { x += o.x; y += o.y; return *this; }
    Vec2& operator-=(const Vec2& o) { x -= o.x; y -= o.y; return *this; }
    Vec2& operator*=(float s)       { x *= s;   y *= s;   return *this; }
    Vec2& operator/=(float s)       { x /= s;   y /= s;   return *this; }

    constexpr bool operator==(const Vec2& o) const { return x == o.x && y == o.y; }
    constexpr bool operator!=(const Vec2& o) const { return !(*this == o); }

    float length()   const { return std::sqrt(x * x + y * y); }
    float lengthSq() const { return x * x + y * y; }
    float dot(const Vec2& o) const { return x * o.x + y * o.y; }

    Vec2 normalized() const {
        float len = length();
        return len > 1e-6f ? *this / len : Vec2{0, 0};
    }

    static constexpr Vec2 zero()  { return {}; }
    static constexpr Vec2 up()    { return {0, -1}; }
    static constexpr Vec2 down()  { return {0,  1}; }
    static constexpr Vec2 left()  { return {-1, 0}; }
    static constexpr Vec2 right() { return {1,  0}; }
};

inline Vec2 lerp(const Vec2& a, const Vec2& b, float t) {
    return a + (b - a) * t;
}

inline float clampf(float v, float lo, float hi) {
    return std::max(lo, std::min(v, hi));
}

// 轴对齐包围盒
struct AABB {
    Vec2 center;
    Vec2 halfSize;   // 半宽 / 半高

    constexpr float left()   const { return center.x - halfSize.x; }
    constexpr float right()  const { return center.x + halfSize.x; }
    constexpr float top()    const { return center.y - halfSize.y; }
    constexpr float bottom() const { return center.y + halfSize.y; }

    constexpr bool contains(const Vec2& p) const {
        return p.x >= left() && p.x <= right() && p.y >= top() && p.y <= bottom();
    }

    constexpr bool overlaps(const AABB& o) const {
        return left() < o.right()  && right() > o.left() &&
               top()  < o.bottom() && bottom() > o.top();
    }

    constexpr AABB operator+(const Vec2& delta) const {
        AABB r = *this;
        r.center += delta;
        return r;
    }
};

// 移动参数，单位均为像素/帧（60 FPS 基准）
struct MoveParams {
    // 重力与下落
    float gravity        = 0.45f;  // 重力加速度
    float maxFallSpeed   = 13.0f;  // 终端下落速度

    // 水平移动
    float walkAccel      = 0.35f;  // 地面水平加速度
    float airAccel       = 0.20f;  // 空中水平加速度
    float maxWalkSpeed   = 4.2f;   // 最大水平速度
    float groundFriction = 0.82f;  // 地面摩擦（每帧 vel.x *= 此值）
    float airFriction    = 0.96f;  // 空中摩擦

    // 跳跃
    float jumpSpeed        = 9.5f;  // 起跳初速度（Y 向上为负）
    float jumpCutMul       = 0.4f;  // 松跳后上升速度倍率（控制跳高）
    int   maxJumps         = 1;     // 最大跳数（2 即二段跳）
    int   coyoteFrames     = 6;     // 离台宽限帧数
    int   jumpBufferFrames = 8;     // 提前按跳的缓冲帧数

    // 碰撞盒
    float hitboxW = 18.0f;
    float hitboxH = 30.0f;
};

// 每帧输入状态
struct InputState {
    bool left      = false;
    bool right     = false;
    bool jump      = false;  // 跳键是否按下或按住
    bool jumpHeld  = false;  // 跳键是否持续按住（控制跳高）
};

// 瓦片碰撞接口：tile (tx, ty) 对应像素 (tx * tileSize, ty * tileSize)；
// isSolid 返回 true 表示该瓦片为实体（不可穿透）。
class TileCollider {
public:
    virtual ~TileCollider() = default;
    virtual bool isSolid(int tx, int ty) const = 0;
    virtual int  tileSize() const = 0;
};

// 移动组件的状态
struct MoveState {
    Vec2 pos      = {0, 0};  // 角色中心
    Vec2 vel      = {0, 0};  // 速度
    bool onGround = false;
    int  facing   = 1;       // 1 右 / -1 左
    int  jumpUsed = 0;      // 已用跳数
    int  coyoteT  = 0;      // 宽限倒计时（帧）
    int  jumpBufT = 0;      // 跳跃缓冲倒计时（帧）
    bool inAir    = false;

    AABB hitbox(const MoveParams& p) const {
        return {pos, Vec2{p.hitboxW * 0.5f, p.hitboxH * 0.5f}};
    }

    void reset() { *this = MoveState{}; }
};

// 平台跳跃移动组件：水平加速/摩擦、重力与跳高控制、
// coyote time、跳跃缓冲、多段跳、瓦片 AABB 逐轴碰撞。
class MoveComponent {
public:
    MoveParams params;
    MoveState  state;

    // 主更新。
    // dt: 帧时间因子，默认 1.0（60 FPS 基准）。
    // collider: 瓦片碰撞，可为 nullptr（纯空中 / 无碰撞场景）。
    void update(const InputState& input,
                const TileCollider* collider = nullptr,
                float dt = 1.0f)
    {
        doHorizontal(input, dt);
        doJump(input, dt);
        doVertical(input, dt);

        // 位置 += 速度
        Vec2 delta = state.vel * dt;
        state.pos += delta;

        if (collider) resolveCollision(*collider, delta);
    }

    // 尝试跳跃（二段跳、coyote 后均可调用）。
    bool tryJump() {
        bool canCoyote = state.coyoteT > 0;
        if ((state.onGround || canCoyote) &&
            state.jumpUsed < params.maxJumps)
        {
            state.vel.y = -params.jumpSpeed;
            state.jumpUsed++;
            state.coyoteT = 0;
            state.jumpBufT = 0;
            return true;
        }
        return false;
    }

    // 着地 / 离地回调（外部碰撞后调用）
    void onLanded() {
        state.onGround = true;
        state.inAir    = false;
        state.jumpUsed = 0;
    }

    void onAirborne() {
        state.onGround = false;
        state.inAir    = true;
    }

    float horizontalSpeed() const { return state.vel.x; }
    float verticalSpeed()   const { return state.vel.y; }
    int   facingDir()       const { return state.facing; }

private:
    bool prevJump = false;

    void doHorizontal(const InputState& in, float dt) {
        int dir = 0;
        if (in.left  && !in.right) dir = -1;
        if (in.right && !in.left)  dir =  1;

        float accel = state.onGround ? params.walkAccel : params.airAccel;
        if (dir != 0) {
            state.facing = dir;
            state.vel.x += dir * accel * dt;
            state.vel.x = clampf(state.vel.x, -params.maxWalkSpeed, params.maxWalkSpeed);
        }

        // 无输入时施加摩擦
        if (dir == 0) {
            float fr = state.onGround ? params.groundFriction : params.airFriction;
            state.vel.x *= fr;
            if (std::abs(state.vel.x) < 0.05f) state.vel.x = 0.0f;
        }
    }

    void doJump(const InputState& in, float dt) {
        // coyote time：落地即刷新宽限帧，离地后按 dt 递减
        if (state.onGround) {
            state.coyoteT = params.coyoteFrames;
        } else if (state.coyoteT > 0) {
            state.coyoteT = static_cast<int>(state.coyoteT * dt);
        }

        // 跳跃缓冲：刚按下跳键时记入缓冲帧
        if (in.jump && !prevJump) {
            state.jumpBufT = params.jumpBufferFrames;
        } else if (state.jumpBufT > 0) {
            state.jumpBufT = static_cast<int>(state.jumpBufT * dt);
        }

        // 缓冲帧与宽限帧同时满足才真正起跳
        if (state.jumpBufT > 0 &&
            (state.onGround || state.coyoteT > 0) &&
            state.jumpUsed < params.maxJumps)
        {
            tryJump();
        }

        prevJump = in.jump;
    }

    void doVertical(const InputState& in, float dt) {
        // 重力
        state.vel.y += params.gravity * dt;
        state.vel.y = std::min(state.vel.y, params.maxFallSpeed);

        // 跳高控制：松开跳键后截断上升速度
        if (!in.jumpHeld && state.vel.y < 0.0f) {
            state.vel.y *= params.jumpCutMul;
            if (state.vel.y > -0.5f) state.vel.y = 0.0f;
        }
    }

    // 逐轴分离的瓦片 AABB 碰撞：先 X 后 Y，命中即贴墙/贴地并清零对应速度。
    void resolveCollision(const TileCollider& col, const Vec2& delta) {
        int ts = col.tileSize();
        if (ts <= 0) return;

        const float hw = params.hitboxW * 0.5f;
        const float hh = params.hitboxH * 0.5f;

        // X 轴
        {
            float newL = state.pos.x - hw;
            float newR = state.pos.x + hw;
            int ty0 = static_cast<int>(std::floor((state.pos.y - hh) / ts));
            int ty1 = static_cast<int>(std::floor((state.pos.y + hh) / ts));

            if (delta.x > 0) {
                int tx = static_cast<int>(std::floor(newR / ts));
                for (int ty = ty0; ty <= ty1; ty++)
                    if (col.isSolid(tx, ty)) {
                        state.pos.x = tx * ts - hw - 0.01f;
                        state.vel.x = 0;
                        break;
                    }
            } else if (delta.x < 0) {
                int tx = static_cast<int>(std::floor(newL / ts));
                for (int ty = ty0; ty <= ty1; ty++)
                    if (col.isSolid(tx, ty)) {
                        state.pos.x = (tx + 1) * ts + hw + 0.01f;
                        state.vel.x = 0;
                        break;
                    }
            }
        }

        // Y 轴
        {
            float newT = state.pos.y - hh;
            float newB = state.pos.y + hh;
            int tx0 = static_cast<int>(std::floor((state.pos.x - hw) / ts));
            int tx1 = static_cast<int>(std::floor((state.pos.x + hw) / ts));

            bool grounded = false;
            if (delta.y > 0) {
                int ty = static_cast<int>(std::floor(newB / ts));
                for (int tx = tx0; tx <= tx1; tx++)
                    if (col.isSolid(tx, ty)) {
                        state.pos.y = ty * ts - hh - 0.01f;
                        state.vel.y = 0;
                        grounded = true;
                        break;
                    }
            } else if (delta.y < 0) {
                int ty = static_cast<int>(std::floor(newT / ts));
                for (int tx = tx0; tx <= tx1; tx++)
                    if (col.isSolid(tx, ty)) {
                        state.pos.y = (ty + 1) * ts + hh + 0.01f;
                        state.vel.y = 0;
                        break;
                    }
            }

            // 刷新 onGround
            if (grounded) {
                onLanded();
            } else {
                // 贴地检测：脚底 1px 内有无固体
                float probeY = state.pos.y + hh + 1.0f;
                int ty = static_cast<int>(std::floor(probeY / ts));
                bool onTile = false;
                for (int tx = tx0; tx <= tx1; tx++)
                    if (col.isSolid(tx, ty)) { onTile = true; break; }
                if (onTile) onLanded();
                else if (state.onGround) onAirborne();
            }
        }
    }
};
