#pragma once

#include "Map.h"
#include "Types.h"
#include <random>
#include <vector>

namespace lt {

// 纯逻辑世界：不依赖 Qt，可独立测试与自动对战。
class World {
public:
    enum class State { Lobby, Playing, Ended };

    MapData map;
    std::vector<Tank> tanks;
    std::vector<Shell> shells;
    std::vector<PlayerWall> walls;
    std::vector<CameraDevice> cameras;
    std::vector<Vec2> healthPacks;
    std::vector<uint8_t> brickHp;   // 每格砖墙剩余耐久（0 表示非砖墙）

    State state = State::Lobby;
    float matchTime = cfg::kMatchTime;
    int   score[2] = {0, 0};
    int   winner = -1;
    float radarT = cfg::kRadarAt;
    float radarFlash = 0.f;
    float elapsed = 0.f;
    int   tickCount = 0;
    int   nextShellId = 1;
    int   nextWallId = 1;
    int   nextCamId = 1;

    World();

    void reset(const MapData &m);
    int  addTank(int team, const std::string &name);
    void removeTank(int id);

    void setInput(int tankId, const Input &in);
    void tick(float dt);

    // ---- 查询 ----
    Tank *tank(int id);
    const Tank *tank(int id) const;

    // 玩家墙查询（tile 坐标）
    int  wallIndexAt(int tx, int ty) const;   // -1 表示没有
    bool solidAt(int tx, int ty) const;       // 阻挡移动
    bool opaqueAt(int tx, int ty) const;      // 阻挡视线
    void syncWallGrid();

    bool segmentClear(Vec2 a, Vec2 b) const;
    std::vector<Vec2> visionPolygon(Vec2 origin, float radius, int rays) const;
    bool canSee(int team, Vec2 p) const;      // 任一友方单位或摄像头能看到
    Vec2 teamSpawn(int team, int slot) const;
    Vec2 spawnForTank(const Tank &tank) const;
    float teamArmor(int team) const;

    // 供 AI 与放置校验使用
    bool blockedAt(Vec2 pos, float radius) const { return circleBlocked(pos, radius); }
    bool blockedPoint(Vec2 pos) const { return pointBlocked(pos); }

    std::vector<GameEvent> &events() { return ev_; }
    const std::vector<GameEvent> &events() const { return ev_; }
    void clearEvents() { ev_.clear(); }

private:
    struct PendingInput {
        Input in;
        bool has = false;
    };
    std::vector<PendingInput> input_;

    std::vector<int> wallGrid_;   // tile -> index into walls，-1 无
    std::vector<GameEvent> ev_;
    std::mt19937 healthPackRng_{std::random_device{}()};
    float healthPackCountdown_ = cfg::kHealthPackFirstAt;

    void updateTank(Tank &t, float dt);
    void updateShells(float dt);
    void updateCameras(float dt);
    void updateHealthPackSpawn(float dt);
    void updateMatch(float dt);

    void fire(Tank &t);
    void castSkill(Tank &t, int skill);
    void damageTank(Tank &t, float dmg, int attackerId);
    void damageWallAt(int tx, int ty, float dmg, int team);
    void explode(Vec2 p, float radius, float dmg, int attackerTeam, int attackerId);

    Vec2 resolveMove(Vec2 pos, Vec2 delta, float radius) const;
    bool circleBlocked(Vec2 pos, float radius) const;
    bool pointBlocked(Vec2 p) const;

    void pushEvent(EventType t, Vec2 p, int team = 0, int param = 0);
    bool inBounds(int tx, int ty) const {
        return tx >= 0 && ty >= 0 && tx < map.w && ty < map.h;
    }
};

} // namespace lt
