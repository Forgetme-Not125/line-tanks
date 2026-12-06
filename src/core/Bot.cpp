#include "Bot.h"

#include <algorithm>
#include <cmath>
#include <queue>

namespace lt {

namespace {
constexpr float kPi = 3.14159265f;

struct Node {
    int x, y;
    float f;
};
struct NodeCmp {
    bool operator()(const Node &a, const Node &b) const { return a.f > b.f; }
};

inline float angDiff(float a, float b)
{
    float d = b - a;
    while (d > kPi) d -= 2 * kPi;
    while (d < -kPi) d += 2 * kPi;
    return d;
}
} // namespace

float BotBrain::frand(float a, float b)
{
    std::uniform_real_distribution<float> d(a, b);
    return d(rng_);
}

// 0: 瞄准误差(rad)  1: 反应延迟(s)  2: 技能使用率
float BotBrain::params(int which) const
{
    static const float table[3][3] = {
        {0.200f, 0.45f, 0.22f},   // 简单
        {0.090f, 0.26f, 0.55f},   // 普通
        {0.030f, 0.12f, 0.85f},   // 困难
    };
    int l = level_ < 0 ? 0 : (level_ > 2 ? 2 : level_);
    return table[l][which];
}

// ------------------------------------------------------------------ 视线/移动
bool BotBrain::moveClear(const World &w, Vec2 a, Vec2 b) const
{
    Vec2 d = b - a;
    float len = d.len();
    if (len < 1.f) return true;
    int steps = int(len / 10.f) + 1;
    Vec2 n = d * (1.f / float(steps));
    Vec2 p = a;
    for (int i = 0; i < steps; ++i) {
        p += n;
        if (w.blockedAt(p, cfg::kTankRadius * 0.95f)) return false;
    }
    return true;
}

// ------------------------------------------------------------------ A*
bool BotBrain::findPath(const World &w, Vec2 from, Vec2 to)
{
    const int T = cfg::kTile;
    int sx = int(from.x / T), sy = int(from.y / T);
    int gx = int(to.x / T), gy = int(to.y / T);
    if (w.map.w <= 0) return false;
    gx = std::clamp(gx, 0, w.map.w - 1);
    gy = std::clamp(gy, 0, w.map.h - 1);
    sx = std::clamp(sx, 0, w.map.w - 1);
    sy = std::clamp(sy, 0, w.map.h - 1);

    // 目标若不可达，就近找一个空格
    if (w.solidAt(gx, gy) || w.blockedAt(Vec2{(gx + .5f) * T, (gy + .5f) * T},
                                             cfg::kTankRadius)) {
        int best = -1;
        float bd = 1e9f;
        for (int y = 0; y < w.map.h; ++y)
            for (int x = 0; x < w.map.w; ++x) {
                if (w.solidAt(x, y)) continue;
                float d = float((x - gx) * (x - gx) + (y - gy) * (y - gy));
                if (d < bd) { bd = d; best = y * w.map.w + x; }
            }
        if (best < 0) return false;
        gx = best % w.map.w;
        gy = best / w.map.w;
    }

    const int W = w.map.w, H = w.map.h;
    std::vector<float> g(size_t(W) * H, 1e9f);
    std::vector<int> prev(size_t(W) * H, -1);
    std::vector<char> closed(size_t(W) * H, 0);
    auto idx = [&](int x, int y) { return size_t(y) * W + x; };
    auto hfun = [&](int x, int y) {
        int dx = std::abs(x - gx), dy = std::abs(y - gy);
        return float(dx + dy) + (1.4142f - 2.f) * float(std::min(dx, dy));
    };

    std::priority_queue<Node, std::vector<Node>, NodeCmp> open;
    g[idx(sx, sy)] = 0.f;
    open.push({sx, sy, hfun(sx, sy)});

    const int dxs[8] = {1, -1, 0, 0, 1, 1, -1, -1};
    const int dys[8] = {0, 0, 1, -1, 1, -1, 1, -1};

    while (!open.empty()) {
        Node n = open.top();
        open.pop();
        if (closed[idx(n.x, n.y)]) continue;
        closed[idx(n.x, n.y)] = 1;
        if (n.x == gx && n.y == gy) break;

        for (int k = 0; k < 8; ++k) {
            int nx = n.x + dxs[k], ny = n.y + dys[k];
            if (nx < 0 || ny < 0 || nx >= W || ny >= H) continue;
            if (w.solidAt(nx, ny)) continue;
            if (dxs[k] && dys[k]) {
                if (w.solidAt(n.x + dxs[k], n.y) || w.solidAt(n.x, n.y + dys[k])) continue;
            }
            float cost = (dxs[k] && dys[k]) ? 1.4142f : 1.f;
            float ng = g[idx(n.x, n.y)] + cost;
            if (ng < g[idx(nx, ny)]) {
                g[idx(nx, ny)] = ng;
                prev[idx(nx, ny)] = int(idx(n.x, n.y));
                open.push({nx, ny, ng + hfun(nx, ny)});
            }
        }
    }

    if (g[idx(gx, gy)] >= 1e8f) return false;

    std::vector<Vec2> raw;
    int cur = int(idx(gx, gy));
    while (cur >= 0) {
        int x = cur % W, y = cur / W;
        raw.push_back({(x + .5f) * T, (y + .5f) * T});
        cur = prev[size_t(cur)];
    }
    std::reverse(raw.begin(), raw.end());

    // 拉直：能直达就跳过中间点
    path_.clear();
    pathIdx_ = 0;
    size_t i = 0;
    while (i < raw.size()) {
        size_t j = raw.size() - 1;
        for (; j > i + 1; --j)
            if (moveClear(w, raw[i], raw[j])) break;
        path_.push_back(raw[j]);
        if (j == i) break;
        i = j;
    }
    // 保证最后一个点是终点
    if (!path_.empty()) path_.back() = raw.back();
    return !path_.empty();
}

Vec2 BotBrain::followPath(const World &w, Vec2 pos)
{
    while (pathIdx_ + 1 < path_.size() && moveClear(w, pos, path_[pathIdx_ + 1]))
        pathIdx_++;
    while (pathIdx_ < path_.size() && (path_[pathIdx_] - pos).len() < 14.f)
        pathIdx_++;
    if (pathIdx_ >= path_.size()) return pos;
    return path_[pathIdx_];
}

// ------------------------------------------------------------------ 感知
int BotBrain::visibleEnemy(World &w, Tank &self, float *dist)
{
    int best = -1;
    float bd = 1e9f;
    for (auto &t : w.tanks) {
        if (t.team == self.team || !t.alive) continue;
        float d = (t.pos - self.pos).len();
        if (d > cfg::kVisionRange) continue;
        if (!w.canSee(self.team, t.pos)) continue;
        if (d < bd) { bd = d; best = t.id; }
    }
    if (dist) *dist = bd;
    if (best >= 0) {
        if (Tank *e = w.tank(best)) rememberEnemy(best, e->pos, w.elapsed);
    }
    return best;
}

void BotBrain::rememberEnemy(int id, Vec2 p, float now)
{
    if (mem_.size() < 4) mem_.resize(4);
    Mem &m = mem_[size_t(id) % mem_.size()];
    m.pos = p;
    m.t = now;
    m.valid = true;
}

// ------------------------------------------------------------------ 目标
void BotBrain::pickGoal(World &w, Tank &self)
{
    // 长时间没见到敌人：压向战场中心，避免双方各自绕圈打成 0:0
    if (w.elapsed - lastSeen_ > 16.f) {
        goal_ = w.map.center + Vec2{frand(-90.f, 90.f), frand(-70.f, 70.f)};
        hasGoal_ = true;
        return;
    }
    // 优先去最后见过的敌人位置
    for (auto &m : mem_) {
        if (m.valid && w.elapsed - m.t < 12.f) {
            goal_ = m.pos;
            hasGoal_ = true;
            return;
        }
    }
    // 否则在敌方半场随机选点
    float T = cfg::kTile;
    for (int tries = 0; tries < 24; ++tries) {
        float bias = (self.team == 0) ? 0.55f : 0.45f;
        float x = frand(2.f, w.map.w - 2.f) * T;
        float y = frand(2.f, w.map.h - 2.f) * T;
        if (self.team == 0 && x < w.map.w * T * bias) continue;
        if (self.team == 1 && x > w.map.w * T * (1.f - bias)) continue;
        int tx = int(x / T), ty = int(y / T);
        if (w.solidAt(tx, ty)) continue;
        goal_ = Vec2{x, y};
        hasGoal_ = true;
        return;
    }
    goal_ = w.map.center;
}

// ------------------------------------------------------------------ 反应
void BotBrain::reactToShells(World &w, Tank &self, Input &out)
{
    if (frand(0.f, 1.f) > params(2)) return;
    for (auto &s : w.shells) {
        if (s.team == self.team) continue;
        Vec2 rel = self.pos - s.pos;
        float d = rel.len();
        if (d > 190.f || d < 1.f) continue;
        if (!w.canSee(self.team, s.pos)) continue;
        Vec2 dir = s.vel.norm();
        float toward = dir.dot(rel.norm());
        if (toward < 0.85f) continue;              // 不是朝我来的
        float tti = d / std::max(1.f, s.vel.len());
        if (tti > 0.42f) continue;

        if (tti > 0.12f && self.canCast(cfg::SK_Shield)) {
            out.skill = cfg::SK_Shield;
            return;
        }
        if (self.canCast(cfg::SK_Dash)) {
            // 垂直方向闪避
            out.skill = cfg::SK_Dash;
            Vec2 perp{-dir.y, dir.x};
            out.moveX = perp.x;
            out.moveY = perp.y;
            return;
        }
    }
}

// ------------------------------------------------------------------ 主决策
void BotBrain::think(World &w, Tank &self, Input &out)
{
    float dist = 0.f;
    int enemy = visibleEnemy(w, self, &dist);

    if (enemy >= 0) {
        mode_ = (self.hp < 34.f) ? Mode::Retreat : Mode::Engage;
        targetId_ = enemy;
        lastSeen_ = w.elapsed;
    } else if (mode_ != Mode::Hunt) {
        mode_ = Mode::Hunt;
        targetId_ = -1;
    }

    reactToShells(w, self, out);

    switch (mode_) {
    case Mode::Engage: {
        Tank *e = w.tank(targetId_);
        if (!e || !e->alive) { mode_ = Mode::Hunt; break; }

        // 提前量
        float tti = dist / cfg::kShellSpeed;
        Vec2 lead = e->pos;
        if (mem_.size() > size_t(e->id) && mem_[size_t(e->id)].valid) {
            Vec2 prev = mem_[size_t(e->id)].pos;
            Vec2 vel = (e->pos - prev) * 3.f;   // 粗略估计
            lead = e->pos + vel * tti * 0.5f;
        }
        float want = std::atan2(lead.y - self.pos.y, lead.x - self.pos.x);
        want += aimNoise_;
        out.aim = want;

        float err = std::fabs(angDiff(self.turretAngle, want));
        out.fire = err < 0.10f;

        // 走位：保持 170~260 距离，并做横向绕行
        Vec2 toE = (e->pos - self.pos).norm();
        Vec2 perp{-toE.y, toE.x};
        Vec2 want2{0.f, 0.f};
        if (dist > 260.f) want2 = toE;
        else if (dist < 160.f) want2 = toE * -1.f;
        else want2 = perp * (jitterT_ > 0.f ? 1.f : -1.f);
        out.moveX = want2.x;
        out.moveY = want2.y;

        // 低血筑墙挡视线
        if (self.hp < 55.f && self.canCast(cfg::SK_Wall) && frand(0, 1) < params(2))
            out.skill = cfg::SK_Wall;
        break;
    }

    case Mode::Retreat: {
        Tank *e = w.tank(targetId_);
        Vec2 away = e ? (self.pos - e->pos).norm() : Vec2{1.f, 0.f};
        out.aim = std::atan2(away.y, away.x) + kPi * 0.5f;  // 边退边打侧面
        out.moveX = away.x;
        out.moveY = away.y;
        out.fire = frand(0, 1) < 0.5f;
        if (self.canCast(cfg::SK_Wall) && frand(0, 1) < params(2)) {
            // 朝敌人方向筑墙
            out.aim = std::atan2(-away.y, -away.x);
            out.skill = cfg::SK_Wall;
        } else if (self.canCast(cfg::SK_Shield) && self.hp < 20.f) {
            out.skill = cfg::SK_Shield;
        }
        break;
    }

    case Mode::Hunt:
    default: {
        // 目标点失效或到达 → 重新选
        if (!hasGoal_ || (goal_ - self.pos).len() < 40.f || repathT_ <= 0.f) {
            pickGoal(w, self);
            findPath(w, self.pos, goal_);
            repathT_ = 2.5f;
        }
        Vec2 wp = followPath(w, self.pos);
        Vec2 d = wp - self.pos;
        if (d.len() > 6.f) {
            Vec2 n = d.norm();
            out.moveX = n.x;
            out.moveY = n.y;
        }
        out.aim = std::atan2(d.y, d.x);
        out.fire = false;

        // 搜索时放摄像头
        if (self.canCast(cfg::SK_Camera) && frand(0, 1) < params(2) * 0.25f)
            out.skill = cfg::SK_Camera;
        break;
    }
    }
}

void BotBrain::update(World &w, float dt)
{
    Tank *self = w.tank(id_);
    if (!self || !self->isBot) return;

    if (self->alive) {
        // 卡住检测
        if ((self->pos - lastPos_).len() < 6.f) stuckT_ += dt;
        else stuckT_ = 0.f;
        lastPos_ = self->pos;
        if (stuckT_ > 0.9f) {
            pickGoal(w, *self);
            findPath(w, self->pos, goal_);
            stuckT_ = 0.f;
        }
    }

    if (repathT_ > 0.f) repathT_ -= dt;
    if (jitterT_ > 0.f) jitterT_ -= dt;
    else if (frand(0, 1) < 0.5f * dt) jitterT_ = frand(0.4f, 1.2f);

    thinkT_ -= dt;
    if (thinkT_ > 0.f) return;
    thinkT_ = 0.1f;   // 10Hz

    // 瞄准噪声每轮刷新
    aimNoise_ = frand(-1.f, 1.f) * params(0);

    Input in;
    Tank *t = w.tank(id_);
    if (!t) return;
    in.aim = t->turretAngle;
    think(w, *t, in);
    w.setInput(id_, in);
}

// ------------------------------------------------------------------ 管理
void BotManager::ensure(int tankId, int level)
{
    for (auto &b : brains_)
        if (b.id() == tankId) { b.setLevel(level); return; }
    brains_.emplace_back(tankId, level);
}

void BotManager::forget(int tankId)
{
    brains_.erase(std::remove_if(brains_.begin(), brains_.end(),
                                 [&](const BotBrain &b) { return b.id() == tankId; }),
                  brains_.end());
}

void BotManager::setAllLevels(int level)
{
    for (auto &b : brains_) b.setLevel(level);
}

void BotManager::update(World &w, float dt)
{
    for (auto &b : brains_) b.update(w, dt);
}

} // namespace lt

