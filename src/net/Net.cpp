#include "Net.h"

#include <QHostAddress>
#include <QNetworkInterface>
#include <QTimer>

#include <algorithm>
#include <cstdio>
#include <utility>

namespace lt {

// ------------------------------------------------------------------ 分帧
QByteArray packFrame(Msg m, const QByteArray &payload)
{
    QByteArray out;
    QDataStream ds(&out, QIODevice::WriteOnly);
    ds.setByteOrder(QDataStream::LittleEndian);
    ds << quint32(2 + payload.size());
    ds << quint16(m);
    out.append(payload);
    return out;
}

bool takeFrame(QByteArray &buf, Msg &outMsg, QByteArray &outPayload)
{
    if (buf.size() < 6) return false;
    QDataStream ds(buf);
    ds.setByteOrder(QDataStream::LittleEndian);
    quint32 len = 0;
    quint16 type = 0;
    ds >> len >> type;
    if (len < 2 || len > 1 << 20) { buf.clear(); return false; }
    if (buf.size() < int(len) + 4) return false;
    outPayload = buf.mid(6, int(len) - 2);
    outMsg = Msg(type);
    buf.remove(0, int(len) + 4);
    return true;
}

// ------------------------------------------------------------------ 快照
void writeSnapshot(QDataStream &ds, const World &w, int tick)
{
    ds << quint32(tick);
    ds << quint8(w.state == World::State::Playing ? 0
                                                   : (w.state == World::State::Ended ? 2 : 1));
    ds << quint16(quint16(std::max(0.f, w.matchTime)));
    ds << quint8(w.score[0]) << quint8(w.score[1]);
    ds << qint8(w.winner);

    ds << quint8(w.tanks.size());
    for (const auto &t : w.tanks) {
        ds << qint8(t.id) << qint8(t.team);
        ds << float(t.pos.x) << float(t.pos.y);
        ds << float(t.bodyAngle) << float(t.turretAngle);
        ds << float(t.hp) << float(t.mana);
        ds << quint8(t.alive ? 1 : 0) << quint8(t.connected ? 1 : 0)
           << quint8(t.isBot ? 1 : 0) << quint8(t.botLevel);
        ds << float(t.respawn) << float(t.shieldT);
        for (int i = 0; i < cfg::kSkillCount; ++i) {
            ds << float(t.cooldown[i]) << quint8(t.charges[i]);
        }
        ds << quint8(t.kills) << quint8(t.deaths);
    }

    ds << quint8(w.shells.size());
    for (const auto &s : w.shells) {
        ds << float(s.pos.x) << float(s.pos.y) << float(s.vel.x) << float(s.vel.y);
        ds << quint8(s.kind) << qint8(s.team);
    }

    ds << quint8(w.walls.size());
    for (const auto &wl : w.walls) {
        ds << qint8(wl.tx) << qint8(wl.ty) << qint8(wl.team) << float(wl.hp);
    }

    ds << quint8(w.cameras.size());
    for (const auto &c : w.cameras) {
        ds << float(c.pos.x) << float(c.pos.y) << qint8(c.team) << float(c.hp)
           << float(c.deployT);
    }

    // 事件（供客户端播特效）
    quint8 n = quint8(std::min<size_t>(w.events().size(), 48));
    ds << n;
    for (size_t i = 0; i < n; ++i) {
        const auto &e = w.events()[i];
        ds << quint8(e.type) << float(e.pos.x) << float(e.pos.y) << qint8(e.team)
           << qint8(e.param);
    }
    // 尾部扩展，旧客户端仍能读取原有字段。
    ds << QByteArray(reinterpret_cast<const char *>(w.brickHp.data()), qsizetype(w.brickHp.size()));
    ds << quint8(w.healthPacks.size());
    for (Vec2 pos : w.healthPacks) ds << pos.x << pos.y;
}

bool readSnapshot(QDataStream &ds, World &w, int &tick)
{
    quint32 tk = 0;
    ds >> tk;
    tick = int(tk);
    quint8 st = 0, s0 = 0, s1 = 0;
    quint16 mt = 0;
    qint8 win = -1;
    ds >> st >> mt >> s0 >> s1 >> win;
    w.matchTime = float(mt);
    w.score[0] = s0;
    w.score[1] = s1;
    w.winner = win;
    w.state = st == 0 ? World::State::Playing
                      : (st == 2 ? World::State::Ended : World::State::Lobby);

    quint8 nt = 0;
    ds >> nt;
    w.tanks.resize(nt);
    for (int i = 0; i < nt; ++i) {
        Tank &t = w.tanks[size_t(i)];
        qint8 id = 0, team = 0;
        ds >> id >> team;
        t.id = id;
        t.team = team;
        float x, y, ba, ta, hp, mp;
        ds >> x >> y >> ba >> ta >> hp >> mp;
        t.pos = Vec2{x, y};
        t.bodyAngle = ba;
        t.turretAngle = ta;
        t.hp = hp;
        t.mana = mp;
        quint8 alive, conn, bot, lvl;
        ds >> alive >> conn >> bot >> lvl;
        t.alive = alive != 0;
        t.connected = conn != 0;
        t.isBot = bot != 0;
        t.botLevel = lvl;
        float resp, sh;
        ds >> resp >> sh;
        t.respawn = resp;
        t.shieldT = sh;
        for (int k = 0; k < cfg::kSkillCount; ++k) {
            float cd; quint8 ch;
            ds >> cd >> ch;
            t.cooldown[k] = cd;
            t.charges[k] = ch;
        }
        quint8 kk, dd;
        ds >> kk >> dd;
        t.kills = kk;
        t.deaths = dd;
    }

    quint8 ns = 0;
    ds >> ns;
    w.shells.resize(ns);
    for (int i = 0; i < ns; ++i) {
        Shell &s = w.shells[size_t(i)];
        float px, py, vx, vy;
        quint8 kind; qint8 team;
        ds >> px >> py >> vx >> vy >> kind >> team;
        s.pos = Vec2{px, py};
        s.vel = Vec2{vx, vy};
        s.kind = ShellKind(kind);
        s.team = team;
    }

    quint8 nw = 0;
    ds >> nw;
    w.walls.resize(nw);
    for (int i = 0; i < nw; ++i) {
        PlayerWall &wl = w.walls[size_t(i)];
        qint8 tx, ty, team;
        float hp;
        ds >> tx >> ty >> team >> hp;
        wl.tx = tx;
        wl.ty = ty;
        wl.team = team;
        wl.hp = hp;
        wl.dead = false;
    }
    w.syncWallGrid();

    quint8 nc = 0;
    ds >> nc;
    w.cameras.resize(nc);
    for (int i = 0; i < nc; ++i) {
        CameraDevice &c = w.cameras[size_t(i)];
        float x, y, hp, dep;
        qint8 team;
        ds >> x >> y >> team >> hp >> dep;
        c.pos = Vec2{x, y};
        c.team = team;
        c.hp = hp;
        c.deployT = dep;
    }

    quint8 ne = 0;
    ds >> ne;
    for (int i = 0; i < ne; ++i) {
        quint8 ty; float x, y; qint8 team, par;
        ds >> ty >> x >> y >> team >> par;
        GameEvent e;
        e.type = EventType(ty);
        e.pos = Vec2{x, y};
        e.team = team;
        e.param = par;
        w.events().push_back(e);
    }
    if (ds.status() == QDataStream::Ok && !ds.atEnd()) {
        QByteArray brickHp;
        ds >> brickHp;
        if (brickHp.size() != qsizetype(w.map.tiles.size())) return false;
        for (qsizetype i = 0; i < brickHp.size(); ++i) {
            if (w.map.tiles[size_t(i)] != Tile::Brick) continue;
            w.brickHp[size_t(i)] = uint8_t(brickHp[i]);
            if (brickHp[i] == 0) w.map.tiles[size_t(i)] = Tile::Floor;
        }
    }
    if (ds.status() != QDataStream::Ok) return false;
    std::vector<Vec2> healthPacks;
    if (!ds.atEnd()) {
        quint8 count = 0;
        ds >> count;
        if (count > cfg::kMaxHealthPacks) return false;
        for (int i = 0; i < count; ++i) {
            Vec2 pos;
            ds >> pos.x >> pos.y;
            if (ds.status() != QDataStream::Ok ||
                !(pos.x >= 0.f && pos.x < w.map.worldW() && pos.y >= 0.f && pos.y < w.map.worldH())) {
                return false;
            }
            healthPacks.push_back(pos);
        }
    }
    if (ds.status() != QDataStream::Ok) return false;
    w.healthPacks = std::move(healthPacks);
    return true;
}

// ------------------------------------------------------------------ 房主
bool HostServer::start(quint16 port, World *w, int localTank)
{
    world_ = w;
    localTank_ = localTank;
    players.clear();

    if (!server_.listen(QHostAddress::Any, port)) {
        if (onLog) onLog(QStringLiteral("端口 %1 被占用，改用随机端口").arg(port));
        if (!server_.listen(QHostAddress::Any, 0)) return false;
    }
    port_ = server_.serverPort();

    QObject::connect(&server_, &QTcpServer::newConnection, &server_, [this]() {
        while (server_.hasPendingConnections()) {
            QTcpSocket *s = server_.nextPendingConnection();
            s->setSocketOption(QAbstractSocket::LowDelayOption, 1);
            Peer *p = new Peer();
            p->sock = s;
            clients_.insert(s, p);
            order_.push_back(p);
            QObject::connect(s, &QTcpSocket::readyRead, s, [this, p]() { handlePeer(*p); });
            QObject::connect(s, &QTcpSocket::disconnected, s, [this, p]() {
                if (onLog) onLog(QStringLiteral("玩家 %1 断开").arg(p->name));
                clients_.remove(p->sock);
                for (size_t i = 0; i < order_.size(); ++i)
                    if (order_[i] == p) { order_.erase(order_.begin() + long(i)); break; }
                // 掉线后由 Bot 接管
                if (world_ && p->tankId >= 0) {
                    if (Tank *t = world_->tank(p->tankId)) {
                        t->isBot = true;
                        t->connected = false;
                        t->name += "(托管)";
                    }
                    players.erase(std::remove_if(players.begin(), players.end(), [p](const NetPlayer &player) {
                        return player.tankId == p->tankId;
                    }), players.end());
                }
                p->sock->deleteLater();
                delete p;
                broadcastLobby();
                if (onLobbyChanged) onLobbyChanged();
            });
        }
    });

    return true;
}

void HostServer::stop()
{
    for (auto *p : order_) {
        if (p->sock) {
            QObject::disconnect(p->sock, nullptr, nullptr, nullptr);
            p->sock->abort();
            p->sock->setParent(nullptr);
            delete p->sock;
            p->sock = nullptr;
        }
        delete p;
    }
    order_.clear();
    clients_.clear();
    server_.close();
}

HostServer::~HostServer() { stop(); }

void HostServer::send(Peer &p, Msg m, const QByteArray &payload)
{
    if (p.sock) p.sock->write(packFrame(m, payload));
}

void HostServer::handlePeer(Peer &p)
{
    p.in.append(p.sock->readAll());
    Msg m;
    QByteArray payload;
    while (takeFrame(p.in, m, payload)) handleMessage(p, m, payload);
}

void HostServer::handleMessage(Peer &p, Msg m, const QByteArray &payload)
{
    QDataStream ds(payload);
    ds.setByteOrder(QDataStream::LittleEndian);

    switch (m) {
    case Msg::Hello: {
        if (!world_ || p.tankId >= 0) return;
        ds >> p.name;
        if (ds.status() != QDataStream::Ok) return;
        p.name = p.name.trimmed().left(24);
        if (p.name.isEmpty()) p.name = QStringLiteral("队员");

        int humans[2] = {};
        int bots[2] = {-1, -1};
        for (const auto &t : world_->tanks) {
            if (t.isBot) bots[t.team] = t.id;
            else ++humans[t.team];
        }
        int reserved = -1;
        for (const auto &tank : world_->tanks)
            if (tank.isBot && !tank.connected && tank.name == p.name.toStdString() + "(托管)")
                reserved = tank.id;
        int team = reserved >= 0 ? world_->tanks[size_t(reserved)].team
                                 : (humans[0] <= humans[1] ? 0 : 1);
        if (humans[team] >= cfg::kMaxPlayers / 2 || world_->state == World::State::Ended) {
            QByteArray reason;
            QDataStream reply(&reason, QIODevice::WriteOnly);
            reply << (world_->state == World::State::Ended
                          ? QStringLiteral("这局已经结束，请等待房主重新开房。")
                          : QStringLiteral("房间已满（每队最多两名玩家）。"));
            send(p, Msg::Rejected, reason);
            p.sock->disconnectFromHost();
            return;
        }
        int count = int(std::count_if(world_->tanks.begin(), world_->tanks.end(),
                                      [team](const Tank &t) { return t.team == team; }));
        if (reserved >= 0) p.tankId = reserved;
        else if (count >= cfg::kMaxPlayers / 2 && bots[team] >= 0) p.tankId = bots[team];
        else p.tankId = world_->addTank(team, p.name.toStdString());
        Tank &tank = world_->tanks[size_t(p.tankId)];
        tank.connected = true;
        tank.isBot = false;
        tank.name = p.name.toStdString();

        NetPlayer np;
        np.name = p.name;
        np.tankId = p.tankId;
        np.team = team;
        players.push_back(np);

        QByteArray out;
        QDataStream o(&out, QIODevice::WriteOnly);
        o.setByteOrder(QDataStream::LittleEndian);
        o << qint8(p.tankId) << qint8(team)
          << QString::fromStdString(world_->map.toText()) << world_->map.depotTheme;
        send(p, Msg::Welcome, out);
        broadcastLobby();
        if (onLobbyChanged) onLobbyChanged();
        if (onLog) onLog(QStringLiteral("%1 加入（%2 队）").arg(p.name,
                                                             team == 0 ? "蓝" : "红"));
        break;
    }
    case Msg::InputCmd: {
        quint32 seq; float mx, my, aim; quint8 fire; qint8 sk;
        ds >> seq >> mx >> my >> aim >> fire >> sk;
        if (ds.status() != QDataStream::Ok || p.tankId < 0 ||
            world_->state != World::State::Playing) return;
        p.lastInput.seq = seq;
        p.lastInput.moveX = mx;
        p.lastInput.moveY = my;
        p.lastInput.aim = aim;
        p.lastInput.fire = fire != 0;
        if (sk >= 0 && sk < cfg::kSkillCount && p.skillCommands.size() < cfg::kSkillCount)
            p.skillCommands.push_back(sk);
        break;
    }
    case Msg::Ready:
        p.ready = true;
        for (auto &pl : players)
            if (pl.tankId == p.tankId) pl.ready = true;
        broadcastLobby();
        break;
    default:
        break;
    }
}

void HostServer::applyPendingInputs()
{
    if (!world_) return;
    for (auto *p : order_) {
        if (p->tankId >= 0) {
            Input in = p->lastInput;
            if (!p->skillCommands.empty()) {
                in.skill = p->skillCommands.front();
                p->skillCommands.pop_front();
            }
            world_->setInput(p->tankId, in);
        }
    }
}

void HostServer::broadcastSnapshot(int tick)
{
    if (!world_ || order_.empty()) return;
    QByteArray payload;
    QDataStream ds(&payload, QIODevice::WriteOnly);
    ds.setByteOrder(QDataStream::LittleEndian);
    ds.setFloatingPointPrecision(QDataStream::SinglePrecision);
    writeSnapshot(ds, *world_, tick);
    QByteArray frame = packFrame(Msg::Snapshot, payload);
    for (auto *p : order_)
        if (p->sock && p->sock->state() == QAbstractSocket::ConnectedState)
            p->sock->write(frame);
}

void HostServer::broadcastLobby()
{
    QByteArray payload;
    QDataStream ds(&payload, QIODevice::WriteOnly);
    ds.setByteOrder(QDataStream::LittleEndian);
    ds << quint8(players.size());
    for (const auto &p : players) ds << p.name << qint8(p.tankId) << qint8(p.team);
    QByteArray frame = packFrame(Msg::Lobby, payload);
    for (auto *p : order_)
        if (p->sock) p->sock->write(frame);
}

void HostServer::setBots(int perTeam, int level)
{
    if (!world_) return;
    // 移除多余 bot
    for (int team = 0; team < 2; ++team) {
        int count = 0;
        for (const auto &t : world_->tanks)
            if (t.team == team && t.isBot) count++;
        for (int i = int(world_->tanks.size()) - 1; i >= 0; --i) {
            auto &t = world_->tanks[size_t(i)];
            if (t.team == team && t.isBot && count > perTeam) {
                world_->removeTank(t.id);
                count--;
            }
        }
        for (int i = count; i < perTeam; ++i) {
            int id = world_->addTank(team, "BOT");
            world_->tanks[size_t(id)].isBot = true;
            world_->tanks[size_t(id)].botLevel = level;
        }
    }
}

// ------------------------------------------------------------------ 客户端
bool GameClient::connectTo(const QString &host, quint16 port, const QString &name, bool wait)
{
    disconnect();
    buf_.clear();
    targetPos_.clear();
    myTank = -1;
    name_ = name;
    sock_ = new QTcpSocket();
    QObject::connect(sock_, &QTcpSocket::readyRead, sock_, [this]() {
        buf_.append(sock_->readAll());
        Msg m;
        QByteArray payload;
        while (takeFrame(buf_, m, payload)) handleMessage(m, payload);
    });
    QObject::connect(sock_, &QTcpSocket::errorOccurred, sock_, [this](QAbstractSocket::SocketError) {
        if (onLog) onLog(QStringLiteral("连接失败：%1").arg(sock_->errorString()));
    });
    QObject::connect(sock_, &QTcpSocket::connected, sock_, [this]() {
        sock_->setSocketOption(QAbstractSocket::LowDelayOption, 1);
        QByteArray out;
        QDataStream ds(&out, QIODevice::WriteOnly);
        ds.setByteOrder(QDataStream::LittleEndian);
        ds << name_;
        send(Msg::Hello, out);
    });
    sock_->connectToHost(host, port);
    if (wait && !isConnected() && !sock_->waitForConnected(3000)) {
        if (onLog) onLog(QStringLiteral("无法连接到 %1:%2").arg(host).arg(port));
        return false;
    }
    return true;
}

void GameClient::disconnect()
{
    if (sock_) {
        QObject::disconnect(sock_, nullptr, nullptr, nullptr);
        sock_->abort();
        sock_->setParent(nullptr);
        delete sock_;
        sock_ = nullptr;
    }
}

GameClient::~GameClient() { disconnect(); }

void GameClient::send(Msg m, const QByteArray &payload)
{
    if (sock_ && sock_->state() == QAbstractSocket::ConnectedState)
        sock_->write(packFrame(m, payload));
}

void GameClient::sendInput(const Input &in)
{
    QByteArray out;
    QDataStream ds(&out, QIODevice::WriteOnly);
    ds.setByteOrder(QDataStream::LittleEndian);
    ds << quint32(in.seq) << float(in.moveX) << float(in.moveY) << float(in.aim)
       << quint8(in.fire ? 1 : 0) << qint8(in.skill);
    send(Msg::InputCmd, out);
}

void GameClient::pump()
{
    if (sock_) sock_->flush();
}

void GameClient::smooth(float dt)
{
    // 位置仍由房主决定。本机坦克更快贴近最新快照。
    const float otherBlend = 1.f - std::exp(-24.f * dt);
    const float localBlend = 1.f - std::exp(-40.f * dt);
    for (size_t i = 0; i < world.tanks.size() && i < targetPos_.size(); ++i) {
        auto &t = world.tanks[i];
        Vec2 d = targetPos_[i] - t.pos;
        t.pos += d * (t.id == myTank ? localBlend : otherBlend);
    }
}

void GameClient::handleMessage(Msg m, const QByteArray &payload)
{
    switch (m) {
    case Msg::Welcome: {
        QDataStream ds(payload);
        ds.setByteOrder(QDataStream::LittleEndian);
        qint8 id, team;
        QString mapText;
        ds >> id >> team >> mapText;
        MapData md;
        if (ds.status() != QDataStream::Ok || !md.loadText(mapText.toStdString())) return;
        if (!ds.atEnd()) ds >> md.depotTheme;
        myTank = id;
        myTeam = team;
        world.reset(md);
        if (onStarted) onStarted();
        break;
    }
    case Msg::Rejected: {
        QDataStream ds(payload);
        QString reason;
        ds >> reason;
        if (onLog && !reason.isEmpty()) onLog(reason);
        break;
    }
    case Msg::Lobby: {
        QDataStream ds(payload);
        ds.setByteOrder(QDataStream::LittleEndian);
        quint8 n = 0;
        ds >> n;
        players.clear();
        for (int i = 0; i < n; ++i) {
            NetPlayer p;
            qint8 id, team;
            ds >> p.name >> id >> team;
            p.tankId = id;
            p.team = team;
            players.push_back(p);
        }
        if (onLobbyChanged) onLobbyChanged();
        break;
    }
    case Msg::Snapshot: {
        QDataStream ds(payload);
        ds.setByteOrder(QDataStream::LittleEndian);
        ds.setFloatingPointPrecision(QDataStream::SinglePrecision);
        std::vector<Tank> previous = world.tanks;
        if (!readSnapshot(ds, world, serverTick)) return;
        const size_t previousTargets = targetPos_.size();
        targetPos_.resize(world.tanks.size());
        for (size_t i = 0; i < world.tanks.size(); ++i) {
            Tank &t = world.tanks[i];
            Vec2 where = t.pos;
            t.moving = i < previousTargets && (where - targetPos_[i]).len() > 0.5f;
            if (i < previous.size() && t.alive && previous[i].alive && (where - previous[i].pos).len() < 96.f)
                t.pos = previous[i].pos;
            targetPos_[i] = where;
        }
        if (world.state == World::State::Ended && onMatchEnd) onMatchEnd(world.winner);
        break;
    }
    default:
        break;
    }
}

// ------------------------------------------------------------------ 发现
QList<LanAddress> LanBroadcaster::localAddresses()
{
    struct Candidate {
        LanAddress address;
        int priority;
    };
    QList<Candidate> candidates;
    for (const auto &iface : QNetworkInterface::allInterfaces()) {
        const auto flags = iface.flags();
        if (!flags.testFlag(QNetworkInterface::IsUp) ||
            !flags.testFlag(QNetworkInterface::IsRunning) ||
            flags.testFlag(QNetworkInterface::IsLoopBack)) continue;

        const QString label = iface.humanReadableName();
        const QString name = (label + QLatin1Char(' ') + iface.name()).toLower();
        const bool isVirtual = iface.type() == QNetworkInterface::Virtual ||
            name.contains("virtual") || name.contains("vethernet") || name.contains("vmware") ||
            name.contains("vpn") || name.contains("wsl") || name.contains("docker") ||
            name.contains("虚拟");
        const bool isLan = iface.type() == QNetworkInterface::Ethernet ||
                           iface.type() == QNetworkInterface::Wifi;
        for (const auto &entry : iface.addressEntries()) {
            const auto ip = entry.ip();
            if (ip.protocol() != QAbstractSocket::IPv4Protocol || ip.isLoopback()) continue;
            const int priority = (ip.isLinkLocal() ? 4 : 0) + (isVirtual ? 2 : (isLan ? 0 : 1));
            candidates.append({{ip.toString(), label}, priority});
        }
    }
    std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate &a, const Candidate &b) {
        return a.priority < b.priority;
    });
    QList<LanAddress> addresses;
    for (const auto &candidate : candidates) {
        if (std::none_of(addresses.begin(), addresses.end(), [&](const LanAddress &address) {
                return address.ip == candidate.address.ip;
            })) addresses.append(candidate.address);
    }
    if (addresses.isEmpty()) addresses.append({QStringLiteral("127.0.0.1"), QStringLiteral("仅本机")});
    return addresses;
}

bool LanBroadcaster::start(quint16 gamePort)
{
    gamePort_ = gamePort;
    timer_.start();
    return true;
}

void LanBroadcaster::stop() {}

void LanBroadcaster::tick()
{
    (void)sock_;
    (void)timer_;
}

} // namespace lt
