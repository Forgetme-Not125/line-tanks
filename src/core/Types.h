// 基础类型与全部可调参数。
// 设计原则：core/ 下不引用任何 Qt 头文件，便于脱离 GUI 做单元测试与自动对战。
#pragma once

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace lt {

// ------------------------------------------------------------------ 数学
struct Vec2 {
    float x = 0.f, y = 0.f;
    Vec2() = default;
    Vec2(float x_, float y_) : x(x_), y(y_) {}

    Vec2 operator+(const Vec2 &o) const { return {x + o.x, y + o.y}; }
    Vec2 operator-(const Vec2 &o) const { return {x - o.x, y - o.y}; }
    Vec2 operator*(float s) const { return {x * s, y * s}; }
    Vec2 &operator+=(const Vec2 &o) { x += o.x; y += o.y; return *this; }
    Vec2 &operator-=(const Vec2 &o) { x -= o.x; y -= o.y; return *this; }

    float len() const { return std::sqrt(x * x + y * y); }
    float len2() const { return x * x + y * y; }
    Vec2 norm() const {
        float l = len();
        return l > 1e-6f ? Vec2{x / l, y / l} : Vec2{0.f, 0.f};
    }
    float dot(const Vec2 &o) const { return x * o.x + y * o.y; }
};

inline float clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}
inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
inline float angleLerp(float a, float b, float t) {
    float d = b - a;
    while (d > 3.14159265f) d -= 6.2831853f;
    while (d < -3.14159265f) d += 6.2831853f;
    return a + d * t;
}
inline float angleNorm(float a) {
    while (a > 3.14159265f) a -= 6.2831853f;
    while (a < -3.14159265f) a += 6.2831853f;
    return a;
}

// ------------------------------------------------------------------ 瓦片
enum class Tile : uint8_t {
    Floor = 0,   // 可通行、可透视
    Brick,       // 可破坏，阻挡移动与视线
    Metal,       // 不可破坏，阻挡移动与视线，可反射炮弹
    Grass,       // 可通行，阻挡视线
    Water,       // 不可通行，不挡视线
    Pit,         // 不可通行，不挡视线
    Border,      // 地图边界
};

inline bool tileBlocksMove(Tile t) {
    return t == Tile::Brick || t == Tile::Metal || t == Tile::Water ||
           t == Tile::Pit || t == Tile::Border;
}
inline bool tileBlocksSight(Tile t) {
    // 草丛只做视觉掩体，不阻断视线。
    // 若让草丛挡视线，站在草丛中的坦克会连自己周围都看不见（实测会把画面打成全黑）。
    return t == Tile::Brick || t == Tile::Metal;
}

// ------------------------------------------------------------------ 数值
namespace cfg {

// 地图
constexpr int   kTile = 32;          // 瓦片边长（像素）
constexpr int   kMapW = 44;
constexpr int   kMapH = 26;

// 坦克
constexpr float kTankRadius   = 13.f;
constexpr float kTankSpeed    = 132.f;   // px/s
constexpr float kTankTurnRate = 9.0f;    // 车体转向 rad/s
constexpr float kTurretRate   = 12.0f;   // 炮塔转向 rad/s
constexpr float kMaxHp        = 100.f;
constexpr float kMaxMana      = 100.f;
constexpr float kManaRegen    = 7.5f;   // 每秒
constexpr float kRespawnTime  = 6.f;

// 武器
constexpr float kFireInterval = 0.8f;
constexpr float kShellSpeed   = 620.f;
constexpr float kShellDamage  = 15.f;
constexpr float kShellLife    = 2.4f;
constexpr float kShellRadius  = 4.f;
constexpr float kMuzzleOffset = 26.f;

// 技能
constexpr int   kSkillCount = 4;
enum SkillId { SK_Dash = 0, SK_Shield, SK_Camera, SK_Wall };

struct SkillDef {
    const char *name;
    const char *key;
    const char *description;
    float cost;
    float cooldown;
    int   maxCharges;
};
inline const SkillDef &skill(int i) {
    static const SkillDef defs[kSkillCount] = {
        {"逐风", "Q", "朝移动方向突进。\n静止时沿炮塔朝向突进。", 30.f, 4.0f, 1},
        {"集中意念", "E", "获得短暂护盾，可吸收一次\n来自任意来源的伤害。", 35.f, 7.0f, 1},
        {"战术监控", "R", "部署可击毁的共享摄像头。\n最多 2 个，新置替换最早的。", 30.f, 12.0f, 1},
        {"裁断", "F", "在瞄准方向筑起可破坏的墙，\n阻挡坦克、炮弹和视线。", 30.f, 9.0f, 2},
    };
    return defs[i < 0 ? 0 : (i >= kSkillCount ? kSkillCount - 1 : i)];
}

constexpr float kDashSpeed    = 520.f;
constexpr float kDashTime     = 0.18f;
constexpr float kShieldTime   = 0.8f;
constexpr float kCameraHp     = 30.f;
constexpr float kCameraRange  = 190.f;
constexpr float kCameraCast   = 62.f;   // 放置距离（身前）
constexpr int   kMaxCamerasPerTank = 2;
constexpr float kWallHp       = 45.f;   // 三发普通炮弹
constexpr float kWallCast     = 40.f;

// 视野
constexpr float kVisionRange  = 330.f;
constexpr int   kVisionRays   = 200;

// 对局
constexpr float kMatchTime    = 180.f;
constexpr int   kScoreToWin   = 5;
constexpr float kHealthPackHeal = 50.f;
constexpr float kHealthPackRadius = 10.f;
constexpr float kHealthPackFirstAt = 12.f;
constexpr float kHealthPackInterval = 24.f;
constexpr int   kMaxHealthPacks = 2;
constexpr float kRadarAt      = 60.f;    // 每隔多久来一次全图雷达
constexpr float kRadarDur     = 1.2f;

// 网络
constexpr int   kTickHz       = 60;
constexpr int   kInputHz      = 30;
constexpr int   kSnapshotHz   = 20;
constexpr int   kMaxPlayers   = 4;
constexpr uint16_t kProtocolVersion = 7;
constexpr uint16_t kDefaultPort = 45677;

} // namespace cfg

// ------------------------------------------------------------------ 实体
struct Input {
    float moveX = 0.f, moveY = 0.f;   // -1..1
    float aim = -1.5707963f;          // 弧度，0 = 朝右
    bool  fire = false;
    int8_t skill = -1;                // -1 无
    uint32_t seq = 0;
};

struct Tank {
    int   id = -1;
    int   team = 0;              // 0 蓝队 / 1 红队
    Vec2  pos;
    float bodyAngle = -1.5707963f;
    float turretAngle = -1.5707963f;
    float hp = cfg::kMaxHp;
    float mana = cfg::kMaxMana;
    bool  alive = true;
    float respawn = 0.f;
    float fireCd = 0.f;
    float manaRegenBlock = 0.f;

    int   charges[cfg::kSkillCount] = {1, 1, 1, 2};
    float cooldown[cfg::kSkillCount] = {0, 0, 0, 0};

    // 临时状态
    float shieldT = 0.f;
    float dashT = 0.f;
    Vec2  dashDir;
    bool  moving = false;

    int   kills = 0;
    int   deaths = 0;
    bool  connected = false;
    bool  isBot = false;          // 人机标记（同时用于断线托管）
    int   botLevel = 1;           // 0 简单 / 1 普通 / 2 困难
    std::string name;

    bool  canCast(int s) const {
        if (!alive || s < 0 || s >= cfg::kSkillCount) return false;
        return charges[s] > 0 && mana >= cfg::skill(s).cost;
    }
};

enum class ShellKind : uint8_t { Normal = 0, Ricochet = 1, AP = 2 };

struct Shell {
    int   id = -1;
    int   owner = -1;
    int   team = 0;
    Vec2  pos, vel;
    ShellKind kind = ShellKind::Normal;
    int   bounces = 0;
    float life = cfg::kShellLife;
    bool  dead = false;
};

struct PlayerWall {
    int   id = -1;
    int   tx = 0, ty = 0;
    int   team = 0;
    float hp = cfg::kWallHp;
    bool  dead = false;
};

struct CameraDevice {
    int   id = -1;
    int   team = 0;
    int   owner = -1;
    Vec2  pos;
    float hp = cfg::kCameraHp;
    bool  dead = false;
    float deployT = 0.f;
};

// 表现层事件（不参与逻辑，只用于播特效/音效）
enum class EventType : uint8_t {
    Fire = 0, Hit, Explode, Dash, ShieldOn, ShieldBlock,
    WallPlaced, WallBreak, CameraPlaced, CameraKilled,
    TankDied, Respawn, Radar, Ricochet, Kill, BrickHit, HealthPackPicked
};

struct GameEvent {
    EventType type = EventType::Explode;
    Vec2 pos;
    int  team = 0;
    int  param = 0;
};

} // namespace lt
