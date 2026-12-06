#include "GameView.h"

#include "ui/Audio.h"

#include <QFocusEvent>
#include <QFont>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPolygon>
#include <QRegion>
#include <QTimer>

#include <algorithm>
#include <cmath>

namespace lt {

namespace {

constexpr int T = cfg::kTile;
constexpr float kPi = 3.14159265f;
const QColor kArmorColor(126, 216, 152);

void outlineWall(QPainter &p, const QRectF &rect, const QColor &highlight)
{
    const QRectF edge = rect.adjusted(1, 1, -1, -1);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(14, 18, 20, 230), 2));
    p.drawRect(edge);
    p.setPen(QPen(highlight, 2));
    p.drawLine(edge.topLeft() + QPointF(1, 1), edge.topRight() + QPointF(-1, 1));
    p.drawLine(edge.topLeft() + QPointF(1, 1), edge.bottomLeft() + QPointF(1, -1));
}

inline int dir8(float angle)
{
    float a = angle + kPi * 0.5f;
    int i = int(std::lround(a / (kPi / 4.f))) % 8;
    if (i < 0) i += 8;
    return i;
}

inline const char *teamName(int t) { return t == 0 ? "blue" : "red"; }

QColor teamColor(int team) { return team == 0 ? QColor(107, 190, 255) : QColor(255, 122, 102); }

inline uint32_t hash2(int x, int y, int s)
{
    uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u + uint32_t(s) * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

inline QColor colFor(Tile t)
{
    switch (t) {
    case Tile::Brick:  return QColor(74, 73, 71);
    case Tile::Metal:  return QColor(58, 63, 69);
    case Tile::Grass:  return QColor(68, 104, 54);
    case Tile::Water:  return QColor(46, 64, 80);
    case Tile::Pit:    return QColor(14, 15, 17);
    case Tile::Border: return QColor(34, 36, 39);
    default:           return QColor(34, 36, 39);
    }
}

} // namespace

// ================================================================== 相机
Camera makeCamera(const World &w, int localTank, const RenderOpts &opts)
{
    Camera cam;
    cam.zoom = opts.zoom <= 0.f ? 1.f : opts.zoom;
    const Tank *me = w.tank(localTank);
    const Tank *follow = me;
    if (me && !me->alive && w.state == World::State::Playing) {
        const auto teammate = std::find_if(w.tanks.begin(), w.tanks.end(), [me](const Tank &tank) {
            return tank.team == me->team && tank.alive;
        });
        follow = teammate == w.tanks.end() ? nullptr : &*teammate;
    }
    cam.followedTank = follow ? follow->id : -1;
    if (follow) cam.anchor = follow->pos;
    else if (me) cam.anchor = w.spawnForTank(*me);
    else cam.anchor = w.map.center;

    float halfW = opts.width * 0.5f / cam.zoom;
    float halfH = opts.height * 0.5f / cam.zoom;
    float mw = w.map.worldW(), mh = w.map.worldH();

    float cx = cam.anchor.x, cy = cam.anchor.y;
    if (mw > halfW * 2.f) cx = clampf(cx, halfW, mw - halfW);
    else cx = mw * 0.5f;
    if (mh > halfH * 2.f) cy = clampf(cy, halfH, mh - halfH);
    else cy = mh * 0.5f;

    cam.center = Vec2{cx, cy};
    return cam;
}

// ================================================================== 特效
void FxSystem::spawn(Kind k, Vec2 pos, int team, float dur, int extra)
{
    Item it;
    it.kind = k;
    it.pos = pos;
    it.team = team;
    it.t = 0.f;
    it.dur = dur > 0.f ? dur : 0.4f;
    it.extra = extra;
    items_.push_back(it);
    if (items_.size() > 400) items_.erase(items_.begin(), items_.begin() + 100);
}

void FxSystem::update(float dt)
{
    for (auto &it : items_) it.t += dt;
    items_.erase(std::remove_if(items_.begin(), items_.end(),
                                [](const Item &i) { return i.t >= i.dur; }),
                 items_.end());
}

float FxSystem::strength(Kind kind, int tankId) const
{
    for (auto it = items_.rbegin(); it != items_.rend(); ++it)
        if (it->kind == kind && it->extra == tankId) return 1.f - it->t / it->dur;
    return 0.f;
}

void FxSystem::draw(QPainter &p, const Assets &A, const World &w, int team, bool showFog) const
{
    for (const auto &it : items_) {
        if (showFog && it.team != team && it.kind != Radar && !w.canSee(team, it.pos)) continue;
        float k = it.dur > 0.f ? clampf(it.t / it.dur, 0.f, 0.999f) : 0.f;
        QString name;
        int frames = 1;
        QSize sz(32, 32);
        bool centered = true;

        switch (it.kind) {
        case ExplodeSmall: name = "fx/fx_explosion_small_%1"; frames = 6; sz = QSize(32, 32); break;
        case ExplodeMid:   name = "fx/fx_explosion_mid_%1";   frames = 8; sz = QSize(64, 64); break;
        case ExplodeBig:   name = "fx/fx_explosion_big_%1";   frames = 10; sz = QSize(96, 96); break;
        case Muzzle:       name = "fx/fx_muzzle_%1";          frames = 3; sz = QSize(40, 40); break;
        case Impact:       name = "fx/fx_impact_%1";          frames = 4; sz = QSize(26, 26); break;
        case Smoke:        name = "fx/fx_smoke_%1";           frames = 8; sz = QSize(48, 48); break;
        case Radar:        name = "fx/fx_radar_%1";           frames = 8; sz = QSize(200, 200); break;
        case Shield:
            name = QString("fx/fx_shield_%1_%2").arg(teamName(it.team)).arg(int(k * 8) % 8);
            sz = QSize(84, 84);
            break;
        case Dash:
            name = QString("fx/fx_dash_%1_%2").arg(teamName(it.team)).arg(std::min(2, int(k * 3)));
            sz = QSize(73, 73);
            break;
        case WallRise:
            name = QString("fx/fx_wallrise_%1_%2").arg(teamName(it.team)).arg(std::min(4, int(k * 5)));
            sz = QSize(32, 32);
            break;
        case WallBreak:
            name = QString("fx/fx_wallbreak_%1_%2").arg(teamName(it.team)).arg(std::min(4, int(k * 5)));
            sz = QSize(32, 32);
            break;
        case Spawn:
            name = QString("tanks/fx_spawn_%1_%2").arg(teamName(it.team)).arg(std::min(7, int(k * 8)));
            sz = QSize(73, 73);
            break;
        case HitSpark:
        case BrickDust: {
            const bool dust = it.kind == BrickDust;
            p.setPen(Qt::NoPen);
            p.setBrush(dust ? QColor(194, 158, 113, int(165 * (1.f - k)))
                            : QColor(255, 212, 129, int(255 * (1.f - k))));
            for (int i = 0; i < 9; ++i) {
                const float a = i * 2.4f;
                const float r = (10.f + float(i % 4) * 5.f) * k;
                const float size = dust ? (3.f + 3.f * k) : 2.4f;
                p.drawRect(QRectF(it.pos.x + std::cos(a) * r, it.pos.y + std::sin(a) * r, size, size));
            }
            continue;
        }
        default:
            continue;
        }

        if (frames > 1 && name.contains("%1"))
            name = name.arg(std::min(frames - 1, int(k * frames)));

        QPixmap px = A.get(name);
        if (centered) {
            p.drawPixmap(QRectF(it.pos.x - sz.width() * 0.5f, it.pos.y - sz.height() * 0.5f,
                                sz.width(), sz.height()),
                         px, QRectF(px.rect()));
        }
    }
}

// ================================================================== 视野
static void computeVision(const World &w, int team, std::vector<uint8_t> &vis)
{
    const size_t n = size_t(w.map.w) * w.map.h;
    if (vis.size() != n) vis.assign(n, 0);
    std::fill(vis.begin(), vis.end(), 0);

    auto mark = [&](Vec2 origin, float range) {
        int x0 = int((origin.x - range) / T);
        int x1 = int((origin.x + range) / T) + 1;
        int y0 = int((origin.y - range) / T);
        int y1 = int((origin.y + range) / T) + 1;
        x0 = std::max(0, x0); y0 = std::max(0, y0);
        x1 = std::min(w.map.w - 1, x1); y1 = std::min(w.map.h - 1, y1);
        for (int ty = y0; ty <= y1; ++ty) {
            for (int tx = x0; tx <= x1; ++tx) {
                Vec2 c{(tx + .5f) * T, (ty + .5f) * T};
                if ((c - origin).len() > range) continue;
                Vec2 target = c;
                if (w.opaqueAt(tx, ty)) {
                    Vec2 delta = origin - c;
                    float axis = std::max(std::abs(delta.x), std::abs(delta.y));
                    if (axis > T * .5f) target += delta * ((T * .5f + 1.f) / axis);
                }
                if (!w.segmentClear(origin, target)) continue;
                vis[size_t(ty) * w.map.w + tx] = 2;
            }
        }
    };

    for (const auto &t : w.tanks) {
        if (t.team != team || !t.alive) continue;
        mark(t.pos, cfg::kVisionRange);
    }
    for (const auto &c : w.cameras) {
        if (c.team != team || c.dead) continue;
        mark(c.pos, cfg::kCameraRange);
    }
}

// ================================================================== 绘制
static void drawTiles(QPainter &p, const World &w, const Assets &A, const Camera &cam,
                      const RenderOpts &o, std::vector<uint8_t> &vis, FogState *fog)
{
    float halfW = o.width * 0.5f / cam.zoom;
    float halfH = o.height * 0.5f / cam.zoom;
    int x0 = std::max(0, int((cam.center.x - halfW) / T) - 1);
    int x1 = std::min(w.map.w - 1, int((cam.center.x + halfW) / T) + 1);
    int y0 = std::max(0, int((cam.center.y - halfH) / T) - 1);
    int y1 = std::min(w.map.h - 1, int((cam.center.y + halfH) / T) + 1);

    // 地板
    for (int ty = y0; ty <= y1; ++ty) {
        for (int tx = x0; tx <= x1; ++tx) {
            Tile t = w.map.at(tx, ty);
            QRectF r(tx * T, ty * T, T, T);
            if (t == Tile::Water) {
                p.drawPixmap(r, A.get("tiles/water_0"), QRectF(A.get("tiles/water_0").rect()));
                continue;
            }
            if (t == Tile::Pit) {
                p.drawPixmap(r, A.get("tiles/pit_0"), QRectF(A.get("tiles/pit_0").rect()));
                continue;
            }
            uint32_t h = hash2(tx, ty, 7);
            int v = int(h % 3);
            uint32_t pick = (h >> 3) % 100;
            char k = pick < 80 ? 'a' : (pick < 92 ? 'b' : (pick < 98 ? 'c' : 'd'));
            QString floorName = QString("tiles/floor_%1_%2").arg(k).arg(v);
            QPixmap fp = A.get(floorName);
            p.drawPixmap(r, fp, QRectF(fp.rect()));
            // 稀疏装饰：只有极少数格子额外叠加藤蔓或裂纹
            if ((h >> 9) % 41 == 0) {
                QString deco = QString("tiles/deco_vine_%1").arg((h >> 5) % 8, 2, 10, QChar('0'));
                p.drawPixmap(r, A.get(deco), QRectF(A.get(deco).rect()));
            } else if ((h >> 9) % 67 == 0) {
                QString deco = QString("tiles/deco_crack_%1").arg((h >> 6) % 3, 2, 10, QChar('0'));
                p.drawPixmap(r, A.get(deco), QRectF(A.get(deco).rect()));
            }
        }
    }

    if (w.map.depotTheme) {
        const float centerX = w.map.worldW() * .5f;
        const QColor lane(194, 165, 109, 138);
        p.setPen(QPen(lane, 2, Qt::DashLine));
        p.drawLine(QPointF(2 * T, 13.75f * T), QPointF(w.map.worldW() - 2 * T, 13.75f * T));
        p.drawLine(QPointF(2 * T, 12.85f * T), QPointF(w.map.worldW() - 2 * T, 12.85f * T));
        p.setPen(QPen(QColor(110, 169, 174, 138), 2, Qt::DashLine));
        p.drawLine(QPointF(5 * T, 8.7f * T), QPointF(w.map.worldW() - 5 * T, 8.7f * T));
        QFont stencil("Microsoft YaHei");
        stencil.setBold(true);
        stencil.setPixelSize(13);
        p.setFont(stencil);
        p.setPen(QColor(221, 200, 151, 170));
        p.drawText(QRectF(centerX - 60, 13.0f * T, 120, 21), Qt::AlignCenter, QStringLiteral("装卸区"));
        p.setPen(QColor(167, 211, 213, 170));
        p.drawText(QRectF(centerX - 60, 8.05f * T, 120, 19), Qt::AlignCenter, QStringLiteral("维修通道"));
        p.drawText(QRectF(centerX - 60, 21.05f * T, 120, 19), Qt::AlignCenter, QStringLiteral("排水渠"));
    }

    // 墙体
    for (int ty = y0; ty <= y1; ++ty) {
        for (int tx = x0; tx <= x1; ++tx) {
            Tile t = w.map.at(tx, ty);
            QRectF r(tx * T, ty * T, T, T);
            QString name;
            if (t == Tile::Brick) {
                size_t i = size_t(ty) * w.map.w + tx;
                uint8_t hp = w.brickHp.empty() ? 3 : w.brickHp[i];
                int state = hp >= 3 ? 0 : (hp == 2 ? 1 : 2);
                bool aboveWall = ty > 0 && w.map.at(tx, ty - 1) != Tile::Brick;
                name = aboveWall && state == 0
                           ? QString("tiles/wall_brick_top_%1").arg(state)
                           : QString("tiles/wall_brick_%1").arg(state);
            } else if (t == Tile::Metal) {
                name = QString("tiles/wall_metal_%1").arg(hash2(tx, ty, 3) & 1);
            } else if (t == Tile::Border) {
                name = "tiles/border_0";
            }
            if (name.isEmpty()) continue;
            QPixmap px = A.get(name);
            p.drawPixmap(r, px, QRectF(px.rect()));
            if (t == Tile::Metal && w.map.depotTheme) {
                QPixmap cargo = A.industrial(QStringLiteral("cargo"));
                if (!cargo.isNull()) {
                    p.setOpacity(0.78);
                    p.drawPixmap(r.adjusted(3, 3, -3, -3), cargo, QRectF(cargo.rect()));
                    p.setOpacity(1);
                }
            }
            if (t == Tile::Brick) {
                p.fillRect(r, QColor(196, 99, 53, 73));
                outlineWall(p, r, QColor(229, 159, 111, 235));
            } else if (t == Tile::Metal) {
                p.fillRect(r, QColor(105, 160, 185, 58));
                outlineWall(p, r, QColor(169, 209, 224, 228));
            }
        }
    }

    (void)vis;
    (void)fog;
}

static void drawTank(QPainter &p, const Assets &A, const Tank &t, float time, FxSystem *fx)
{
    // 落地阴影，让坦克"贴"在地面上
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, 70));
    p.drawEllipse(QPointF(t.pos.x, t.pos.y + 16.f), 24.f, 9.f);
    p.setBrush(Qt::NoBrush);

    QPixmap hull = A.industrial(QString("hull_%1").arg(teamName(t.team)));
    QPixmap barrel = A.industrial(QString("turret_%1").arg(teamName(t.team)));
    const float kick = fx ? fx->strength(FxSystem::Muzzle, t.id) * 5.f : 0.f;
    if (!hull.isNull() && !barrel.isNull()) {
        p.save();
        p.translate(t.pos.x, t.pos.y);
        p.rotate(t.bodyAngle * 180.f / kPi + 90.f);
        QPixmap tracks = A.industrial(QStringLiteral("tracks"));
        if (t.moving && !tracks.isNull()) {
            p.setOpacity(.36);
            p.drawPixmap(QRectF(-19, 3 + float(int(time * 10) % 3), 38, 32), tracks, QRectF(tracks.rect()));
            p.setOpacity(1);
        }
        p.drawPixmap(QRectF(-23, -24, 46, 48), hull, QRectF(hull.rect()));
        p.restore();

        p.save();
        p.translate(t.pos.x, t.pos.y);
        p.rotate(t.turretAngle * 180.f / kPi + 90.f);
        p.setBrush(QColor(27, 38, 41));
        p.setPen(QPen(teamColor(t.team).darker(145), 2));
        p.drawEllipse(QPointF(0, 0), 9.f, 9.f);
        p.drawPixmap(QRectF(-6, -26 + kick, 12, 30), barrel, QRectF(barrel.rect()));
        p.restore();
    } else {
        QPixmap body = A.get(QString("tanks/tank_body_%1_d%2_f%3").arg(teamName(t.team))
                                 .arg(dir8(t.bodyAngle)).arg(t.moving ? int(time * 10.f) & 1 : 0));
        QPixmap turret = A.get(QString("tanks/tank_turret_%1_d%2").arg(teamName(t.team)).arg(dir8(t.turretAngle)));
        QRectF rect(t.pos.x - 36.f, t.pos.y - 36.f, 73, 73);
        p.drawPixmap(rect, body, QRectF(body.rect()));
        p.drawPixmap(rect.translated(-std::cos(t.turretAngle) * kick, -std::sin(t.turretAngle) * kick),
                     turret, QRectF(turret.rect()));
    }
    if (float impact = fx ? fx->strength(FxSystem::HitSpark, t.id) : 0.f; impact > 0.f) {
        p.setPen(QPen(QColor(255, 210, 170, int(190 * impact)), 2));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QPointF(t.pos.x, t.pos.y), 20.f + (1.f - impact) * 8.f, 20.f + (1.f - impact) * 8.f);
    }

    if (t.shieldT > 0.f) {
        QString sn = QString("fx/fx_shield_%1_%2")
                         .arg(teamName(t.team))
                         .arg(int(time * 14.f) % 8);
        QPixmap sp = A.get(sn);
        p.drawPixmap(QRectF(t.pos.x - 42, t.pos.y - 42, 84, 84), sp, QRectF(sp.rect()));
    }

    // 头顶血条
    float w0 = 40.f;
    float hpf = clampf(t.hp / cfg::kMaxHp, 0.f, 1.f);
    p.fillRect(QRectF(t.pos.x - w0 * 0.5f - 1, t.pos.y - 46, w0 + 2, 6), QColor(0, 0, 0, 190));
    p.fillRect(QRectF(t.pos.x - w0 * 0.5f, t.pos.y - 45, w0 * hpf, 4),
               kArmorColor);
    p.fillRect(QRectF(t.pos.x - w0 * .5f - 7, t.pos.y - 46, 4, 6), teamColor(t.team));
}

// ================================================================== 主绘制
void renderScene(QPainter &p, const World &w, const Assets &A, int localTank,
                 const RenderOpts &o, float time, FxSystem *fx, FogState *fog)
{
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setRenderHint(QPainter::SmoothPixmapTransform, false);
    p.fillRect(QRect(0, 0, o.width, o.height), QColor(9, 10, 12));

    Camera cam = makeCamera(w, localTank, o);
    const Tank *me = w.tank(localTank);
    const bool awaitingRespawn = me && !me->alive && w.state == World::State::Playing;
    const Tank *followed = w.tank(cam.followedTank);
    int myTeam = me ? me->team : 0;

    std::vector<uint8_t> vis;
    computeVision(w, myTeam, vis);
    if (fog) {
        fog->ensure(vis.size());
        for (size_t i = 0; i < vis.size(); ++i)
            if (vis[i] == 2) fog->seen[i] = 1;
    }

    p.save();
    p.translate(QPointF(o.width * 0.5f, o.height * 0.5f) + o.shake);
    p.scale(cam.zoom, cam.zoom);
    p.translate(-cam.center.x, -cam.center.y);

    drawTiles(p, w, A, cam, o, vis, fog);

    for (int team = 0; team < 2; ++team) {
        const QColor lane = teamColor(team);
        p.setPen(QPen(QColor(lane.red(), lane.green(), lane.blue(), 160), 2, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        for (Vec2 spawn : w.map.spawns[team])
            p.drawRoundedRect(QRectF(spawn.x - 27, spawn.y - 26, 54, 52), 5, 5);
    }
    // 玩家建造的墙
    for (const auto &wl : w.walls) {
        if (wl.dead) continue;
        QString n = QString("tiles/wall_player_%1_%2").arg(teamName(wl.team)).arg(wl.hp < 30 ? 1 : 0);
        QPixmap px = A.get(n);
        QRectF r(wl.tx * T, wl.ty * T, T, T);
        p.drawPixmap(r, px, QRectF(px.rect()));
        outlineWall(p, r, QColor(222, 201, 118, 228));
    }

    // 摄像头
    for (const auto &c : w.cameras) {
        if (c.dead || (o.showFog && c.team != myTeam && !w.canSee(myTeam, c.pos))) continue;
        QString n = c.deployT < 1.f
                        ? QString("fx/fx_camera_deploy_%1").arg(std::min(3, int(c.deployT * 4)))
                        : QString("fx/fx_camera_idle_%1").arg(int(time * 3) & 1);
        QPixmap px = A.get(n);
        p.drawPixmap(QRectF(c.pos.x - 16, c.pos.y - 16, 32, 32), px, QRectF(px.rect()));
        // 摄像头视野提示
        if (c.team == myTeam && c.deployT < 1.f) {
            const int alpha = int(76.f * (1.f - c.deployT));
            p.setPen(QPen(QColor(140, 215, 236, alpha), 1.5, Qt::DashLine));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(QPointF(c.pos.x, c.pos.y), cfg::kCameraRange, cfg::kCameraRange);
        }
    }

    const QPixmap &pickupSprite = A.healthPickup();
    for (Vec2 pos : w.healthPacks) {
        if (o.showFog && !w.canSee(myTeam, pos)) continue;
        constexpr int frameSize = 32;
        constexpr int frameCount = 4;
        if (pickupSprite.size() == QSize(frameSize * frameCount, frameSize)) {
            const int frame = (int(time * 7.f) + int((pos.x + pos.y) / T)) % frameCount;
            p.drawPixmap(QRectF(pos.x - 16, pos.y - 16, frameSize, frameSize), pickupSprite,
                         QRectF(frame * frameSize, 0, frameSize, frameSize));
        } else {
            const qreal bob = 2.f * std::sin(time * 6.f);
            const QColor green(120, 236, 113);
            p.fillRect(QRectF(pos.x - 3, pos.y - 10 + bob, 6, 20), green);
            p.fillRect(QRectF(pos.x - 10, pos.y - 3 + bob, 20, 6), green);
        }
    }

    // 炮弹
    for (const auto &s : w.shells) {
        if (o.showFog && s.team != myTeam && !w.canSee(myTeam, s.pos)) continue;
        QString n = QString("projectiles/shell_%1_0").arg(
            s.kind == ShellKind::Normal ? "normal"
                                        : (s.kind == ShellKind::Ricochet ? "ricochet" : "ap"));
        QPixmap px = A.get(n);
        p.save();
        p.translate(s.pos.x, s.pos.y);
        p.rotate(std::atan2(s.vel.y, s.vel.x) * 180.0 / 3.14159265);
        p.setPen(QPen(QColor(255, 182, 89, 142), 2.2, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(-17, 0), QPointF(-3, 0));
        p.drawPixmap(QPointF(-8, -8), px);
        p.restore();
    }

    // 坦克
    for (const auto &t : w.tanks) {
        if (!t.alive) continue;
        bool vis2 = !o.showFog || t.team == myTeam || w.canSee(myTeam, t.pos);
        if (!vis2) continue;
        drawTank(p, A, t, time, fx);
    }

    // 草丛盖住坦克
    {
        float halfW = o.width * 0.5f / cam.zoom;
        float halfH = o.height * 0.5f / cam.zoom;
        int x0 = std::max(0, int((cam.center.x - halfW) / T) - 1);
        int x1 = std::min(w.map.w - 1, int((cam.center.x + halfW) / T) + 1);
        int y0 = std::max(0, int((cam.center.y - halfH) / T) - 1);
        int y1 = std::min(w.map.h - 1, int((cam.center.y + halfH) / T) + 1);
        for (int ty = y0; ty <= y1; ++ty)
            for (int tx = x0; tx <= x1; ++tx)
                if (w.map.at(tx, ty) == Tile::Grass) {
                    QString n = QString("tiles/grass_%1")
                                    .arg(hash2(tx, ty, 11) % 6, 2, 10, QChar('0'));
                    QPixmap px = A.get(n);
                    p.drawPixmap(QRectF(tx * T, ty * T, T, T), px, QRectF(px.rect()));
                }
    }

    // 特效
    if (fx) fx->draw(p, A, w, myTeam, o.showFog);

    p.restore();

    // ---- 迷雾 ----
    if (o.showFog && fog) {
        const float offX = o.width * 0.5f - cam.center.x * cam.zoom + float(o.shake.x());
        const float offY = o.height * 0.5f - cam.center.y * cam.zoom + float(o.shake.y());
        auto toScreen = [&](Vec2 v) {
            return QPointF(v.x * cam.zoom + offX, v.y * cam.zoom + offY);
        };

        // 记忆层：见过但当前不可见 → 压暗（仍能看到地形轮廓）
        {
            p.save();
            p.translate(offX, offY);
            p.scale(cam.zoom, cam.zoom);
            float halfW = o.width * 0.5f / cam.zoom;
            float halfH = o.height * 0.5f / cam.zoom;
            int x0 = std::max(0, int((cam.center.x - halfW) / T) - 1);
            int x1 = std::min(w.map.w - 1, int((cam.center.x + halfW) / T) + 1);
            int y0 = std::max(0, int((cam.center.y - halfH) / T) - 1);
            int y1 = std::min(w.map.h - 1, int((cam.center.y + halfH) / T) + 1);
            for (int ty = y0; ty <= y1; ++ty)
                for (int tx = x0; tx <= x1; ++tx) {
                    size_t i = size_t(ty) * w.map.w + tx;
                    if (vis[i] == 2 || !fog->seen[i]) continue;
                    const Tile tile = w.map.at(tx, ty);
                    const int shade = (tile == Tile::Brick || tile == Tile::Metal) ? 126 : 170;
                    p.fillRect(QRectF(tx * T, ty * T, T, T), QColor(7, 16, 25, shade));
                }
            p.restore();
        }

        // 迷雾本体：屏幕区域减去"当前视野多边形"与"已探索格子"
        QRegion region(0, 0, o.width, o.height);

        for (const auto &t : w.tanks) {
            if (t.team != myTeam || !t.alive) continue;
            auto poly = w.visionPolygon(t.pos, cfg::kVisionRange, cfg::kVisionRays);
            QPolygon qp;
            qp.reserve(int(poly.size()));
            for (auto &v : poly) qp << toScreen(v).toPoint();
            region -= QRegion(qp);
        }
        for (const auto &c : w.cameras) {
            if (c.team != myTeam || c.dead) continue;
            auto poly = w.visionPolygon(c.pos, cfg::kCameraRange, cfg::kVisionRays / 2);
            QPolygon qp;
            for (auto &v : poly) qp << toScreen(v).toPoint();
            region -= QRegion(qp);
        }

        QRegion seenRegion;
        {
            float halfW = o.width * 0.5f / cam.zoom;
            float halfH = o.height * 0.5f / cam.zoom;
            int x0 = std::max(0, int((cam.center.x - halfW) / T) - 1);
            int x1 = std::min(w.map.w - 1, int((cam.center.x + halfW) / T) + 1);
            int y0 = std::max(0, int((cam.center.y - halfH) / T) - 1);
            int y1 = std::min(w.map.h - 1, int((cam.center.y + halfH) / T) + 1);
            for (int ty = y0; ty <= y1; ++ty)
                for (int tx = x0; tx <= x1; ++tx) {
                    size_t i = size_t(ty) * w.map.w + tx;
                    if (!fog->seen[i]) continue;
                    seenRegion += QRect(int((tx * T) * cam.zoom + offX),
                                        int((ty * T) * cam.zoom + offY),
                                        int(T * cam.zoom) + 1, int(T * cam.zoom) + 1);
                }
        }
        region -= seenRegion;

        if (qEnvironmentVariableIsSet("LT_DEBUG_FOG")) {
            std::fprintf(stderr,
                         "[fog] cam=(%.0f,%.0f) zoom=%.2f off=(%.0f,%.0f) "
                         "regionEmpty=%d rects=%d seenTiles=%d\n",
                         double(cam.center.x), double(cam.center.y), double(cam.zoom),
                         double(offX), double(offY), int(region.isEmpty()),
                         region.rectCount(), int(seenRegion.rectCount()));
            for (const auto &t : w.tanks) {
                if (t.team != myTeam || !t.alive) continue;
                auto poly = w.visionPolygon(t.pos, cfg::kVisionRange, cfg::kVisionRays);
                QPoint s = toScreen(t.pos).toPoint();
                std::fprintf(stderr, "[fog] tank %d pos=(%.0f,%.0f) screen=(%d,%d) poly=%d\n",
                             t.id, double(t.pos.x), double(t.pos.y), s.x(), s.y(),
                             int(poly.size()));
            }
        }

        p.save();
        p.setClipRegion(region);
        p.fillRect(QRect(0, 0, o.width, o.height), QColor(8, 13, 18));
        p.restore();
    }

    // ---- HUD ----
    if (!o.showHud) return;

    ensureGameFont();
    p.setRenderHint(QPainter::Antialiasing, true);

    QFont f("Microsoft YaHei");
    f.setPixelSize(16);

    if (o.damageFlash > 0.f) {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(255, 77, 60, int(157 * o.damageFlash)), 5));
        p.drawRect(QRectF(3, 3, o.width - 6, o.height - 6));
    }

    if (followed && followed->alive) {
        const QPointF center = cam.toScreen(followed->pos) + QPointF(o.width * .5, o.height * .5) + o.shake;
        const QPointF above = center - QPointF(0, 52 * cam.zoom);
        p.setPen(QPen(QColor(10, 19, 22), 2));
        p.setBrush(awaitingRespawn ? QColor(255, 216, 151) : QColor(163, 243, 212));
        p.drawPolygon(QPolygonF{above + QPointF(-6, -4), above + QPointF(6, -4),
                                above + QPointF(0, 4)});
    }
    if (me && !awaitingRespawn) {
        // 左下：血条 / 蓝条（渐变 + 圆角裁剪，避免拉伸素材变形）
        float bx = 20, bw = std::min(252.f, o.width * .258f);
        float by = o.height - 76;

        auto drawBar = [&](QRectF r, float frac, QColor c0, QColor c1) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(10, 12, 15, 215));
            p.drawRoundedRect(r, 4, 4);
            QRectF inner = r.adjusted(2, 2, -2, -2);
            QRectF fill = inner;
            fill.setWidth(inner.width() * clampf(frac, 0.f, 1.f));
            QPainterPath clip;
            clip.addRoundedRect(inner, 3, 3);
            p.save();
            p.setClipPath(clip);
            QLinearGradient g(0, inner.top(), 0, inner.bottom());
            g.setColorAt(0.0, c1.lighter(120));
            g.setColorAt(0.45, c1);
            g.setColorAt(1.0, c0);
            p.fillRect(fill, g);
            p.restore();
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor(74, 80, 88), 1.4));
            p.drawRoundedRect(r, 4, 4);
        };

        drawBar(QRectF(bx, by, bw, 18), me->hp / cfg::kMaxHp,
                QColor(35, 108, 63), kArmorColor);
        drawBar(QRectF(bx, by + 24, bw, 18), me->mana / cfg::kMaxMana,
                QColor(18, 48, 104), QColor(78, 158, 246));

        p.setFont(f);
        p.setPen(QColor(245, 248, 252));
        p.drawText(QRectF(bx + 4, by, bw - 8, 18), Qt::AlignCenter,
                   QStringLiteral("装甲  %1 / %2").arg(int(me->hp)).arg(int(cfg::kMaxHp)));
        p.drawText(QRectF(bx + 4, by + 24, bw - 8, 18), Qt::AlignCenter,
                   QStringLiteral("能量  %1 / %2").arg(int(me->mana)).arg(int(cfg::kMaxMana)));

        // 技能栏
        struct SkillIcon {
            const char *name;
            QRectF source;
        };
        // 以各张原图的白色图案为中心，统一取 80×80 像素。
        static const SkillIcon icons[] = {
            {"dash",   {4, 4.5, 80, 80}},
            {"shield", {4.5, 5, 80, 80}},
            {"camera", {4, 5, 80, 80}},
            {"wall",   {4, 8, 80, 80}},
        };
        float iw = o.width >= 960 ? 52.f : 45.f, gap = 7;
        float total = cfg::kSkillCount * iw + (cfg::kSkillCount - 1) * gap;
        float sx = (o.width - total) * 0.5f;
        float sy = o.height - iw - 26;
        for (int i = 0; i < cfg::kSkillCount; ++i) {
            float x = sx + i * (iw + gap);
            const SkillIcon &icon = icons[i];
            const QString name = QString::fromLatin1(icon.name);
            const QRectF target(x, sy, iw, iw);
            const auto &skill = cfg::skill(i);
            const bool ready = me->canCast(i);
            const bool empty = me->charges[i] == 0;
            const bool lacksEnergy = me->alive && me->mana < skill.cost;
            QPixmap custom = A.skillIcon(name);
            p.save();
            p.setOpacity(lacksEnergy ? .53 : .78);
            if (QRectF(custom.rect()).contains(icon.source)) {
                p.setRenderHint(QPainter::SmoothPixmapTransform, true);
                p.drawPixmap(target, custom, icon.source);
            } else {
                QPixmap fallback = A.get(QStringLiteral("ui/icon_") + name);
                p.drawPixmap(target, fallback, QRectF(fallback.rect()));
            }
            p.restore();
            p.fillRect(target, lacksEnergy ? QColor(31, 36, 40, 146) : QColor(23, 29, 35, 45));

            const float cd = me->cooldown[i];
            const float frac = clampf(cd / skill.cooldown, 0.f, 1.f);
            if (empty) {
                p.fillRect(QRectF(x + 1, sy + 1, iw - 2, (iw - 2) * frac),
                           QColor(0, 0, 0, 175));
            } else if (ready) {
                p.setPen(QPen(QColor(143, 223, 196, 220), 2));
                p.setBrush(Qt::NoBrush);
                p.drawRoundedRect(QRectF(x, sy, iw, iw), 8, 8);
            }

            if (cd > 0.f && !empty) {
                p.fillRect(QRectF(x + 3, sy + iw - 3, (iw - 6) * (1.f - frac), 2),
                           QColor(143, 223, 196));
            }
            if (empty) {
                p.setPen(QColor(249, 251, 251));
                p.setFont(f);
                p.drawText(QRectF(x, sy + 8, iw, iw - 17), Qt::AlignCenter,
                           QStringLiteral("%1 秒").arg(int(std::ceil(cd))));
            }
            p.fillRect(QRectF(x, sy + iw, iw, 21), QColor(14, 24, 29, 235));
            p.setPen(QColor(207, 224, 224));
            QFont labelFont(f);
            labelFont.setPixelSize(o.width >= 960 ? 12 : 11);
            p.setFont(labelFont);
            p.drawText(QRectF(x, sy + iw, iw, 21), Qt::AlignCenter, QString::fromUtf8(skill.name));

            // 按键角标
            p.fillRect(QRectF(x + 3, sy + iw - 17, 18, 15), QColor(0, 0, 0, 160));
            p.setPen(QColor(232, 238, 244));
            p.setFont(f);
            p.drawText(QRectF(x + 3, sy + iw - 17, 18, 15), Qt::AlignCenter,
                       QString::fromLatin1(skill.key));

            if (lacksEnergy) {
                const QRectF cost(x + 2, sy + 1, 27, 14);
                p.fillRect(cost, QColor(21, 22, 25, 224));
                p.setFont(labelFont);
                p.setPen(QColor(255, 162, 148));
                p.drawText(cost, Qt::AlignCenter, QStringLiteral("需%1").arg(int(skill.cost)));
            }

            // 充能数
            if (skill.maxCharges > 1) {
                p.setFont(f);
                p.setPen(QColor(255, 226, 140));
                p.drawText(QRectF(x + iw - 18, sy + 1, 16, 16), Qt::AlignCenter,
                           QString::number(me->charges[i]));
            }
        }
    }

    QString message = o.notice;
    if (awaitingRespawn) {
        const int seconds = std::max(1, int(std::ceil(me->respawn)));
        message = followed ? QStringLiteral("观战队友 · %1 秒后复活").arg(seconds)
                           : QStringLiteral("出生点 · %1 秒后复活").arg(seconds);
    }
    if (!message.isEmpty()) {
        const float y = awaitingRespawn ? o.height - 56.f : o.height * .5f + 43.f;
        QRectF box(o.width * .5f - 134, y, 268, 38);
        p.setBrush(QColor(17, 29, 36, 242));
        p.setPen(QPen(QColor(88, 121, 126), 1));
        p.drawRoundedRect(box, 7, 7);
        p.setFont(f);
        p.setPen(QColor(236, 245, 240));
        p.drawText(box, Qt::AlignCenter, message);
    }
    if (o.showControls && me && me->alive) {
        p.setFont(f);
        QRectF help(18, 16, 270, 33);
        p.fillRect(help, QColor(12, 22, 28, 224));
        p.setPen(QColor(215, 234, 234));
        p.drawText(help, Qt::AlignCenter, QStringLiteral("WASD 移动    鼠标瞄准 / 开火"));
    }

    // 静音提示
    if (Audio::get().muted()) {
        QFont mf("Microsoft YaHei");
        mf.setPixelSize(15);
        p.setFont(mf);
        QRectF box(o.width - 132, o.height - 42, 110, 26);
        p.fillRect(box, QColor(90, 24, 24, 200));
        p.setPen(QColor(255, 200, 190));
        p.drawText(box, Qt::AlignCenter, QStringLiteral("已静音 (M)"));
    }

    // 顶部：计时与比分
    {
        p.setFont(f);
        int left = int(std::ceil(std::max(0.f, w.matchTime)));
        QString timestr = QString("%1:%2").arg(left / 60).arg(left % 60, 2, 10, QChar('0'));
        QRectF box(o.width * 0.5f - 111, 14, 222, 42);
        p.setBrush(QColor(12, 22, 28, 232));
        p.setPen(QPen(QColor(65, 89, 96), 1));
        p.drawRoundedRect(box, 8, 8);
        p.setPen(QColor(232, 236, 240));
        p.drawText(box, Qt::AlignCenter, timestr);
        p.setPen(teamColor(0));
        p.drawText(QRectF(box.left() + 8, 14, 68, 42), Qt::AlignCenter, QStringLiteral("蓝  %1").arg(w.score[0]));
        p.setPen(teamColor(1));
        p.drawText(QRectF(box.right() - 76, 14, 68, 42), Qt::AlignCenter, QStringLiteral("%1  红").arg(w.score[1]));
    }

    // 小地图
    {
        float mw = std::min(208.f, o.width * .23f), mh = mw * .61f;
        float mx = o.width - mw - 18, my = 16;
        p.setPen(QPen(QColor(65, 89, 96), 1));
        p.setBrush(QColor(12, 22, 28, 235));
        p.drawRoundedRect(QRectF(mx - 4, my - 4, mw + 8, mh + 8), 6, 6);
        float sc = std::min(mw / w.map.worldW(), mh / w.map.worldH());
        float ox = mx + (mw - w.map.worldW() * sc) * 0.5f;
        float oy = my + (mh - w.map.worldH() * sc) * 0.5f;

        for (int ty = 0; ty < w.map.h; ++ty)
            for (int tx = 0; tx < w.map.w; ++tx) {
                size_t i = size_t(ty) * w.map.w + tx;
                if (o.showFog && (!fog || !fog->seen[i])) continue;
                Tile t = w.map.at(tx, ty);
                QColor tile = t == Tile::Floor ? QColor(63, 81, 84) : colFor(t).lighter(142);
                if (o.showFog && vis[i] != 2) tile = tile.darker(172);
                p.fillRect(QRectF(ox + tx * T * sc, oy + ty * T * sc, T * sc + .25f, T * sc + .25f), tile);
            }
        for (const auto &t : w.tanks) {
            if (!t.alive) continue;
            if (o.showFog && t.team != myTeam && !w.canSee(myTeam, t.pos)) continue;
            const bool tracked = t.id == cam.followedTank;
            float size = tracked ? 7.f : 4.f;
            p.fillRect(QRectF(ox + t.pos.x * sc - size / 2, oy + t.pos.y * sc - size / 2, size, size),
                       tracked ? (awaitingRespawn ? QColor(255, 216, 151) : QColor(204, 255, 230))
                               : teamColor(t.team));
        }
        for (const auto &c : w.cameras) {
            if (c.dead || c.team != myTeam) continue;
            p.fillRect(QRectF(ox + c.pos.x * sc - 1, oy + c.pos.y * sc - 1, 3, 3),
                       QColor(120, 220, 255));
        }
        for (Vec2 pos : w.healthPacks) {
            if (o.showFog && !w.canSee(myTeam, pos)) continue;
            const float x = ox + pos.x * sc;
            const float y = oy + pos.y * sc;
            const QColor green(153, 240, 135);
            p.fillRect(QRectF(x - 1, y - 3, 2, 6), green);
            p.fillRect(QRectF(x - 3, y - 1, 6, 2), green);
        }
    }
}

// ================================================================== GameView
GameView::GameView(QWidget *parent) : QWidget(parent)
{
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setCursor(Qt::CrossCursor);
    opts_.width = width() > 0 ? width() : 1280;
    opts_.height = height() > 0 ? height() : 720;
}

void GameView::frameTick(float dt)
{
    time_ += dt;
    shakeT_ = std::max(0.f, shakeT_ - dt);
    damageT_ = std::max(0.f, damageT_ - dt);
    noticeT_ = std::max(0.f, noticeT_ - dt);
    if (noticeT_ == 0.f) opts_.notice.clear();
    fx_.update(dt);
    feedEvents();
    opts_.showControls = time_ < 6.f && width() >= 840;
    opts_.damageFlash = damageT_ / .28f;
    float shake = cameraKick_ ? std::min(4.5f, shakeT_ * 24.f) : 0.f;
    opts_.shake = QPointF(std::sin(time_ * 91.f) * shake, std::cos(time_ * 117.f) * shake * .6f);
}

void GameView::resetPresentation()
{
    fx_.clear();
    fog_.clear();
    keys_.clear();
    pendingSkill_ = -1;
    mouseDown_ = false;
    time_ = shakeT_ = damageT_ = noticeT_ = 0.f;
    opts_.notice.clear();
}

void GameView::reportSkill(int skill)
{
    const Tank *me = world_ ? world_->tank(local_) : nullptr;
    if (!me || !me->alive || me->canCast(skill)) return;
    const auto &def = cfg::skill(skill);
    if (me->charges[skill] == 0)
        opts_.notice = QStringLiteral("%1冷却中 · %2 秒")
                           .arg(QString::fromUtf8(def.name)).arg(int(std::ceil(me->cooldown[skill])));
    else
        opts_.notice = QStringLiteral("能量不足，需要 %1").arg(int(def.cost));
    noticeT_ = 1.4f;
    Audio::get().play("low_mana", 0.35f);
}

void GameView::feedEvents()
{
    if (!world_ || world_->events().empty()) return;

    const Vec2 ear = makeCamera(*world_, local_, opts_).anchor;

    auto sfx = [&](const char *name, const GameEvent &e, float vol) {
        Audio::get().playAt(QString::fromLatin1(name), e.pos, ear, vol);
    };
    auto sfxGlobal = [&](const char *name, float vol) {
        Audio::get().play(QString::fromLatin1(name), vol);
    };

    for (const auto &e : world_->events()) {
        switch (e.type) {
        case EventType::Fire:
            fx_.spawn(FxSystem::Muzzle, e.pos, e.team, 0.14f, e.param);
            fx_.spawn(FxSystem::Smoke, e.pos, e.team, 0.32f);
            if (e.param == local_) {
                shakeT_ = std::max(shakeT_, .095f);
                sfxGlobal("fire", 0.77f);
            } else {
                sfx("fire", e, 0.57f);
            }
            break;
        case EventType::Hit:
            fx_.spawn(FxSystem::HitSpark, e.pos, e.team, 0.24f, e.param);
            if (e.param == local_) {
                damageT_ = .28f;
                shakeT_ = std::max(shakeT_, .17f);
                sfxGlobal("hit", 0.81f);
            } else {
                sfx("hit", e, 0.65f);
            }
            break;
        case EventType::BrickHit:
            fx_.spawn(FxSystem::BrickDust, e.pos, e.team, 0.25f);
            sfx("brick_hit", e, 0.58f);
            break;
        case EventType::Explode:
            fx_.spawn(FxSystem::ExplodeSmall, e.pos, e.team, e.param == 1 ? 0.23f : 0.28f);
            if (e.param != 1) sfx("explode_small", e, 0.38f);
            break;
        case EventType::TankDied:
            fx_.spawn(FxSystem::ExplodeBig, e.pos, e.team, 0.75f);
            if (e.param == local_) sfxGlobal("explode_big", 0.84f);
            else sfx("explode_big", e, 0.84f);
            break;
        case EventType::WallPlaced:
            fx_.spawn(FxSystem::WallRise, e.pos, e.team, 0.22f);
            sfx("wall_place", e, 0.7f);
            break;
        case EventType::WallBreak:
            fx_.spawn(FxSystem::WallBreak, e.pos, e.team, 0.30f);
            sfx("wall_break", e, 0.75f);
            break;
        case EventType::CameraPlaced:
            sfx("camera_place", e, 0.55f);
            break;
        case EventType::CameraKilled:
            fx_.spawn(FxSystem::Impact, e.pos, e.team, 0.25f);
            sfx("camera_kill", e, 0.6f);
            break;
        case EventType::Dash:
            fx_.spawn(FxSystem::Dash, e.pos, e.team, 0.22f);
            sfx("dash", e, 0.6f);
            break;
        case EventType::ShieldOn:
            sfx("shield_on", e, 0.6f);
            break;
        case EventType::ShieldBlock:
            fx_.spawn(FxSystem::Shield, e.pos, e.team, 0.30f);
            sfx("shield_block", e, 0.8f);
            break;
        case EventType::Ricochet:
            fx_.spawn(FxSystem::HitSpark, e.pos, e.team, 0.17f);
            sfx("ricochet", e, 0.55f);
            break;
        case EventType::Respawn:
            fx_.spawn(FxSystem::Spawn, e.pos, e.team, 0.5f);
            sfx("respawn", e, 0.55f);
            break;
        case EventType::HealthPackPicked:
            if (e.param == local_) {
                opts_.notice = QStringLiteral("拾取血包 · 装甲已恢复");
                noticeT_ = 1.15f;
                sfxGlobal("skill_ready", 0.55f);
            }
            break;
        case EventType::Radar:
            fx_.spawn(FxSystem::Radar, e.pos, e.team, cfg::kRadarDur);
            sfxGlobal("radar", 0.5f);   // 全图提示音，不做衰减
            break;
        case EventType::Kill:
            sfxGlobal("skill_ready", 0.22f);
            break;
        default:
            break;
        }
    }
}

void GameView::paintEvent(QPaintEvent *)
{
    ensureGameFont();
    opts_.width = width();
    opts_.height = height();
    QPainter p(this);
    if (!world_ || !assets_) {
        p.fillRect(rect(), QColor(20, 22, 26));
        return;
    }
    renderScene(p, *world_, *assets_, local_, opts_, time_, &fx_, &fog_);

    // 素材缺失时给出醒目的错误提示，避免"一片洋红但不知道为什么"
    if (!assetError_.isEmpty()) {
        p.setRenderHint(QPainter::Antialiasing, true);
        QRect box(24, 24, width() - 48, 0);
        QFont f("Microsoft YaHei");
        f.setPixelSize(15);
        p.setFont(f);
        QRect need = p.boundingRect(box, Qt::AlignLeft | Qt::TextWordWrap, assetError_);
        box.setHeight(need.height() + 24);
        p.fillRect(box, QColor(120, 24, 24, 235));
        p.setPen(QPen(QColor(255, 120, 100), 2));
        p.drawRect(box);
        p.setPen(QColor(255, 232, 228));
        p.drawText(box.adjusted(12, 12, -12, -12), Qt::AlignLeft | Qt::TextWordWrap, assetError_);
    }
}

Input GameView::currentInput() const
{
    Input in;
    if (!world_) return in;
    const Tank *me = world_->tank(local_);
    if (!me || !me->alive) return in;

    float mx = 0.f, my = 0.f;
    if (keys_.contains(Qt::Key_A) || keys_.contains(Qt::Key_Left)) mx -= 1.f;
    if (keys_.contains(Qt::Key_D) || keys_.contains(Qt::Key_Right)) mx += 1.f;
    if (keys_.contains(Qt::Key_W) || keys_.contains(Qt::Key_Up)) my -= 1.f;
    if (keys_.contains(Qt::Key_S) || keys_.contains(Qt::Key_Down)) my += 1.f;
    in.moveX = mx;
    in.moveY = my;

    RenderOpts o = opts_;
    o.width = width();
    o.height = height();
    Camera cam = makeCamera(*world_, local_, o);
    float wx = (mouse_.x() - o.width * 0.5f) / cam.zoom + cam.center.x;
    float wy = (mouse_.y() - o.height * 0.5f) / cam.zoom + cam.center.y;
    in.aim = std::atan2(wy - me->pos.y, wx - me->pos.x);

    in.fire = mouseDown_ || keys_.contains(Qt::Key_Space);
    return in;
}

bool GameView::anyKeyDown() const { return !keys_.isEmpty(); }

void GameView::keyPressEvent(QKeyEvent *e)
{
    keys_.insert(e->key());
    if (!e->isAutoRepeat()) switch (e->key()) {
    case Qt::Key_Q: pendingSkill_ = cfg::SK_Dash; break;
    case Qt::Key_E: pendingSkill_ = cfg::SK_Shield; break;
    case Qt::Key_R: pendingSkill_ = cfg::SK_Camera; break;
    case Qt::Key_F: pendingSkill_ = cfg::SK_Wall; break;
    default: break;
    }
    if (e->key() == Qt::Key_Escape) e->ignore();
    QWidget::keyPressEvent(e);
}

void GameView::keyReleaseEvent(QKeyEvent *e)
{
    keys_.remove(e->key());
    QWidget::keyReleaseEvent(e);
}

void GameView::mouseMoveEvent(QMouseEvent *e) { mouse_ = e->position(); }

void GameView::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton) mouseDown_ = true;
    mouse_ = e->position();
}

void GameView::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton) mouseDown_ = false;
}

void GameView::focusOutEvent(QFocusEvent *e)
{
    keys_.clear();
    mouseDown_ = false;
    pendingSkill_ = -1;
    QWidget::focusOutEvent(e);
}

} // namespace lt

