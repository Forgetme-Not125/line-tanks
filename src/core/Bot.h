#pragma once

#include "World.h"
#include <random>
#include <vector>

namespace lt {

// 人机大脑：每 100ms 决策一次，输出 Input 交给 World。
// 公平性约束：只读取 world.canSee(team, ...) 为真的信息，不直接读敌人坐标。
class BotBrain {
public:
    BotBrain() = default;
    explicit BotBrain(int tankId, int level = 1) : id_(tankId), level_(level) {}

    int  id() const { return id_; }
    void setLevel(int l) { level_ = l; }
    int  level() const { return level_; }
    void setSeed(uint32_t s) { rng_.seed(s); }

    void update(World &w, float dt);

    // 供测试/调试
    enum class Mode { Idle, Hunt, Engage, Retreat };
    Mode mode() const { return mode_; }

private:
    struct Mem {
        Vec2 pos;
        float t = -100.f;
        bool valid = false;
    };

    int   id_ = -1;
    int   level_ = 1;
    float thinkT_ = 0.f;
    float stuckT_ = 0.f;
    float repathT_ = 0.f;
    float aimNoise_ = 0.f;
    float jitterT_ = 0.f;
    Vec2  lastPos_;
    Vec2  goal_;
    bool  hasGoal_ = false;
    std::vector<Vec2> path_;
    size_t pathIdx_ = 0;
    Mode  mode_ = Mode::Idle;
    int   targetId_ = -1;
    float fireHold_ = 0.f;
    float lastSeen_ = -1000.f;
    std::vector<Mem> mem_;
    std::mt19937 rng_{1234};

    float frand(float a, float b);
    float params(int which) const;   // 0 aimErr 1 react 2 skill

    void  think(World &w, Tank &self, Input &out);
    bool  findPath(const World &w, Vec2 from, Vec2 to);
    bool  moveClear(const World &w, Vec2 a, Vec2 b) const;
    Vec2  followPath(const World &w, Vec2 pos);
    void  pickGoal(World &w, Tank &self);
    int   visibleEnemy(World &w, Tank &self, float *dist = nullptr);
    void  reactToShells(World &w, Tank &self, Input &out);
    void  rememberEnemy(int id, Vec2 p, float now);
};

// 管理所有 Bot
class BotManager {
public:
    void update(World &w, float dt);
    void ensure(int tankId, int level = 1);
    void forget(int tankId);
    void setAllLevels(int level);
    void setSeed(uint32_t s) {
        for (size_t i = 0; i < brains_.size(); ++i)
            brains_[i].setSeed(s * 2654435761u + uint32_t(i) * 40503u + 1u);
    }
    size_t count() const { return brains_.size(); }

private:
    std::vector<BotBrain> brains_;
};

} // namespace lt
