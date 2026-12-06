#pragma once

#include <QByteArray>
#include <QDataStream>
#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QString>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUdpSocket>
#include <deque>
#include <functional>
#include <vector>

#include "core/Types.h"
#include "core/World.h"

namespace lt {

// ------------------------------------------------------------------ 协议
enum class Msg : quint16 {
    Hello = 1,
    Welcome = 2,
    Lobby = 3,
    StartMatch = 4,
    InputCmd = 5,
    Snapshot = 6,
    MatchEnd = 7,
    AddBot = 8,
    RemoveBot = 9,
    Ready = 10,
    Ping = 11,
    Rejected = 12,
};

// 分帧：[u32 长度][u16 类型][负载]
QByteArray packFrame(Msg m, const QByteArray &payload);
bool takeFrame(QByteArray &buf, Msg &outMsg, QByteArray &outPayload);

// ------------------------------------------------------------------ 快照
void writeSnapshot(QDataStream &ds, const World &w, int tick);
bool readSnapshot(QDataStream &ds, World &w, int &tick);

// ------------------------------------------------------------------ 客户端信息
struct NetPlayer {
    QString name;
    int tankId = -1;
    int team = 0;
    bool ready = false;
    bool bot = false;
};

// ------------------------------------------------------------------ 房主
class HostServer {
public:
    HostServer() = default;
    ~HostServer();
    HostServer(const HostServer &) = delete;
    HostServer &operator=(const HostServer &) = delete;

    bool start(quint16 port, World *w, int localTank);
    void stop();
    quint16 port() const { return port_; }
    int  clientCount() const { return clients_.size(); }

    // 每 tick 调用：把收到的客户端输入写入世界
    void applyPendingInputs();
    void broadcastSnapshot(int tick);
    void broadcastLobby();

    void setBots(int perTeam, int level);

    std::function<void()> onLobbyChanged;
    std::function<void(const QString &)> onLog;
    std::vector<NetPlayer> players;

private:
    struct Peer {
        QTcpSocket *sock = nullptr;
        QByteArray in;
        int tankId = -1;
        QString name;
        bool ready = false;
        Input lastInput;
        std::deque<int8_t> skillCommands;
    };

    void handlePeer(Peer &p);
    void handleMessage(Peer &p, Msg m, const QByteArray &payload);
    void send(Peer &p, Msg m, const QByteArray &payload);

    QTcpServer server_;
    QHash<QTcpSocket *, Peer *> clients_;
    std::vector<Peer *> order_;
    World *world_ = nullptr;
    int localTank_ = -1;
    quint16 port_ = 0;
};

// ------------------------------------------------------------------ 客户端
class GameClient {
public:
    GameClient() = default;
    ~GameClient();
    GameClient(const GameClient &) = delete;
    GameClient &operator=(const GameClient &) = delete;

    bool connectTo(const QString &host, quint16 port, const QString &name, bool wait = true);
    void disconnect();
    bool isConnected() const { return sock_ && sock_->state() == QAbstractSocket::ConnectedState; }

    void sendInput(const Input &in);
    void pump();            // 处理收到的数据
    void smooth(float dt);  // 渲染平滑

    World world;
    int myTank = -1;
    int myTeam = 0;
    int serverTick = 0;

    std::function<void()> onLobbyChanged;
    std::function<void()> onStarted;
    std::function<void(int)> onMatchEnd;
    std::function<void(const QString &)> onLog;
    std::vector<NetPlayer> players;

private:
    void handleMessage(Msg m, const QByteArray &payload);
    void send(Msg m, const QByteArray &payload);

    QTcpSocket *sock_ = nullptr;
    QByteArray buf_;
    QString name_;
    // 插值用的目标位置
    std::vector<Vec2> targetPos_;
};

// ------------------------------------------------------------------ 局域网发现
struct LanAddress {
    QString ip;
    QString interfaceName;
};

class LanBroadcaster {
public:
    bool start(quint16 gamePort);
    void stop();
    void tick();
    static QList<LanAddress> localAddresses();

private:
    QUdpSocket sock_;
    quint16 gamePort_ = 0;
    QElapsedTimer timer_;
};

} // namespace lt
