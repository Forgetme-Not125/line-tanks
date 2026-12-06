// 单元测试：覆盖对称性、碰撞、视野、技能、伤害、协议序列化、寻路。
// 不需要创建窗口。

#include <QByteArray>
#include <QDataStream>

#include <cmath>
#include <cstdio>

#include "core/Bot.h"
#include "core/Map.h"
#include "core/Types.h"
#include "core/World.h"
#include "net/Net.h"
#include "ui/GameView.h"

namespace lt {
namespace {

int g_fail = 0;
int g_pass = 0;

void check(bool cond, const char *name)
{
    if (cond) {
        ++g_pass;
        std::printf("[ ok ] %s\n", name);
    } else {
        ++g_fail;
        std::printf("[FAIL] %s\n", name);
    }
}

bool near(float a, float b, float eps = 0.5f) { return std::fabs(a - b) <= eps; }

// 找一段连续空地（用于放置测试用坦克）
Vec2 openSpot(const World &w, int span)
{
    for (int ty = 2; ty < w.map.h - 2; ++ty)
        for (int tx = 2; tx < w.map.w - 2 - span; ++tx) {
            bool ok = true;
            for (int k = 0; k < span; ++k)
                if (w.map.at(tx + k, ty) != Tile::Floor) { ok = false; break; }
            if (ok)
                return Vec2{(tx + 0.5f) * cfg::kTile, (ty + 0.5f) * cfg::kTile};
        }
    return w.map.center;
}

// 1. 地图左右镜像对称
void testMapSymmetry()
{
    MapData m = MapData::arena();
    bool sym = true;
    for (int y = 0; y < m.h && sym; ++y)
        for (int x = 0; x < m.w / 2; ++x)
            if (m.at(x, y) != m.at(m.w - 1 - x, y)) { sym = false; break; }
    check(sym, "地图左右对称");
    check(m.spawns[0].size() == 2 && m.spawns[1].size() == 2, "双方各两个出生点");
    check(m.spawns[0][0].x < m.worldW() * 0.5f, "蓝队出生点在左半场");
}

// 2. 坦克撞墙不会穿过去
void testCollision()
{
    World w;
    w.reset(MapData::arena());
    w.state = World::State::Playing;
    int id = w.addTank(0, "t");
    Tank &t = w.tanks[size_t(id)];

    // 放到贴着一堵砖墙的位置，然后持续往墙里推
    t.pos = Vec2{9 * cfg::kTile + 16.f, 3 * cfg::kTile + 16.f};
    Vec2 start = t.pos;
    Input in;
    in.moveX = -1.f;   // 向左推
    in.aim = 3.14159f;
    for (int i = 0; i < 240; ++i) {
        w.setInput(id, in);
        w.tick(1.f / 60.f);
    }
    bool blocked = t.pos.x > 6.f * cfg::kTile;
    check(blocked, "坦克被墙挡住，没有穿墙");
    check((t.pos - start).len() < 300.f, "移动距离被墙体限制");
}

// 3. 视线被砖墙遮挡
void testLineOfSight()
{
    World w;
    w.reset(MapData::arena());
    // 找一堵砖墙两侧的点
    Vec2 a{4 * cfg::kTile + 16.f, 3 * cfg::kTile + 16.f};
    Vec2 b{16 * cfg::kTile + 16.f, 3 * cfg::kTile + 16.f};
    bool clear = w.segmentClear(a, b);
    check(!clear, "跨越砖墙的视线被遮挡");

    Vec2 c{3 * cfg::kTile + 16.f, 6 * cfg::kTile + 16.f};
    Vec2 d{5 * cfg::kTile + 16.f, 6 * cfg::kTile + 16.f};
    check(w.segmentClear(c, d), "同区域短距离视线通畅");
    (void)w;
}

// 4. 视野多边形点数正确且半径受限
void testVisionPolygon()
{
    World w;
    w.reset(MapData::arena());
    int n = 128;
    auto poly = w.visionPolygon(w.map.center, 120.f, n);
    check(int(poly.size()) == n, "视野多边形点数正确");
    bool inRange = true;
    for (auto &p : poly)
        if ((p - w.map.center).len() > 121.f) { inRange = false; break; }
    check(inRange, "视野射线不超过设定半径");
}

// 5. 技能：蓝耗、冷却、充能
void testSkills()
{
    World w;
    w.reset(MapData::arena());
    w.state = World::State::Playing;
    int id = w.addTank(0, "t");
    Tank &t = w.tanks[size_t(id)];
    t.pos = Vec2{20 * cfg::kTile + 16.f, 6 * cfg::kTile + 16.f};
    t.turretAngle = 0.f;

    float mana0 = t.mana;
    Input in;
    in.skill = cfg::SK_Shield;
    w.setInput(id, in);
    w.tick(1.f / 60.f);
    check(t.mana < mana0, "技能扣蓝");
    check(t.cooldown[cfg::SK_Shield] > 0.f, "技能进入冷却");
    check(t.shieldT > 0.f, "护盾生效");

    // 蓝量不足时不能放
    Tank &t2 = *w.tank(id);
    t2.mana = 0.f;
    t2.cooldown[cfg::SK_Wall] = 0.f;
    check(!t2.canCast(cfg::SK_Wall), "蓝量不足时无法施放");

    t.mana = cfg::kMaxMana;
    in.skill = cfg::SK_Dash;
    w.setInput(id, in);
    constexpr float dt = 1.f / cfg::kTickHz;
    w.tick(dt);
    for (int i = 0; i < 4 * cfg::kTickHz - 1; ++i) w.tick(dt);
    check(!t.canCast(cfg::SK_Dash), "冲刺在 4 秒前仍在冷却");
    w.tick(dt);
    check(t.canCast(cfg::SK_Dash) && t.charges[cfg::SK_Dash] == 1, "冲刺满 4 秒恢复 1 次");
    w.setInput(id, in);
    w.tick(dt);
    check(t.dashT > 0.f && t.charges[cfg::SK_Dash] == 0, "冷却结束后可以再次冲刺");
}

// 6. 筑墙：生成实体并阻挡移动
void testWallSkill()
{
    World w;
    w.reset(MapData::arena());
    w.state = World::State::Playing;
    int id = w.addTank(0, "t");
    Tank &t = w.tanks[size_t(id)];
    const Vec2 start = openSpot(w, 4);
    t.pos = start;
    t.turretAngle = 0.f;   // 朝右
    t.cooldown[cfg::SK_Wall] = 0.f;
    t.charges[cfg::SK_Wall] = 2;
    t.mana = cfg::kMaxMana;

    Input in;
    in.skill = cfg::SK_Wall;
    in.aim = 0.f;
    w.setInput(id, in);
    w.tick(1.f / 60.f);
    check(!w.walls.empty(), "筑墙生成了墙体");

    if (!w.walls.empty()) {
        int tx = w.walls[0].tx, ty = w.walls[0].ty;
        check(w.solidAt(tx, ty), "玩家墙阻挡移动");
        check(w.opaqueAt(tx, ty), "玩家墙阻挡视线");
    }

    constexpr float dt = 1.f / cfg::kTickHz;
    for (int i = 0; i < 3 * cfg::kTickHz - 1; ++i) w.tick(dt);
    t.pos = start + Vec2{2.f * cfg::kTile, 0.f};
    w.setInput(id, in);
    w.tick(dt);
    check(w.walls.size() == 2 && t.charges[cfg::SK_Wall] == 0, "筑墙有剩余次数时可继续使用");
    for (int i = 0; i < 6 * cfg::kTickHz; ++i) w.tick(dt);
    check(t.canCast(cfg::SK_Wall) && t.charges[cfg::SK_Wall] == 1, "筑墙在第一次消耗后 9 秒补回 1 次");
    for (int i = 0; i < 9 * cfg::kTickHz; ++i) w.tick(dt);
    check(t.charges[cfg::SK_Wall] == 2 && t.cooldown[cfg::SK_Wall] == 0.f, "筑墙按顺序补满两次");
}

// 7. 炮弹伤害与护盾抵挡
void testDamage()
{
    World w;
    w.reset(MapData::arena());
    w.state = World::State::Playing;
    int a = w.addTank(0, "a");
    int b = w.addTank(1, "b");
    Vec2 spot = openSpot(w, 5);
    w.tanks[size_t(a)].pos = spot;
    w.tanks[size_t(b)].pos = Vec2{spot.x + 3.f * cfg::kTile, spot.y};
    w.tanks[size_t(a)].turretAngle = 0.f;

    Input in;
    in.fire = true;
    in.aim = 0.f;
    w.setInput(a, in);
    for (int i = 0; i < 40; ++i) w.tick(1.f / 60.f);

    Tank &tb = w.tanks[size_t(b)];
    check(tb.hp < cfg::kMaxHp, "炮弹命中扣血");

    // 护盾
    World w2;
    w2.reset(MapData::arena());
    w2.state = World::State::Playing;
    int a2 = w2.addTank(0, "a");
    int b2 = w2.addTank(1, "b");
    Vec2 spot2 = openSpot(w2, 5);
    w2.tanks[size_t(a2)].pos = spot2;
    w2.tanks[size_t(b2)].pos = Vec2{spot2.x + 3.f * cfg::kTile, spot2.y};
    w2.tanks[size_t(a2)].turretAngle = 0.f;
    w2.tanks[size_t(b2)].shieldT = 1.0f;
    float hp0 = w2.tanks[size_t(b2)].hp;
    w2.setInput(a2, in);
    for (int i = 0; i < 40; ++i) w2.tick(1.f / 60.f);
    check(near(w2.tanks[size_t(b2)].hp, hp0, 0.01f), "护盾挡下炮弹");
}

// 8. 快照序列化往返
void testSnapshotRoundtrip()
{
    World w;
    w.reset(MapData::arena());
    w.state = World::State::Playing;
    for (int i = 0; i < 4; ++i) w.addTank(i % 2, "p");
    w.tanks[0].pos = Vec2{300.f, 200.f};
    w.tanks[0].hp = 77.f;
    w.tanks[1].pos = Vec2{900.f, 500.f};
    w.score[0] = 3;
    w.score[1] = 2;
    w.healthPacks.push_back({420.f, 370.f});

    QByteArray buf;
    QDataStream out(&buf, QIODevice::WriteOnly);
    out.setByteOrder(QDataStream::LittleEndian);
    out.setFloatingPointPrecision(QDataStream::SinglePrecision);
    writeSnapshot(out, w, 42);

    World w2;
    QDataStream in(buf);
    in.setByteOrder(QDataStream::LittleEndian);
    in.setFloatingPointPrecision(QDataStream::SinglePrecision);
    int tick = 0;
    bool ok = readSnapshot(in, w2, tick);

    check(ok, "快照反序列化成功");
    check(tick == 42, "tick 一致");
    check(w2.tanks.size() == w.tanks.size(), "坦克数量一致");
    check(near(w2.tanks[0].hp, 77.f), "血量一致");
    check(near(w2.tanks[1].pos.x, 900.f, 1.f), "坐标一致");
    check(w2.score[0] == 3 && w2.score[1] == 2, "比分一致");
    check(w2.healthPacks.size() == 1 && (w2.healthPacks.front() - w.healthPacks.front()).len2() == 0.f,
          "快照保留血包位置");
}

// 9. 分帧：粘包与半包
void testFraming()
{
    QByteArray payload;
    QDataStream ds(&payload, QIODevice::WriteOnly);
    ds << quint32(7) << float(3.5f);

    QByteArray stream;
    stream.append(packFrame(Msg::Ping, payload));
    stream.append(packFrame(Msg::Hello, payload));

    QByteArray buf;
    Msg m;
    QByteArray out;
    // 半包
    buf.append(stream.left(3));
    check(!takeFrame(buf, m, out), "半包不产生帧");
    // 补齐
    buf.append(stream.mid(3));
    int count = 0;
    while (takeFrame(buf, m, out)) ++count;
    check(count == 2, "粘包被正确拆成两帧");
}

// 10. Bot 寻路能找到路径
void testPathfinding()
{
    World w;
    w.reset(MapData::arena());
    w.state = World::State::Playing;
    BotBrain brain(0, 1);

    Vec2 from = w.map.spawns[0][0];
    Vec2 to = w.map.spawns[1][0];
    // findPath 是私有的，这里通过行为间接验证：让 Bot 跑一段时间应当接近目标
    int id = w.addTank(0, "b");
    w.tanks[size_t(id)].pos = from;
    w.tanks[size_t(id)].isBot = true;

    BotManager bm;
    bm.ensure(id, 2);
    Vec2 startPos = w.tanks[size_t(id)].pos;
    for (int i = 0; i < 60 * 8; ++i) {
        bm.update(w, 1.f / 60.f);
        w.tick(1.f / 60.f);
    }
    float moved = (w.tanks[size_t(id)].pos - startPos).len();
    check(moved > 100.f, "Bot 能在 8 秒内自主移动超过 100px");
    (void)to;
}

void testCameraLimit()
{
    World w;
    w.reset(MapData::arena());
    w.state = World::State::Playing;
    const int owner = w.addTank(0, "p1");
    const int teammate = w.addTank(0, "p2");
    const Vec2 spot = openSpot(w, 4);
    auto deploy = [&](int id, float offset) {
        Tank &tank = *w.tank(id);
        tank.pos = spot + Vec2{offset, 0.f};
        tank.mana = cfg::kMaxMana;
        tank.cooldown[cfg::SK_Camera] = 0.f;
        tank.charges[cfg::SK_Camera] = 1;
        Input in;
        in.aim = 0.f;
        in.skill = cfg::SK_Camera;
        w.setInput(id, in);
        w.tick(1.f / 60.f);
    };
    deploy(owner, 0.f);
    if (w.cameras.empty()) { check(false, "摄像头可部署在空地"); return; }
    const int first = w.cameras.front().id;
    deploy(teammate, 50.f);
    deploy(owner, 24.f);
    deploy(owner, 74.f);
    int fromOwner = 0, fromTeammate = 0;
    bool oldestRemains = false;
    for (const auto &camera : w.cameras) {
        fromOwner += camera.owner == owner;
        fromTeammate += camera.owner == teammate;
        oldestRemains |= camera.id == first;
    }
    check(fromOwner == 2 && fromTeammate == 1 && !oldestRemains,
          "第三个摄像头只替换自己最早放下的摄像头");
}

void testHealthPacks()
{
    for (const MapData &map : {MapData::arena(), MapData::depot()}) {
        World w;
        w.reset(map);
        const auto advance = [&w](float seconds) {
            for (int i = 0; i < int(std::round(seconds * 20.f)); ++i) w.tick(.05f);
        };
        advance(cfg::kHealthPackFirstAt + .25f);
        check(w.healthPacks.empty(), "准备房间时不会刷新血包");
        w.state = World::State::Playing;
        advance(cfg::kHealthPackFirstAt - .25f);
        check(w.healthPacks.empty(), "血包不会提前刷新");
        advance(.5f);
        check(w.healthPacks.size() == 1, "开局按时刷新一个血包");
        advance(cfg::kHealthPackInterval * 3);
        check(w.healthPacks.size() == cfg::kMaxHealthPacks, "血包按间隔刷新且最多同时存在两个");

        bool valid = !w.healthPacks.empty();
        for (Vec2 pos : w.healthPacks) {
            valid &= map.at(int(pos.x / cfg::kTile), int(pos.y / cfg::kTile)) == Tile::Floor &&
                     !w.blockedAt(pos, cfg::kTankRadius);
            for (const auto &spawns : map.spawns)
                for (Vec2 spawn : spawns) valid &= (pos - spawn).len() >= 4.f * cfg::kTile;
        }
        check(valid, "血包生成于远离出生点的可通行空地");
        w.reset(map);
        check(w.healthPacks.empty(), "新对局清空旧血包");
    }

    World w;
    w.state = World::State::Playing;
    const int id = w.addTank(0, "p");
    const int otherId = w.addTank(1, "q");
    Tank &player = *w.tank(id);
    Tank &other = *w.tank(otherId);
    const Vec2 spot = openSpot(w, 4);
    player.pos = spot;
    w.healthPacks.push_back(spot);
    w.tick(.05f);
    check(player.hp == cfg::kMaxHp && w.healthPacks.size() == 1, "满装甲经过血包时不消耗");
    player.hp = 20.f;
    other.hp = 20.f;
    other.pos = spot;
    w.tick(.05f);
    check(player.hp + other.hp == 90.f && w.healthPacks.empty(), "两辆坦克接触同一血包时只回复一次 50 点");
    other.pos = w.teamSpawn(other.team, 0);
    player.hp = 75.f;
    w.healthPacks.push_back(spot);
    w.tick(.05f);
    check(player.hp == cfg::kMaxHp && w.healthPacks.empty(), "拾取血包后装甲不会超过 100");
}

void testRespawnCamera()
{
    World w;
    w.reset(MapData::depot());
    w.state = World::State::Playing;
    w.addTank(1, "enemy");
    const int allyId = w.addTank(0, "ally");
    const int localId = w.addTank(0, "local");
    Tank &me = *w.tank(localId);
    Tank &ally = *w.tank(allyId);
    me.pos = w.map.center - Vec2{80.f, 0.f};
    ally.pos = w.map.center + Vec2{80.f, 0.f};

    RenderOpts opts;
    opts.width = 760;
    opts.height = 510;
    opts.zoom = 1.5f;
    check(makeCamera(w, localId, opts).followedTank == localId, "存活时镜头跟随自己的坦克");

    me.alive = false;
    me.respawn = cfg::kRespawnTime;
    const Camera onAlly = makeCamera(w, localId, opts);
    ally.pos.y += 20.f;
    const Camera moved = makeCamera(w, localId, opts);
    check(onAlly.followedTank == allyId && moved.followedTank == allyId &&
              near(moved.center.y - onAlly.center.y, 20.f),
          "阵亡后镜头跟随存活队友移动");

    ally.alive = false;
    ally.respawn = cfg::kRespawnTime;
    const Camera fallback = makeCamera(w, localId, opts);
    check(fallback.followedTank == -1 && (fallback.anchor - w.teamSpawn(me.team, 1)).len() < 0.5f,
          "队友都阵亡时镜头指向自己的出生点");

    me.respawn = 0.f;
    w.tick(1.f / 60.f);
    const Camera revived = makeCamera(w, localId, opts);
    check(me.alive && revived.followedTank == localId && (revived.anchor - me.pos).len() < 0.5f,
          "复活后镜头立即切回自己的坦克");
}

} // namespace

int runUnitTests()
{
    std::printf("===== unit tests =====\n");
    testMapSymmetry();
    testCollision();
    testLineOfSight();
    testVisionPolygon();
    testSkills();
    testWallSkill();
    testCameraLimit();
    testRespawnCamera();
    testHealthPacks();
    testDamage();
    testSnapshotRoundtrip();
    testFraming();
    testPathfinding();

    std::printf("\n%d passed, %d failed\n", g_pass, g_fail);
    return g_fail;
}

} // namespace lt
