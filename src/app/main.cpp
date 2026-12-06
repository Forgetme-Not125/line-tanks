// 入口：支持三种模式
//   --sim N          无窗口跑 N 局 Bot 对战，输出统计（平衡与回归用）
//   --shot FILE      离屏渲染一帧并保存 PNG（无显示器环境下验证画面）
//   无参数            启动 GUI（本地对 Bot）

#include <QApplication>
#include <QCoreApplication>
#include <QFile>
#include <QFrame>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QString>
#include <QElapsedTimer>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "app/GameWindow.h"
#include "app/LobbyWindow.h"
#include "core/Bot.h"
#include "core/World.h"
#include "net/Net.h"
#include "ui/Audio.h"

namespace lt {
int runUnitTests();
}

using namespace lt;

// ------------------------------------------------------------------ 离线对战
static int runSim(int rounds, int level, const MapData &map)
{
    int win0 = 0, win1 = 0, draw = 0;
    double totalTime = 0.0;
    int totalKills = 0;

    for (int r = 0; r < rounds; ++r) {
        World w;
        w.reset(map);
        w.state = World::State::Playing;

        BotManager bots;
        for (int i = 0; i < 4; ++i) {
            int team = i % 2;
            int id = w.addTank(team, "bot");
            w.tanks[size_t(id)].isBot = true;
            w.tanks[size_t(id)].botLevel = level;
            bots.ensure(id, level);
        }
        bots.setSeed(uint32_t(r) * 7919u + 13u);

        const float dt = 1.f / cfg::kTickHz;
        int guard = 0;
        while (w.state == World::State::Playing && guard < cfg::kTickHz * 400) {
            bots.update(w, dt);
            w.tick(dt);
            w.clearEvents();
            ++guard;
        }
        totalTime += w.elapsed;
        if (w.winner == 0) win0++;
        else if (w.winner == 1) win1++;
        else draw++;
        for (auto &t : w.tanks) totalKills += t.kills;

        std::printf("[round %3d] %5.1fs  score %d:%d  winner=%d\n", r,
                    double(w.elapsed), w.score[0], w.score[1], w.winner);
    }

    std::printf("\n===== %d rounds (bot level %d) =====\n", rounds, level);
    std::printf("blue %d  red %d  draw %d\n", win0, win1, draw);
    std::printf("avg match %.1fs   avg kills %.1f\n", totalTime / rounds,
                double(totalKills) / rounds);
    return 0;
}

// ------------------------------------------------------------------ 联机自测
// 同一进程内跑 host + client，验证：握手、输入、快照、状态一致。
static int runNetTest(const MapData &map)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    std::printf("[nettest] begin\n");

    World hostWorld;
    hostWorld.reset(map);
    hostWorld.state = World::State::Lobby;

    int hostTank = hostWorld.addTank(0, "host");
    hostWorld.tanks[size_t(hostTank)].connected = true;

    HostServer host;
    QTcpServer occupied;
    if (!occupied.listen(QHostAddress::Any, 0) ||
        !host.start(occupied.serverPort(), &hostWorld, hostTank)) {
        std::printf("[nettest] host start failed\n");
        return 1;
    }
    std::printf("[nettest] host listening on port %d\n", int(host.port()));

    GameClient cli;
    cli.onLog = [](const QString &s) {
        std::printf("[client] %s\n", s.toLocal8Bit().constData());
    };
    if (!cli.connectTo("127.0.0.1", host.port(), "tester")) {
        std::printf("[nettest] connect failed\n");
        return 1;
    }
    std::printf("[nettest] connected, myTank=%d\n", cli.myTank);

    BotManager bots;
    for (int i = 0; i < 2; ++i) {
        int id = hostWorld.addTank(1, "bot");
        hostWorld.tanks[size_t(id)].isBot = true;
        hostWorld.tanks[size_t(id)].botLevel = 1;
        bots.ensure(id, 1);
    }

    QElapsedTimer clock;
    clock.start();
    QTimer t;
    t.setInterval(16);
    int ticks = 0;
    int maxShellsSeen = 0;
    bool sawWaitingRoom = false;
    bool sawClientDash = false;
    bool sawPack = false, sawPickup = false;
    const Vec2 testPackPos = map.spawns[0].front();
    int destroyedTile = -1;
    for (size_t i = 0; i < map.tiles.size(); ++i)
        if (map.tiles[i] == Tile::Brick) { destroyedTile = int(i); break; }

    QObject::connect(&t, &QTimer::timeout, &t, [&]() {
        const float dt = 1.f / 60.f;

        Input in;
        float a = ticks * 0.02f;
        in.moveX = std::cos(a);
        in.moveY = std::sin(a);
        in.aim = a;
        in.fire = (ticks % 20) < 3;
        hostWorld.setInput(hostTank, in);
        in.skill = (ticks % 150 == 0) ? 0 : -1;
        hostWorld.setInput(hostTank, in);

        host.applyPendingInputs();
        bots.update(hostWorld, dt);
        hostWorld.tick(dt);

        ++ticks;
        if (cli.myTank >= 0 && cli.world.state == World::State::Lobby)
            sawWaitingRoom = true;
        if (ticks == 12) hostWorld.state = World::State::Playing;
        if (ticks == 20) {
            Input clientInput;
            clientInput.moveX = -1.f;
            clientInput.skill = cfg::SK_Dash;
            clientInput.seq = 1;
            cli.sendInput(clientInput);
            clientInput.skill = -1;
            ++clientInput.seq;
            cli.sendInput(clientInput);
            cli.pump();
        }
        if (const Tank *peer = hostWorld.tank(cli.myTank))
            sawClientDash |= peer->charges[cfg::SK_Dash] == 0;
        if (ticks == 60 && destroyedTile >= 0) {
            hostWorld.map.tiles[size_t(destroyedTile)] = Tile::Floor;
            hostWorld.brickHp[size_t(destroyedTile)] = 0;
        }
        if (ticks == 80) hostWorld.healthPacks.push_back(testPackPos);
        if (ticks == 100) {
            if (Tank *peer = hostWorld.tank(cli.myTank)) {
                peer->pos = testPackPos;
                peer->hp = 20.f;
            }
        }
        if (hostWorld.state == World::State::Playing || ticks % 2 == 0)
            host.broadcastSnapshot(ticks);
        hostWorld.clearEvents();

        cli.smooth(dt);
        maxShellsSeen = std::max(maxShellsSeen, int(cli.world.shells.size()));
        if (!cli.world.healthPacks.empty())
            sawPack |= (cli.world.healthPacks.front() - testPackPos).len2() == 0.f;
        if (const Tank *peer = cli.world.tank(cli.myTank)) {
            const auto &events = cli.world.events();
            sawPickup |= cli.world.healthPacks.empty() && peer->hp == 70.f &&
                std::any_of(events.begin(), events.end(), [&](const GameEvent &e) {
                    return e.type == EventType::HealthPackPicked && e.param == cli.myTank;
                });
        }
        cli.world.clearEvents();

        if (ticks >= 240) {
            t.stop();
            QCoreApplication::quit();
        }
    });
    t.start();

    // 看门狗：无论如何 8 秒后退出，避免自测卡死
    QTimer watchdog;
    watchdog.setSingleShot(true);
    QObject::connect(&watchdog, &QTimer::timeout, &watchdog, [&]() {
        std::printf("[nettest] watchdog fired at tick %d\n", ticks);
        QCoreApplication::quit();
    });
    watchdog.start(8000);

    QCoreApplication::exec();

    // ---- 校验 ----
    int fails = 0;
    auto expect = [&](bool cond, const char *what) {
        std::printf("%s  %s\n", cond ? "[ ok ]" : "[FAIL]", what);
        if (!cond) ++fails;
    };

    std::printf("\n===== net test result =====\n");
    std::printf("host tanks=%d shells=%d   client tanks=%d shells=%d myTank=%d\n",
                int(hostWorld.tanks.size()), int(hostWorld.shells.size()),
                int(cli.world.tanks.size()), int(cli.world.shells.size()), cli.myTank);

    expect(cli.myTank >= 0, "客户端拿到了坦克 id");
    expect(host.port() != occupied.serverPort(), "端口占用时可以从实际备用端口加入");
    expect(sawWaitingRoom && cli.world.state == World::State::Playing, "从等待房主开局切换到对战");
    expect(sawClientDash, "同一批次的移动指令不会覆盖冲刺指令");
    expect(sawPack && sawPickup, "血包位置、拾取消失、回血和提示事件同步");
    expect(cli.world.tanks.size() == hostWorld.tanks.size(), "坦克数量一致");
    expect(cli.serverTick > 0, "收到了快照");
    expect(maxShellsSeen > 0, "炮弹同步过来了");
    expect(cli.world.map.toText() == hostWorld.map.toText(), "新地图、出生点与砖墙破坏同步");
    expect(cli.world.map.depotTheme == map.depotTheme, "地图主题同步");

    if (cli.world.tanks.size() == hostWorld.tanks.size() && !cli.world.tanks.empty()) {
        float maxErr = 0.f;
        for (size_t i = 0; i < hostWorld.tanks.size(); ++i) {
            Vec2 d = hostWorld.tanks[i].pos - cli.world.tanks[i].pos;
            maxErr = std::max(maxErr, d.len());
        }
        std::printf("最大位置误差 %.1f px\n", double(maxErr));
        expect(maxErr < 12.f, "位置同步误差小于 12px");
    }

    std::printf(fails == 0 ? "\nALL PASSED\n" : "\n%d CHECK(S) FAILED\n", fails);
    return fails == 0 ? 0 : 1;
}

int main(int argc, char **argv)
{
    int sim = 0;
    int level = 1;
    int warmup = 14;
    int width = 1280, height = 720;
    int botsPerTeam = 1;
    bool fog = true;
    bool nettest = false;
    bool unittest = false;
    bool guismoke = false;
    QString poster;
    QString shot;
    QString mapFile;
    bool headless = false;

    for (int i = 1; i < argc; ++i) {
        auto eq = [&](const char *k) { return std::strcmp(argv[i], k) == 0; };
        if (eq("--sim") && i + 1 < argc) { sim = std::atoi(argv[++i]); headless = true; }
        else if (eq("--level") && i + 1 < argc) level = std::atoi(argv[++i]);
        else if (eq("--shot") && i + 1 < argc) { shot = QString::fromLocal8Bit(argv[++i]); headless = true; }
        else if (eq("--warmup") && i + 1 < argc) warmup = std::atoi(argv[++i]);
        else if (eq("--size") && i + 2 < argc) {
            width = std::atoi(argv[++i]);
            height = std::atoi(argv[++i]);
        }
        else if (eq("--bots") && i + 1 < argc) botsPerTeam = std::atoi(argv[++i]);
        else if (eq("--nofog")) fog = false;
        else if (eq("--map") && i + 1 < argc) mapFile = QString::fromLocal8Bit(argv[++i]);
        else if (eq("--fog")) fog = true;
        else if (eq("--nettest")) nettest = true;
        else if (eq("--unittest")) unittest = true;
        else if (eq("--guismoke")) guismoke = true;
        else if (eq("--poster") && i + 1 < argc) { poster = QString::fromLocal8Bit(argv[++i]); headless = true; }
    }

    if (unittest) {
        QCoreApplication app(argc, argv);
        return runUnitTests();
    }

    MapData map = MapData::arena();
    if (mapFile == "depot") {
        map = MapData::depot();
    } else if (!mapFile.isEmpty() && mapFile != "arena") {
        QFile file(mapFile);
        if (!file.open(QIODevice::ReadOnly) || !map.loadText(file.readAll().toStdString())) {
            std::fprintf(stderr, "Cannot load map: %s\n", mapFile.toLocal8Bit().constData());
            return 1;
        }
    }

    if (!poster.isEmpty()) {
        QApplication app(argc, argv);
        const QString dir = resolveAssetDir();
        if (dir.isEmpty()) {
            std::printf("[fail] %s\n", lastAssetError().toLocal8Bit().constData());
            return 1;
        }
        bool ok = renderPoster(poster, dir);
        std::printf(ok ? "[ok] poster written\n" : "[fail] poster\n");
        return ok ? 0 : 1;
    }

    if (nettest) {
        QCoreApplication app(argc, argv);
        return runNetTest(map);
    }

    if (guismoke) {
        QApplication app(argc, argv);
        {
            const QString dir = resolveAssetDir();
            std::printf("[guismoke] assetDir=%s\n",
                        dir.isEmpty() ? "(none)" : dir.toLocal8Bit().constData());
            if (!dir.isEmpty()) {
                bool ok = Audio::get().init(dir);
                std::printf("[guismoke] audio=%s loaded=%d\n", ok ? "ok" : "fail",
                            Audio::get().loadedCount());
            }
        }
        LobbyWindow w;
        w.show();
        QTimer::singleShot(300, &w, [&w, shot]() {
            if (!shot.isEmpty() && !w.grab().save(shot)) { QCoreApplication::exit(1); return; }
            auto *solo = w.findChild<QPushButton *>("primary");
            if (!solo) { QCoreApplication::exit(1); return; }
            solo->click();
            for (auto *widget : QApplication::topLevelWidgets()) {
                auto *game = dynamic_cast<GameWindow *>(widget);
                if (!game || !game->isRunning() || !game->world().map.depotTheme) continue;
                auto *pause = game->findChild<QFrame *>("pauseMenu");
                auto *overlay = game->findChild<QFrame *>("matchOverlay");
                if (!pause || !overlay) { QCoreApplication::exit(1); return; }
                QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
                QCoreApplication::sendEvent(game->view(), &escape);
                if (!pause->isVisible()) { QCoreApplication::exit(1); return; }
                const float time = game->world().matchTime;
                QTimer::singleShot(150, game, [game, pause, overlay, time]() {
                    if (game->world().matchTime != time) { QCoreApplication::exit(1); return; }
                    QTimer::singleShot(0, game, [game]() {
                        if (auto *confirm = game->findChild<QMessageBox *>())
                            confirm->defaultButton()->click();
                    });
                    if (game->close() || !game->isVisible()) {
                        QCoreApplication::exit(1);
                        return;
                    }
                    pause->findChild<QPushButton *>("replay")->click();
                    if (pause->isVisible()) { QCoreApplication::exit(1); return; }
                    game->world().score[0] = game->world().score[1] = 4;
                    game->world().matchTime = 0.f;
                    for (auto &tank : game->world().tanks)
                        if (tank.team == 1) tank.hp = 75.f;
                    QTimer::singleShot(250, game, [game, overlay]() {
                        auto *replay = overlay->findChild<QPushButton *>("replay");
                        auto *detail = overlay->findChild<QLabel *>("detail");
                        if (!replay || !replay->isVisible() || !detail ||
                            !detail->text().contains(QStringLiteral("剩余装甲")) ||
                            game->world().winner != 0) {
                            QCoreApplication::exit(1);
                            return;
                        }
                        replay->click();
                        if (game->world().state != World::State::Playing || game->world().score[0] != 0) {
                            QCoreApplication::exit(1);
                            return;
                        }
                        std::printf("[guismoke] lobby, pause, canceled exit, armor tiebreak, replay passed. readyVoices=%d\n",
                                    Audio::get().readyVoices());
                        std::fflush(stdout);
                        QCoreApplication::quit();
                    });
                });
                return;
            }
            QCoreApplication::exit(1);
        });
        return app.exec();
    }

    if (sim > 0) {
        QCoreApplication app(argc, argv);
        return runSim(sim, level, map);
    }

    QApplication app(argc, argv);

    if (!shot.isEmpty()) {
        const QString dir = resolveAssetDir();
        if (dir.isEmpty()) {
            std::printf("[fail] %s\n", lastAssetError().toLocal8Bit().constData());
            return 1;
        }
        bool ok = renderShot(shot, dir, warmup, width, height, fog, map);
        std::printf(ok ? "[ok] wrote %s\n" : "[fail] cannot save %s\n",
                    shot.toLocal8Bit().constData());
        return ok ? 0 : 1;
    }

    // 大厅按钮也要有声音，所以在进入游戏前就把音频初始化好
    {
        const QString dir = resolveAssetDir();
        if (!dir.isEmpty()) Audio::get().init(dir);
    }

    auto *lobby = new LobbyWindow();
    lobby->show();
    return app.exec();
}




