#include "World.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace lt {

World::World() { reset(MapData::arena()); }

void World::reset(const MapData &m)
{
    map = m;
    tanks.clear();
    shells.clear();
    walls.clear();
    cameras.clear();
    healthPacks.clear();
    healthPackCountdown_ = cfg::kHealthPackFirstAt;
    input_.clear();
    ev_.clear();
    wallGrid_.assign(size_t(map.w) * map.h, -1);
    brickHp.assign(size_t(map.w) * map.h, 0);
    for (int y = 0; y < map.h; ++y)
        for (int x = 0; x < map.w; ++x)
            if (map.at(x, y) == Tile::Brick)
                brickHp[size_t(y) * map.w + x] = 3;
    state = State::Lobby;
    matchTime = cfg::kMatchTime;
    score[0] = score[1] = 0;
    winner = -1;
    radarT = cfg::kRadarAt;
    radarFlash = 0.f;
    elapsed = 0.f;
    nextShellId = nextWallId = nextCamId = 1;
}

int World::addTank(int team, const std::string &name)
{
    Tank t;
    t.id = int(tanks.size());
    t.team = team & 1;
    t.name = name;
    int slot = int(std::count_if(tanks.begin(), tanks.end(), [&](const Tank &other) {
        return other.team == t.team;
    }));
    t.pos = teamSpawn(t.team, slot);
    t.bodyAngle = t.turretAngle = (t.team == 0 ? 0.f : 3.14159265f);
    t.connected = true;
    tanks.push_back(t);
    input_.resize(tanks.size());
    return t.id;
}

void World::removeTank(int id)
{
    if (id < 0 || id >= int(tanks.size())) return;
    tanks.erase(tanks.begin() + id);
    input_.erase(input_.begin() + id);
    // 重排 id
    for (size_t i = 0; i < tanks.size(); ++i) tanks[i].id = int(i);
    for (auto &s : shells) {
        if (s.owner > id) s.owner -= 1;
        else if (s.owner == id) s.dead = true;
    }
    for (auto &camera : cameras) {
        if (camera.owner > id) --camera.owner;
        else if (camera.owner == id) camera.dead = true;
    }
}

Tank *World::tank(int id)
{
    if (id < 0 || id >= int(tanks.size())) return nullptr;
    return &tanks[size_t(id)];
}
const Tank *World::tank(int id) const
{
    if (id < 0 || id >= int(tanks.size())) return nullptr;
    return &tanks[size_t(id)];
}

Vec2 World::teamSpawn(int team, int slot) const
{
    const auto &sp = map.spawns[team & 1];
    if (sp.empty()) return map.center;
    return sp[size_t(slot) % sp.size()];
}

Vec2 World::spawnForTank(const Tank &tank) const
{
    const int slot = int(std::count_if(tanks.begin(), tanks.begin() + tank.id, [&](const Tank &other) {
        return other.team == tank.team;
    }));
    return teamSpawn(tank.team, slot);
}

float World::teamArmor(int team) const
{
    float armor = 0.f;
    for (const auto &tank : tanks)
        if (tank.team == team) armor += std::max(0.f, tank.hp);
    return armor;
}

void World::setInput(int tankId, const Input &in)
{
    if (tankId < 0 || tankId >= int(input_.size())) return;
    input_[size_t(tankId)].in = in;
    input_[size_t(tankId)].has = true;
}

// ------------------------------------------------------------------ 碰撞
int World::wallIndexAt(int tx, int ty) const
{
    if (!inBounds(tx, ty)) return -1;
    return wallGrid_[size_t(ty) * map.w + tx];
}

void World::syncWallGrid()
{
    std::fill(wallGrid_.begin(), wallGrid_.end(), -1);
    for (size_t i = 0; i < walls.size(); ++i) {
        const auto &wall = walls[i];
        if (!wall.dead && inBounds(wall.tx, wall.ty))
            wallGrid_[size_t(wall.ty) * map.w + wall.tx] = int(i);
    }
}

bool World::solidAt(int tx, int ty) const
{
    if (!inBounds(tx, ty)) return true;
    if (map.blocksMove(tx, ty)) return true;
    return wallIndexAt(tx, ty) >= 0;
}

bool World::opaqueAt(int tx, int ty) const
{
    if (!inBounds(tx, ty)) return true;
    if (map.blocksSight(tx, ty)) return true;
    return wallIndexAt(tx, ty) >= 0;
}

bool World::circleBlocked(Vec2 p, float r) const
{
    int x0 = int(std::floor((p.x - r) / cfg::kTile));
    int x1 = int(std::floor((p.x + r) / cfg::kTile));
    int y0 = int(std::floor((p.y - r) / cfg::kTile));
    int y1 = int(std::floor((p.y + r) / cfg::kTile));
    for (int ty = y0; ty <= y1; ++ty) {
        for (int tx = x0; tx <= x1; ++tx) {
            if (!solidAt(tx, ty)) continue;
            float rx = tx * cfg::kTile, ry = ty * cfg::kTile;
            float cx = clampf(p.x, rx, rx + cfg::kTile);
            float cy = clampf(p.y, ry, ry + cfg::kTile);
            float dx = p.x - cx, dy = p.y - cy;
            if (dx * dx + dy * dy < r * r) return true;
        }
    }
    return false;
}

bool World::pointBlocked(Vec2 p) const
{
    return solidAt(int(std::floor(p.x / cfg::kTile)), int(std::floor(p.y / cfg::kTile)));
}

Vec2 World::resolveMove(Vec2 pos, Vec2 delta, float radius) const
{
    Vec2 p = pos + delta;
    if (!circleBlocked(p, radius)) return p;
    p = pos + Vec2{delta.x, 0.f};
    if (!circleBlocked(p, radius)) return p;
    p = pos + Vec2{0.f, delta.y};
    if (!circleBlocked(p, radius)) return p;
    return pos;
}

// ------------------------------------------------------------------ 视野
bool World::segmentClear(Vec2 a, Vec2 b) const
{
    Vec2 d = b - a;
    float len = d.len();
    if (len < 1e-3f) return true;
    int steps = int(len / 4.f) + 1;
    Vec2 n = d * (1.f / float(steps));
    Vec2 p = a;
    for (int i = 0; i < steps; ++i) {
        p += n;
        if (opaqueAt(int(std::floor(p.x / cfg::kTile)), int(std::floor(p.y / cfg::kTile))))
            return false;
    }
    return true;
}

std::vector<Vec2> World::visionPolygon(Vec2 origin, float radius, int rays) const
{
    std::vector<Vec2> out;
    out.reserve(size_t(rays));
    const float step = 3.f;
    for (int i = 0; i < rays; ++i) {
        float a = float(i) / float(rays) * 6.2831853f;
        float c = std::cos(a), s = std::sin(a);
        float dist = 0.f;
        while (dist < radius) {
            dist += step;
            float px = origin.x + c * dist;
            float py = origin.y + s * dist;
            int tx = int(std::floor(px / cfg::kTile));
            int ty = int(std::floor(py / cfg::kTile));
            if (opaqueAt(tx, ty)) {
                dist -= step * 0.5f;
                break;
            }
        }
        dist = std::min(dist, radius);
        out.push_back({origin.x + c * dist, origin.y + s * dist});
    }
    return out;
}

bool World::canSee(int team, Vec2 p) const
{
    for (const auto &t : tanks) {
        if (t.team != (team & 1) || !t.alive) continue;
        if ((t.pos - p).len() > cfg::kVisionRange) continue;
        if (segmentClear(t.pos, p)) return true;
    }
    for (const auto &c : cameras) {
        if (c.team != (team & 1) || c.dead) continue;
        if ((c.pos - p).len() > cfg::kCameraRange) continue;
        if (segmentClear(c.pos, p)) return true;
    }
    return false;
}

// ------------------------------------------------------------------ 事件
void World::pushEvent(EventType t, Vec2 p, int team, int param)
{
    GameEvent e;
    e.type = t;
    e.pos = p;
    e.team = team;
    e.param = param;
    ev_.push_back(e);
    if (ev_.size() > 256) ev_.erase(ev_.begin(), ev_.begin() + 128);
}

// ------------------------------------------------------------------ 战斗
void World::fire(Tank &t)
{
    if (t.fireCd > 0.f) return;
    t.fireCd = cfg::kFireInterval;
    Vec2 dir{std::cos(t.turretAngle), std::sin(t.turretAngle)};
    Shell s;
    s.id = nextShellId++;
    s.owner = t.id;
    s.team = t.team;
    s.pos = t.pos + dir * cfg::kMuzzleOffset;
    s.vel = dir * cfg::kShellSpeed;
    s.kind = ShellKind::Normal;
    s.life = cfg::kShellLife;
    // 炮口若已在墙内，直接视为哑火
    if (pointBlocked(s.pos)) {
        pushEvent(EventType::Explode, s.pos, t.team, 0);
        return;
    }
    shells.push_back(s);
    pushEvent(EventType::Fire, s.pos, t.team, t.id);
}

void World::damageTank(Tank &t, float dmg, int attackerId)
{
    if (!t.alive) return;
    if (t.shieldT > 0.f) {
        t.shieldT = 0.f;
        pushEvent(EventType::ShieldBlock, t.pos, t.team, t.id);
        if (Tank *a = tank(attackerId)) {
            a->mana = clampf(a->mana + 10.f, 0.f, cfg::kMaxMana);
        }
        return;
    }
    t.hp -= dmg;
    pushEvent(EventType::Hit, t.pos, t.team, t.id);
    if (t.hp <= 0.f) {
        t.hp = 0.f;
        t.alive = false;
        t.respawn = cfg::kRespawnTime;
        t.shieldT = 0.f;
        t.dashT = 0.f;
        t.deaths += 1;
        score[t.team == 0 ? 1 : 0] += 1;
        pushEvent(EventType::TankDied, t.pos, t.team, t.id);
        if (Tank *a = tank(attackerId)) {
            if (a->team != t.team) {
                a->kills += 1;
                pushEvent(EventType::Kill, t.pos, a->team, a->id);
            }
        }
    }
}

void World::damageWallAt(int tx, int ty, float dmg, int team)
{
    int idx = wallIndexAt(tx, ty);
    if (idx < 0) return;
    PlayerWall &w = walls[size_t(idx)];
    w.hp -= dmg;
    pushEvent(EventType::BrickHit, Vec2{(tx + 0.5f) * cfg::kTile, (ty + 0.5f) * cfg::kTile},
              w.team, 0);
    if (w.hp <= 0.f) {
        w.dead = true;
        wallGrid_[size_t(ty) * map.w + tx] = -1;
        pushEvent(EventType::WallBreak,
                  Vec2{(tx + 0.5f) * cfg::kTile, (ty + 0.5f) * cfg::kTile}, w.team, 0);
    }
}

void World::explode(Vec2 p, float radius, float dmg, int attackerTeam, int attackerId)
{
    pushEvent(EventType::Explode, p, attackerTeam, 0);
    (void)radius;
    (void)dmg;
    (void)attackerId;
}

// ------------------------------------------------------------------ 技能
void World::castSkill(Tank &t, int skill)
{
    if (!t.canCast(skill)) return;
    const cfg::SkillDef &def = cfg::skill(skill);

    Vec2 aim{std::cos(t.turretAngle), std::sin(t.turretAngle)};

    switch (skill) {
    case cfg::SK_Dash: {
        Vec2 dir = aim;
        const Input &in = input_[size_t(t.id)].in;
        Vec2 mv{in.moveX, in.moveY};
        if (mv.len2() > 1e-4f) dir = mv.norm();
        t.dashDir = dir;
        t.dashT = cfg::kDashTime;
        pushEvent(EventType::Dash, t.pos, t.team, 0);
        break;
    }
    case cfg::SK_Shield: {
        t.shieldT = cfg::kShieldTime;
        pushEvent(EventType::ShieldOn, t.pos, t.team, 0);
        break;
    }
    case cfg::SK_Camera: {
        Vec2 p = t.pos + aim * cfg::kCameraCast;
        if (pointBlocked(p)) {
            // 退回到坦克身边
            p = t.pos + aim * (cfg::kCameraCast * 0.4f);
            if (pointBlocked(p)) return;
        }
        CameraDevice *oldest = nullptr;
        int owned = 0;
        for (auto &camera : cameras) {
            if (camera.dead || camera.owner != t.id) continue;
            if (!oldest || camera.id < oldest->id) oldest = &camera;
            ++owned;
        }
        if (owned >= cfg::kMaxCamerasPerTank) oldest->dead = true;
        CameraDevice c;
        c.id = nextCamId++;
        c.team = t.team;
        c.owner = t.id;
        c.pos = p;
        cameras.push_back(c);
        pushEvent(EventType::CameraPlaced, p, t.team, 0);
        break;
    }
    case cfg::SK_Wall: {
        Vec2 p = t.pos + aim * cfg::kWallCast;
        int tx = int(std::floor(p.x / cfg::kTile));
        int ty = int(std::floor(p.y / cfg::kTile));
        if (!inBounds(tx, ty) || map.at(tx, ty) != Tile::Floor) return;
        if (wallIndexAt(tx, ty) >= 0) return;
        // 不能盖住血包或坦克
        Vec2 c{(tx + 0.5f) * cfg::kTile, (ty + 0.5f) * cfg::kTile};
        if (std::any_of(healthPacks.begin(), healthPacks.end(), [c](Vec2 pack) {
            return (pack - c).len2() < 1.f;
        })) return;
        for (const auto &o : tanks) {
            if (!o.alive) continue;
            if ((o.pos - c).len() < cfg::kTile * 0.9f) return;
        }
        PlayerWall w;
        w.id = nextWallId++;
        w.tx = tx;
        w.ty = ty;
        w.team = t.team;
        walls.push_back(w);
        wallGrid_[size_t(ty) * map.w + tx] = int(walls.size()) - 1;
        pushEvent(EventType::WallPlaced, c, t.team, 0);
        break;
    }
    default:
        return;
    }

    t.mana -= def.cost;
    if (t.charges[skill] == def.maxCharges) t.cooldown[skill] = def.cooldown;
    t.charges[skill] -= 1;
}

// ------------------------------------------------------------------ 主循环
void World::updateTank(Tank &t, float dt)
{
    if (!t.alive) {
        t.respawn -= dt;
        if (t.respawn <= 0.f && state == State::Playing) {
            t.alive = true;
            t.hp = cfg::kMaxHp;
            t.mana = cfg::kMaxMana;
            t.pos = spawnForTank(t);
            t.shieldT = t.dashT = 0.f;
            t.fireCd = 0.f;
            for (int i = 0; i < cfg::kSkillCount; ++i) {
                t.cooldown[i] = 0.f;
                t.charges[i] = cfg::skill(i).maxCharges;
            }
            pushEvent(EventType::Respawn, t.pos, t.team, t.id);
        }
        return;
    }

    if (t.fireCd > 0.f) t.fireCd -= dt;
    for (int i = 0; i < cfg::kSkillCount; ++i) {
        const auto &skill = cfg::skill(i);
        if (t.charges[i] >= skill.maxCharges) continue;

        t.cooldown[i] -= dt;
        // 累计帧时间时允许极小的浮点误差。
        while (t.cooldown[i] <= 0.0001f) {
            ++t.charges[i];
            if (t.charges[i] == skill.maxCharges) {
                t.cooldown[i] = 0.f;
                break;
            }
            t.cooldown[i] += skill.cooldown;
        }
    }
    if (t.shieldT > 0.f) t.shieldT = std::max(0.f, t.shieldT - dt);
    if (t.dashT > 0.f) t.dashT = std::max(0.f, t.dashT - dt);

    t.mana = clampf(t.mana + cfg::kManaRegen * dt, 0.f, cfg::kMaxMana);

    const Input &in = input_[size_t(t.id)].in;

    // 炮塔跟随
    t.turretAngle = angleLerp(t.turretAngle, in.aim,
                              clampf(cfg::kTurretRate * dt, 0.f, 1.f));

    // 移动
    Vec2 mv{in.moveX, in.moveY};
    Vec2 dir = mv.len2() > 1e-4f ? mv.norm() : Vec2{0.f, 0.f};
    Vec2 delta;
    if (t.dashT > 0.f) delta = t.dashDir * (cfg::kDashSpeed * dt);
    else if (dir.len2() > 0.f) delta = dir * (cfg::kTankSpeed * dt);

    if (delta.len2() > 1e-6f) {
        t.pos = resolveMove(t.pos, delta, cfg::kTankRadius);
        if (t.dashT <= 0.f && dir.len2() > 0.f) {
            float want = std::atan2(dir.y, dir.x);
            t.bodyAngle = angleLerp(t.bodyAngle, want,
                                    clampf(cfg::kTankTurnRate * dt, 0.f, 1.f));
        }
    }
    t.moving = delta.len2() > 1e-6f && dir.len2() > 0.f;

    if (in.fire) fire(t);
    if (in.skill >= 0) {
        castSkill(t, in.skill);
        input_[size_t(t.id)].in.skill = -1;   // 边沿触发
    }

    if (t.hp < cfg::kMaxHp) {
        constexpr float reach = cfg::kTankRadius + cfg::kHealthPackRadius;
        const auto pack = std::find_if(healthPacks.begin(), healthPacks.end(), [&t](Vec2 pos) {
            return (t.pos - pos).len2() <= reach * reach;
        });
        if (pack != healthPacks.end()) {
            t.hp = std::min(cfg::kMaxHp, t.hp + cfg::kHealthPackHeal);
            pushEvent(EventType::HealthPackPicked, *pack, t.team, t.id);
            healthPacks.erase(pack);
        }
    }
}

void World::updateShells(float dt)
{
    for (auto &s : shells) {
        if (s.dead) continue;
        s.life -= dt;
        if (s.life <= 0.f) {
            s.dead = true;
            continue;
        }
        float travel = s.vel.len() * dt;
        int steps = std::max(1, int(travel / 6.f) + 1);
        Vec2 step = s.vel * (dt / float(steps));

        for (int k = 0; k < steps && !s.dead; ++k) {
            Vec2 prev = s.pos;
            s.pos += step;

            int tx = int(std::floor(s.pos.x / cfg::kTile));
            int ty = int(std::floor(s.pos.y / cfg::kTile));
            int ptx = int(std::floor(prev.x / cfg::kTile));
            int pty = int(std::floor(prev.y / cfg::kTile));

            // 玩家墙
            if (wallIndexAt(tx, ty) >= 0) {
                damageWallAt(tx, ty, cfg::kShellDamage, s.team);
                s.dead = true;
                pushEvent(EventType::Explode, s.pos, s.team, 0);
                break;
            }

            if (solidAt(tx, ty)) {
                bool metal = inBounds(tx, ty) && map.at(tx, ty) == Tile::Metal;
                bool brick = inBounds(tx, ty) && map.at(tx, ty) == Tile::Brick;
                if (metal && s.kind == ShellKind::Ricochet && s.bounces < 1) {
                    bool hitX = solidAt(ptx, ty);
                    bool hitY = solidAt(tx, pty);
                    if (hitX && !hitY) s.vel.x = -s.vel.x;
                    else if (hitY && !hitX) s.vel.y = -s.vel.y;
                    else { s.vel.x = -s.vel.x; s.vel.y = -s.vel.y; }
                    s.bounces += 1;
                    s.pos = prev;
                    pushEvent(EventType::Ricochet, s.pos, s.team, 0);
                } else if (brick) {
                    // 砖墙可破坏：三发打穿
                    size_t bi = size_t(ty) * map.w + tx;
                    if (brickHp[bi] > 0) brickHp[bi] -= 1;
                    pushEvent(EventType::BrickHit, s.pos, s.team, 0);
                    if (brickHp[bi] == 0) {
                        map.set(tx, ty, Tile::Floor);
                        pushEvent(EventType::WallBreak,
                                  Vec2{(tx + .5f) * cfg::kTile, (ty + .5f) * cfg::kTile},
                                  s.team, 1);
                    }
                    s.dead = true;
                    pushEvent(EventType::Explode, s.pos, s.team, 0);
                } else {
                    s.dead = true;
                    pushEvent(metal ? EventType::Ricochet : EventType::Explode,
                              s.pos, s.team, 0);
                }
                break;
            }

            // 坦克
            for (auto &t : tanks) {
                if (!t.alive || t.team == s.team) continue;
                if ((t.pos - s.pos).len() < cfg::kTankRadius + cfg::kShellRadius) {
                    const bool shielded = t.shieldT > 0.f;
                    damageTank(t, cfg::kShellDamage, s.owner);
                    s.dead = true;
                    if (!shielded) pushEvent(EventType::Explode, s.pos, s.team, 1);
                    break;
                }
            }

            // 摄像头（可被任何一方打掉，敌我皆可）
            if (!s.dead) {
                for (auto &c : cameras) {
                    if (c.dead) continue;
                    if ((c.pos - s.pos).len() < 14.f) {
                        c.hp -= cfg::kShellDamage;
                        s.dead = true;
                        if (c.hp <= 0.f) {
                            c.dead = true;
                            pushEvent(EventType::CameraKilled, c.pos, c.team, 0);
                        }
                        break;
                    }
                }
            }
        }
    }

    shells.erase(std::remove_if(shells.begin(), shells.end(),
                                [](const Shell &s) { return s.dead; }),
                 shells.end());
}

void World::updateCameras(float dt)
{
    for (auto &c : cameras)
        if (c.deployT < 1.f) c.deployT = std::min(1.f, c.deployT + dt * 2.f);
    cameras.erase(std::remove_if(cameras.begin(), cameras.end(),
                                 [](const CameraDevice &c) { return c.dead; }),
                  cameras.end());
}

void World::updateMatch(float dt)
{
    elapsed += dt;
    matchTime -= dt;

    radarT -= dt;
    if (radarT <= 0.f && state == State::Playing) {
        radarT = cfg::kRadarAt;
        radarFlash = cfg::kRadarDur;
        pushEvent(EventType::Radar, map.center, 0, 0);
    }
    if (radarFlash > 0.f) radarFlash = std::max(0.f, radarFlash - dt);

    if (state == State::Playing) {
        if (matchTime <= 0.f || score[0] >= cfg::kScoreToWin || score[1] >= cfg::kScoreToWin) {
            state = State::Ended;
            matchTime = std::max(0.f, matchTime);
            if (score[0] != score[1]) winner = score[0] > score[1] ? 0 : 1;
            else {
                const float h0 = teamArmor(0), h1 = teamArmor(1);
                winner = h0 == h1 ? -1 : (h0 > h1 ? 0 : 1);
            }
        }
    }
}

void World::updateHealthPackSpawn(float dt)
{
    healthPackCountdown_ -= dt;
    if (healthPackCountdown_ > 0.f) return;
    healthPackCountdown_ += cfg::kHealthPackInterval;
    if (healthPacks.size() >= cfg::kMaxHealthPacks) return;

    // 从出生点沿可通行的格子搜索，避免把血包刷进封闭区域。
    constexpr float tile = cfg::kTile;
    std::vector<uint8_t> visited(map.tiles.size());
    std::vector<std::pair<int, int>> reachable;
    const auto visit = [&](int x, int y) {
        if (solidAt(x, y)) return;
        const size_t index = size_t(y) * map.w + x;
        if (visited[index]) return;
        visited[index] = 1;
        reachable.emplace_back(x, y);
    };
    for (const auto &spawns : map.spawns)
        for (Vec2 pos : spawns)
            visit(int(std::floor(pos.x / tile)), int(std::floor(pos.y / tile)));

    std::vector<Vec2> candidates;
    for (size_t i = 0; i < reachable.size(); ++i) {
        const auto [x, y] = reachable[i];
        visit(x - 1, y);
        visit(x + 1, y);
        visit(x, y - 1);
        visit(x, y + 1);
        if (map.at(x, y) != Tile::Floor) continue;
        const Vec2 pos{(x + .5f) * tile, (y + .5f) * tile};
        const auto nearSpawn = [pos](Vec2 spawn) { return (pos - spawn).len2() < 16.f * tile * tile; };
        if (std::any_of(map.spawns[0].begin(), map.spawns[0].end(), nearSpawn) ||
            std::any_of(map.spawns[1].begin(), map.spawns[1].end(), nearSpawn)) continue;
        if (std::any_of(tanks.begin(), tanks.end(), [pos](const Tank &tank) {
            return tank.alive && (pos - tank.pos).len2() < 4.f * tile * tile;
        })) continue;
        if (std::any_of(healthPacks.begin(), healthPacks.end(), [pos](Vec2 pack) {
            return (pos - pack).len2() < 9.f * tile * tile;
        })) continue;
        candidates.push_back(pos);
    }
    if (candidates.empty()) return;
    std::uniform_int_distribution<size_t> pick(0, candidates.size() - 1);
    healthPacks.push_back(candidates[pick(healthPackRng_)]);
}

void World::tick(float dt)
{
    if (dt <= 0.f) return;
    dt = std::min(dt, 0.05f);

    if (state == State::Playing) {
        // 交替更新顺序，消除先手优势（对称地图上否则蓝队必然占优）
        ++tickCount;
        if (tickCount & 1) {
            for (auto it = tanks.rbegin(); it != tanks.rend(); ++it) updateTank(*it, dt);
        } else {
            for (auto &t : tanks) updateTank(t, dt);
        }
        updateShells(dt);
        updateHealthPackSpawn(dt);
    }
    updateCameras(dt);
    updateMatch(dt);
}

} // namespace lt
