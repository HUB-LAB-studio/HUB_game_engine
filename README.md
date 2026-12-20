# HUB Game Engine

简单的 2D 游戏引擎（C++），提供平台跳跃游戏的移动与相机组件。
仅依赖 C++17 标准库（`<cmath>` / `<algorithm>`），无第三方依赖。

## 文件结构

| 文件 | 说明 |
| --- | --- |
| `move.h` | 平台跳跃移动组件（全局命名空间） |
| `camera.h` | 平滑跟随相机（`cam` 命名空间，与 `move.h` 互相独立） |

两个头文件互不引入，可在同一工程中同时使用，类型命名空间不冲突。

## 约定

- 坐标系：X 向右为正，Y 向下为正，单位像素（godot 习惯）。
- 时间基准：60 FPS，`dt = 1.0f` 表示一帧；掉帧或高速时用 `dt > 1` 缩放。

## move.h — 移动组件

### 接入瓦片碰撞

实现 `TileCollider` 接口，`isSolid` 返回该瓦片是否实体：

```cpp
#include "move.h"

class MyWorld : public TileCollider {
public:
    int  tileSize() const override { return 16; }                 // 瓦片边长
    bool isSolid(int tx, int ty) const override {
        return tiles[ty * W + tx] & 1;   // 你的地图数据
    }
};
```

### 每帧驱动

```cpp
MoveComponent player;          // params / state / 调好参数
MyWorld world;
InputState input{left, right, jumpPressed, jumpHeld};

player.update(input, &world);           // 正常带碰撞
player.update(input, nullptr);         // 纯空中（不碰撞）

// 常用状态
Vec2  pos   = player.state.pos;         // 角色中心
Vec2  vel   = player.state.vel;         // 速度
int   face  = player.facingDir();       // 1 右 / -1 左
AABB  box   = player.state.hitbox(player.params);
```

### 主要参数（`player.params`）

| 参数 | 默认 | 说明 |
| --- | --- | --- |
| `gravity` | 0.45 | 重力加速度 |
| `maxFallSpeed` | 13 | 终端下落速度 |
| `walkAccel` / `airAccel` | 0.35 / 0.20 | 地面 / 空中水平加速度 |
| `maxWalkSpeed` | 4.2 | 最大水平速度 |
| `jumpSpeed` | 9.5 | 起跳初速度 |
| `jumpCutMul` | 0.4 | 松跳截断系数（跳高控制） |
| `maxJumps` | 1 | 最大跳数（2 = 二段跳） |
| `coyoteFrames` | 6 | 离台宽限帧数 |
| `jumpBufferFrames` | 8 | 提前按跳缓冲帧数 |
| `hitboxW` / `hitboxH` | 18 / 30 | 碰撞盒尺寸 |

其他工具方法：`tryJump()`（手动起跳，二段跳用）、`onLanded()` / `onAirborne()`（外部碰撞后刷新着地状态）。

## camera.h — 相机

所有类型在 `cam` 命名空间内（`cam::Camera`、`cam::CameraParams`、`cam::Vec2` …）。

### 每帧驱动

```cpp
#include "camera.h"

cam::Camera camera;
camera.params.viewportSize = {1280, 720};          // 视口尺寸
camera.setWorldBounds({0, 0}, {2000, 800});        // 地图范围，视野不出界
camera.setLerp(0.12f);                             // 跟随紧度

// 传入角色中心与速度，完成平滑跟随 + 前瞻 + 震屏衰减
camera.update(player.state.pos, player.state.vel);
```

### 坐标转换

```cpp
Vec2 screen = camera.worldToScreen(worldPos);     // 世界 -> 屏幕
Vec2 world  = camera.screenToWorld(mousePos);     // 屏幕 -> 世界
Vec2 offset = camera.offset();                    // 渲染平移量（含震屏偏移）
cam::AABB view = camera.viewAABB();               // 当前视野的世界区域（裁剪/加载用）
```

### 震屏与瞬移

```cpp
camera.shake(0.8f);          // 触发震屏（强度 0~1，随帧衰减）
camera.snapTo(player.state.pos);  // 瞬移到角色位置（关卡通关、读档时用）
camera.reset();                     // 回到原点
```

### 主要参数（`camera.params`）

| 参数 | 默认 | 说明 |
| --- | --- | --- |
| `lerpFactor` | 0.12 | 跟随系数（越大越紧，1 = 瞬移） |
| `lookAheadSpeed` / `lookAheadMul` | 12 / 22 | 速度越快镜头前移越多 |
| `shakeMaxMag` / `shakeDecay` | 8 / 0.90 | 震屏最大振幅 / 每帧衰减 |
| `margin` | 0 | 相机可超出世界边缘的缓冲像素 |

## 组合用法（最小示例）

```cpp
#include "move.h"
#include "camera.h"

MyWorld    world;
MoveComponent player;
cam::Camera   camera;

player.state.pos = {50, 50};
camera.params.viewportSize = {1280, 720};
camera.setWorldBounds({0, 0}, {2000, 800});

while (running) {
    // 1. 输入 -> 移动
    player.update(readInput(), &world);

    // 2. 移动 -> 镜头
    camera.update(player.state.pos, player.state.vel);

    // 3. 渲染：先平移镜头，再画视野内的瓦片与角色
    renderer.translate(camera.offset());
    for (auto& tile : visibleTiles(camera.viewAABB()))
        renderer.draw(tile);
    renderer.drawSprite(player.state.pos, player.facingDir());
}
```
