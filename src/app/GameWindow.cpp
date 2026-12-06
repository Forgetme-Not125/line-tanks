#include "GameWindow.h"

#include "ui/Audio.h"

#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QResizeEvent>
#include <QSlider>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lt {

GameWindow::GameWindow(QWidget *parent) : QWidget(parent)
{
    setWindowTitle(QStringLiteral("折线坦克 · Line Tanks"));
    resize(1280, 760);
    setMinimumSize(760, 510);
    setFocusPolicy(Qt::StrongFocus);

    view_ = new GameView(this);
    view_->setAssets(&assets_);
    renderWorld_ = &world_;
    view_->setWorld(renderWorld_);

    overlay_ = new QFrame(this);
    overlay_->setObjectName("matchOverlay");
    overlay_->setStyleSheet(R"(
        QFrame#matchOverlay, QFrame#pauseMenu {
            background: #111b23; border: 1px solid #40535c; border-radius: 13px;
        }
        QLabel, QCheckBox { color: #eef4ef; background: transparent; font-family: "Microsoft YaHei"; }
        QLabel#heading { font-size: 28px; font-weight: bold; }
        QLabel#detail { color: #aabfc3; font-size: 15px; }
        QPushButton { min-height: 39px; color: #eff4f1; background: #283b43;
                      border: 1px solid #4f6971; border-radius: 6px; font-size: 15px; }
        QPushButton:hover, QPushButton:focus { border-color: #89ccba; }
        QPushButton#replay { color: #10221e; background: #8fdfc4; }
        QComboBox, QComboBox QAbstractItemView {
            color: #eef4ef; background: #283b43; selection-background-color: #426e66;
        }
        QComboBox { padding: 5px 8px; }
    )");
    auto *overlayLayout = new QVBoxLayout(overlay_);
    overlayLayout->setContentsMargins(25, 23, 25, 23);
    overlayLayout->setSpacing(13);
    overlayTitle_ = new QLabel(overlay_);
    overlayTitle_->setObjectName("heading");
    overlayTitle_->setAlignment(Qt::AlignCenter);
    overlayDetail_ = new QLabel(overlay_);
    overlayDetail_->setObjectName("detail");
    overlayDetail_->setTextFormat(Qt::PlainText);
    overlayDetail_->setAlignment(Qt::AlignCenter);
    overlayDetail_->setWordWrap(true);
    replay_ = new QPushButton(QStringLiteral("再来一局"), overlay_);
    replay_->setObjectName("replay");
    auto *back = new QPushButton(QStringLiteral("返回大厅"), overlay_);
    overlayLayout->addWidget(overlayTitle_);
    overlayLayout->addWidget(overlayDetail_);
    roomControls_ = new QWidget(overlay_);
    auto *roomLayout = new QVBoxLayout(roomControls_);
    roomLayout->setContentsMargins(0, 0, 0, 0);
    roomEndpoints_ = new QComboBox(roomControls_);
    roomEndpoints_->setAccessibleName(QStringLiteral("房间地址"));
    roomEndpoints_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    auto *copy = new QPushButton(QStringLiteral("复制房间地址"), roomControls_);
    roomLayout->addWidget(roomEndpoints_);
    roomLayout->addWidget(copy);
    overlayLayout->addWidget(roomControls_);
    roomControls_->hide();
    connect(roomEndpoints_, &QComboBox::currentIndexChanged, this, [this, copy](int) {
        roomAddress_ = roomEndpoints_->currentData().toString();
        if (!roomAddress_.isEmpty())
            setWindowTitle(QStringLiteral("折线坦克 · 房间 %1").arg(roomAddress_));
        copy->setText(QStringLiteral("复制房间地址"));
    });
    connect(copy, &QPushButton::clicked, this, [this, copy]() {
        QGuiApplication::clipboard()->setText(roomAddress_);
        copy->setText(QStringLiteral("已复制 %1").arg(roomAddress_));
    });
    overlayLayout->addWidget(replay_);
    overlayLayout->addWidget(back);
    connect(back, &QPushButton::clicked, this, &QWidget::close);
    connect(replay_, &QPushButton::clicked, this, [this]() {
        if (mode_ == Mode::Host) startMatch();
        else initLocal(botsPerTeam_, level_, matchMap_);
    });
    overlay_->hide();

    pauseMenu_ = new QFrame(this);
    pauseMenu_->setObjectName("pauseMenu");
    pauseMenu_->setStyleSheet(overlay_->styleSheet());
    pauseMenu_->setFixedWidth(356);
    auto *pauseLayout = new QVBoxLayout(pauseMenu_);
    pauseLayout->setContentsMargins(25, 23, 25, 23);
    pauseLayout->setSpacing(13);
    pauseTitle_ = new QLabel(pauseMenu_);
    pauseTitle_->setObjectName("heading");
    pauseTitle_->setAlignment(Qt::AlignCenter);
    pauseLayout->addWidget(pauseTitle_);
    auto *audioRow = new QHBoxLayout;
    audioRow->addWidget(new QLabel(QStringLiteral("总音量"), pauseMenu_));
    volume_ = new QSlider(Qt::Horizontal, pauseMenu_);
    volume_->setRange(0, 100);
    volume_->setAccessibleName(QStringLiteral("总音量"));
    audioRow->addWidget(volume_, 1);
    pauseLayout->addLayout(audioRow);
    shake_ = new QCheckBox(QStringLiteral("画面震动"), pauseMenu_);
    shake_->setChecked(true);
    pauseLayout->addWidget(shake_);
    resume_ = new QPushButton(QStringLiteral("继续对局"), pauseMenu_);
    resume_->setObjectName("replay");
    pauseLayout->addWidget(resume_);
    auto *quit = new QPushButton(QStringLiteral("退出对局"), pauseMenu_);
    pauseLayout->addWidget(quit);
    connect(volume_, &QSlider::valueChanged, this, [](int v) { Audio::get().setMaster(v / 100.f); });
    connect(shake_, &QCheckBox::toggled, this, [this](bool enabled) {
        view_->setCameraKick(enabled);
        if (onCameraKickChanged) onCameraKickChanged(enabled);
    });
    connect(resume_, &QPushButton::clicked, this, [this]() { setPauseMenuVisible(false); });
    connect(quit, &QPushButton::clicked, this, &QWidget::close);
    pauseMenu_->hide();

    clock_.start();
    lastMs_ = clock_.elapsed();

    timer_.setInterval(16);
    QObject::connect(&timer_, &QTimer::timeout, &timer_, [this]() { onTick(); });
    timer_.start();
}

GameWindow::~GameWindow()
{
    timer_.stop();
    Audio::get().setEngine(0.f);
    host_.stop();
    client_.disconnect();
}

void GameWindow::configureMatch(const MapData &map, int botsPerTeam, int level)
{
    matchMap_ = map;
    botsPerTeam_ = std::clamp(botsPerTeam, 0, 2);
    level_ = std::clamp(level, 0, 2);
    world_.reset(matchMap_);
    bots_ = BotManager{};
    std::fill(std::begin(prevCharges_), std::end(prevCharges_), -1);
    announcedEnd_ = false;
    tick_ = snapAcc_ = 0;
    overlay_->hide();
    pauseMenu_->hide();
    view_->resetPresentation();
    view_->setFocus();
}

bool GameWindow::initLocal(int botsPerTeam, int level, const MapData &map)
{
    mode_ = Mode::LocalVsBots;
    {
        const QString assetDir = resolveAssetDir();
        if (assetDir.isEmpty() || !assets_.load(assetDir)) {
            const QString err = lastAssetError();
            std::fprintf(stderr, "[error] %s\n", err.toLocal8Bit().constData());
            if (view_) view_->setAssetError(err);
        } else {
            Audio::get().init(assetDir);
        }
    }
    ensureGameFont();

    configureMatch(map, botsPerTeam, level);
    world_.state = World::State::Playing;
    renderWorld_ = &world_;
    view_->setWorld(renderWorld_);

    localId_ = world_.addTank(0, "you");
    world_.tanks[size_t(localId_)].connected = true;

    for (int team = 0; team < 2; ++team) {
        int cap = team == 0 ? 1 : 2;
        for (int i = 0; i < std::min(cap, botsPerTeam_); ++i) {
            int id = world_.addTank(team, "BOT");
            world_.tanks[size_t(id)].isBot = true;
            world_.tanks[size_t(id)].botLevel = level_;
            bots_.ensure(id, level_);
        }
    }

    view_->setLocalTank(localId_);
    view_->setZoom(1.5f);
    Audio::get().play("match_start", 0.7f);
    running_ = true;
    return true;
}

bool GameWindow::initHost(quint16 port, int botsPerTeam, int level, const QString &playerName,
                          const MapData &map)
{
    mode_ = Mode::Host;
    {
        const QString assetDir = resolveAssetDir();
        if (assetDir.isEmpty() || !assets_.load(assetDir)) {
            const QString err = lastAssetError();
            std::fprintf(stderr, "[error] %s\n", err.toLocal8Bit().constData());
            if (view_) view_->setAssetError(err);
        } else {
            Audio::get().init(assetDir);
        }
    }
    ensureGameFont();

    configureMatch(map, botsPerTeam, level);
    world_.state = World::State::Lobby;
    renderWorld_ = &world_;
    view_->setWorld(renderWorld_);

    localId_ = world_.addTank(0, playerName.toStdString());
    world_.tanks[size_t(localId_)].connected = true;

    for (int team = 0; team < 2; ++team) {
        for (int i = 0; i < std::min(team == 0 ? 1 : 2, botsPerTeam_); ++i) {
            int id = world_.addTank(team, "BOT");
            world_.tanks[size_t(id)].isBot = true;
            world_.tanks[size_t(id)].botLevel = level_;
            bots_.ensure(id, level_);
        }
    }

    if (!host_.start(port, &world_, localId_)) return false;
    roomEndpoints_->clear();
    for (const auto &address : LanBroadcaster::localAddresses()) {
        const QString endpoint = QStringLiteral("%1:%2").arg(address.ip).arg(host_.port());
        roomEndpoints_->addItem(QStringLiteral("%1 · %2").arg(endpoint, address.interfaceName), endpoint);
    }
    host_.onLog = [](const QString &s) {
        std::fprintf(stderr, "[host] %s\n", s.toLocal8Bit().constData());
    };

    view_->setLocalTank(localId_);
    view_->setZoom(1.5f);
    showOverlay(QStringLiteral("房间已创建"),
                QStringLiteral("选择与队友使用同一局域网的地址。\n真人玩家 1 / %1")
                    .arg(cfg::kMaxPlayers), true);
    running_ = true;
    return true;
}

bool GameWindow::initClient(const QString &hostAddr, quint16 port, const QString &playerName)
{
    mode_ = Mode::Client;
    {
        const QString assetDir = resolveAssetDir();
        if (assetDir.isEmpty() || !assets_.load(assetDir)) {
            const QString err = lastAssetError();
            std::fprintf(stderr, "[error] %s\n", err.toLocal8Bit().constData());
            if (view_) view_->setAssetError(err);
        } else {
            Audio::get().init(assetDir);
        }
    }
    ensureGameFont();

    connecting_ = true;
    connectionEnded_ = false;
    awaitingStart_ = false;
    showOverlay(QStringLiteral("正在加入房间"),
                QStringLiteral("正在等待房主响应：%1:%2").arg(hostAddr).arg(port));
    client_.onLog = [this](const QString &s) {
        if (connectionEnded_ || announcedEnd_) return;
        connectionEnded_ = true;
        connecting_ = false;
        running_ = false;
        showOverlay(QStringLiteral("联机连接已中断"), s + QStringLiteral(
            "\n请确认双方在同一局域网，并核对完整的 IP:端口。"));
    };
    client_.onStarted = [this]() {
        connecting_ = false;
        awaitingStart_ = true;
        showOverlay(QStringLiteral("已加入房间"), QStringLiteral("等待房主开始对局。"));
    };
    if (!client_.connectTo(hostAddr, port, playerName, false)) return false;
    QTimer::singleShot(5000, this, [this]() {
        if (!connecting_) return;
        connecting_ = false;
        connectionEnded_ = true;
        running_ = false;
        client_.disconnect();
        showOverlay(QStringLiteral("房主响应超时"), QStringLiteral(
            "请确认双方在同一局域网，并核对完整的 IP:端口。也可以连接同一个手机热点重试。"));
    });

    renderWorld_ = &client_.world;
    view_->setWorld(renderWorld_);
    view_->setLocalTank(-1);
    view_->setZoom(1.5f);
    running_ = !connectionEnded_;
    return true;
}

void GameWindow::startMatch()
{
    if (mode_ != Mode::Host || world_.state != World::State::Lobby) return;
    world_.state = World::State::Playing;
    running_ = true;
    overlay_->hide();
    view_->resetPresentation();
    view_->setFocus();
    host_.broadcastSnapshot(++tick_);
    Audio::get().play("match_start", 0.7f);
}

void GameWindow::requestBots(int perTeam)
{
    host_.setBots(perTeam, 1);
}

void GameWindow::resizeEvent(QResizeEvent *e)
{
    if (view_) view_->setGeometry(0, 0, width(), height());
    if (overlay_) overlay_->move((width() - overlay_->width()) / 2, (height() - overlay_->height()) / 2);
    if (pauseMenu_) pauseMenu_->move((width() - pauseMenu_->width()) / 2,
                                    (height() - pauseMenu_->height()) / 2);
    QWidget::resizeEvent(e);
}

void GameWindow::showOverlay(const QString &title, const QString &detail, bool playAgain)
{
    pauseMenu_->hide();
    overlayTitle_->setText(title);
    overlayDetail_->setText(detail);
    replay_->setText(mode_ == Mode::Host ? QStringLiteral("开始对局") : QStringLiteral("再来一局"));
    replay_->setVisible(playAgain);
    roomControls_->setVisible(mode_ == Mode::Host && world_.state == World::State::Lobby);
    overlay_->setFixedWidth(402);
    overlay_->adjustSize();
    overlay_->move((width() - overlay_->width()) / 2, (height() - overlay_->height()) / 2);
    overlay_->show();
    overlay_->raise();
    if (playAgain) replay_->setFocus();
}

void GameWindow::setCameraKick(bool enabled)
{
    shake_->setChecked(enabled);
}

void GameWindow::setPauseMenuVisible(bool visible)
{
    if (!visible) {
        pauseMenu_->hide();
        view_->setFocus();
        return;
    }
    pauseTitle_->setText(mode_ == Mode::LocalVsBots ? QStringLiteral("已暂停") : QStringLiteral("对局继续进行"));
    volume_->setValue(int(Audio::get().master() * 100.f + .5f));
    if (mode_ == Mode::LocalVsBots) Audio::get().setEngine(0.f);
    pauseMenu_->adjustSize();
    pauseMenu_->move((width() - pauseMenu_->width()) / 2, (height() - pauseMenu_->height()) / 2);
    pauseMenu_->show();
    pauseMenu_->raise();
    resume_->setFocus();
}

void GameWindow::closeEvent(QCloseEvent *e)
{
    if (confirmingExit_) { e->ignore(); return; }
    if (running_ && (curWorld().state == World::State::Playing ||
                     (mode_ == Mode::Host && world_.state == World::State::Lobby))) {
        const QString detail = mode_ == Mode::Host
            ? (world_.state == World::State::Playing
                   ? QStringLiteral("退出将结束本局，所有队友都会断开连接。")
                   : QStringLiteral("关闭房间会断开所有队友的连接。"))
            : (mode_ == Mode::Client ? QStringLiteral("退出后，你的坦克会由电脑接管。")
                                     : QStringLiteral("退出后，本局进度将丢失。"));
        QMessageBox confirm(QMessageBox::Question, QStringLiteral("退出游戏"), detail,
                            QMessageBox::NoButton, this);
        auto *stay = confirm.addButton(QStringLiteral("留下"), QMessageBox::RejectRole);
        auto *leave = confirm.addButton(QStringLiteral("确认退出"), QMessageBox::AcceptRole);
        confirm.setDefaultButton(stay);
        confirm.setEscapeButton(stay);
        confirmingExit_ = true;
        if (mode_ == Mode::LocalVsBots) Audio::get().setEngine(0.f);
        confirm.exec();
        confirmingExit_ = false;
        if (confirm.clickedButton() != leave) { e->ignore(); return; }
    }
    running_ = false;
    timer_.stop();
    Audio::get().setEngine(0.f);
    host_.stop();
    client_.disconnect();
    QWidget::closeEvent(e);
}

void GameWindow::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Escape) {
        e->accept();
        if (e->isAutoRepeat()) return;
        if (running_ && curWorld().state == World::State::Playing)
            setPauseMenuVisible(pauseMenu_->isHidden());
        else close();
        return;
    }

    if (!pauseMenu_->isHidden()) return;

    // 静音开关（任何模式都生效）
    if (e->key() == Qt::Key_M) {
        Audio::get().toggleMute();
        return;
    }

    // 对局中随时增减人机（仅房主/单机）
    if (mode_ != Mode::Client && world_.state == World::State::Playing) {
        if (e->key() == Qt::Key_F1) {
            if (std::count_if(world_.tanks.begin(), world_.tanks.end(),
                              [](const Tank &t) { return t.team == 1; }) >= cfg::kMaxPlayers / 2)
                return;
            int id = world_.addTank(1, "BOT+");
            world_.tanks[size_t(id)].isBot = true;
            world_.tanks[size_t(id)].botLevel = 1;
            bots_.ensure(id, 1);
            if (mode_ == Mode::Host) host_.broadcastSnapshot(tick_);
            return;
        }
        if (e->key() == Qt::Key_F2 && !world_.tanks.empty()) {
            // 只允许移除末尾的 Bot，避免 id 重排导致客户端错位
            for (int i = int(world_.tanks.size()) - 1; i >= 0; --i) {
                if (world_.tanks[size_t(i)].isBot) {
                    if (i == int(world_.tanks.size()) - 1) {
                        bots_.forget(world_.tanks[size_t(i)].id);
                        world_.removeTank(world_.tanks[size_t(i)].id);
                    }
                    break;
                }
            }
            return;
        }
    }
    QWidget::keyPressEvent(e);
}

void GameWindow::onTick()
{
    qint64 now = clock_.elapsed();
    float dt = float(now - lastMs_) / 1000.f;
    lastMs_ = now;
    if (dt > 0.1f) dt = 0.1f;
    if (mode_ == Mode::LocalVsBots && (!pauseMenu_->isHidden() || confirmingExit_)) return;

    switch (mode_) {
    case Mode::LocalVsBots: tickLocal(dt); break;
    case Mode::Host: tickHost(dt); break;
    case Mode::Client: tickClient(dt); break;
    }

    if (mode_ != Mode::Client) {
        view_->frameTick(dt);
        world_.clearEvents();
    } else {
        view_->frameTick(dt);
        client_.world.clearEvents();
    }

    notifySkillReady();

    // 对局结束的胜负音效（只播一次）
    World &W = curWorld();
    const Tank *local = W.tank(curLocal());
    Audio::get().setEngine(running_ && W.state == World::State::Playing && local && local->alive
                               ? (local->moving ? 0.34f : 0.12f) : 0.f);
    if (W.state == World::State::Ended && !announcedEnd_) {
        announcedEnd_ = true;
        const Tank *me = W.tank(curLocal());
        int myTeam = me ? me->team : 0;
        bool win = (W.winner == myTeam);
        bool draw = (W.winner < 0);
        Audio::get().play(win ? "victory" : (draw ? "skill_ready" : "defeat"), 0.85f);
        QString detail = QStringLiteral("蓝队 %1  :  %2 红队\n击毁 %3  ·  被击毁 %4")
            .arg(W.score[0]).arg(W.score[1]).arg(me ? me->kills : 0).arg(me ? me->deaths : 0);
        if (W.score[0] == W.score[1]) {
            detail += QStringLiteral("\n比分相同 · 剩余装甲 %1 : %2\n%3")
                .arg(W.teamArmor(0), 0, 'g', 4).arg(W.teamArmor(1), 0, 'g', 4)
                .arg(draw ? QStringLiteral("双方装甲也相同，判为平局。")
                          : QStringLiteral("剩余装甲较多的一方获胜。"));
        }
        showOverlay(draw ? QStringLiteral("平局") : (win ? QStringLiteral("我方胜利")
                                                        : QStringLiteral("我方落败")),
                    detail, mode_ == Mode::LocalVsBots);
    }

    view_->update();
}

// 技能从没有次数恢复到可用时给一个轻提示音
void GameWindow::notifySkillReady()
{
    World &W = curWorld();
    const Tank *me = W.tank(curLocal());
    if (!me) return;
    for (int i = 0; i < cfg::kSkillCount; ++i) {
        if (prevCharges_[i] == 0 && me->canCast(i))
            Audio::get().play("skill_ready", 0.22f);
        prevCharges_[i] = me->charges[i];
    }
}

Input GameWindow::readMatchInput()
{
    if (!pauseMenu_->isHidden() || confirmingExit_) {
        Input idle;
        if (const Tank *tank = curWorld().tank(curLocal())) idle.aim = tank->turretAngle;
        return idle;
    }
    Input in = view_->currentInput();
    in.skill = int8_t(view_->takeSkill());
    if (in.skill >= 0) view_->reportSkill(in.skill);
    return in;
}

void GameWindow::tickLocal(float dt)
{
    if (world_.state != World::State::Playing) return;
    world_.setInput(localId_, readMatchInput());
    bots_.update(world_, dt);
    world_.tick(dt);
}

void GameWindow::tickHost(float dt)
{
    if (world_.state == World::State::Lobby) {
        if (++snapAcc_ >= 6) {
            snapAcc_ = 0;
            host_.broadcastSnapshot(++tick_);
            const int count = int(std::count_if(world_.tanks.begin(), world_.tanks.end(),
                                                [](const Tank &tank) { return !tank.isBot; }));
            overlayDetail_->setText(QStringLiteral("选择与队友使用同一局域网的地址。\n真人玩家 %1 / %2")
                                        .arg(count).arg(cfg::kMaxPlayers));
        }
        return;
    }
    if (world_.state != World::State::Playing) return;

    world_.setInput(localId_, readMatchInput());

    host_.applyPendingInputs();
    for (const auto &tank : world_.tanks)
        if (tank.isBot) bots_.ensure(tank.id, tank.botLevel);
    bots_.update(world_, dt);
    world_.tick(dt);

    host_.broadcastSnapshot(++tick_);
}

void GameWindow::tickClient(float dt)
{
    if (connecting_ || connectionEnded_) return;
    if (!client_.isConnected()) {
        connectionEnded_ = true;
        running_ = false;
        if (!announcedEnd_)
            showOverlay(QStringLiteral("已离开房间"), QStringLiteral("与房主的连接已断开。"));
        return;
    }
    if (awaitingStart_) {
        if (client_.world.state == World::State::Lobby) return;
        awaitingStart_ = false;
        overlay_->hide();
        view_->resetPresentation();
        view_->setFocus();
        Audio::get().play("match_start", 0.7f);
    }
    if (client_.world.state == World::State::Playing) {
        Input in = readMatchInput();
        in.seq = quint32(++tick_);
        client_.sendInput(in);
        client_.pump();
    }

    client_.smooth(dt);
    view_->setLocalTank(client_.myTank);
}

// ------------------------------------------------------------------ 截图
bool renderShot(const QString &outPath, const QString &assetDir, int warmupSecs,
                int width, int height, bool fogOn, const MapData &map)
{
    Assets A;
    if (!A.load(assetDir)) {
        std::fprintf(stderr, "[error] cannot load atlas from %s\n",
                     assetDir.toLocal8Bit().constData());
        return false;
    }
    ensureGameFont();

    World w;
    w.reset(map);
    w.state = World::State::Playing;

    BotManager bots;
    for (int i = 0; i < 4; ++i) {
        int id = w.addTank(i % 2, i % 2 == 0 ? "blue" : "red");
        w.tanks[size_t(id)].isBot = true;
        w.tanks[size_t(id)].botLevel = 1;
        bots.ensure(id, 1);
    }
    bots.setSeed(12345);

    FxSystem fx;
    FogState fog;

    const float dt = 1.f / cfg::kTickHz;
    int ticks = int(warmupSecs / dt);
    for (int i = 0; i < ticks; ++i) {
        bots.update(w, dt);
        w.tick(dt);
        for (const auto &e : w.events()) {
            switch (e.type) {
            case EventType::Fire: fx.spawn(FxSystem::Muzzle, e.pos, e.team, 0.09f); break;
            case EventType::Explode: fx.spawn(FxSystem::ExplodeSmall, e.pos, e.team, 0.35f); break;
            case EventType::TankDied: fx.spawn(FxSystem::ExplodeBig, e.pos, e.team, 0.75f); break;
            case EventType::WallPlaced: fx.spawn(FxSystem::WallRise, e.pos, e.team, 0.22f); break;
            case EventType::WallBreak: fx.spawn(FxSystem::WallBreak, e.pos, e.team, 0.3f); break;
            case EventType::Dash: fx.spawn(FxSystem::Dash, e.pos, e.team, 0.22f); break;
            default: break;
            }
        }
        w.clearEvents();
        fx.update(dt);
    }

    QImage img(width, height, QImage::Format_ARGB32);
    RenderOpts o;
    o.width = width;
    o.height = height;
    o.zoom = 1.5f;
    o.showHud = true;
    o.showFog = fogOn;

    QPainter p(&img);
    renderScene(p, w, A, 0, o, ticks * dt, &fx, &fog);
    p.end();
    return img.save(outPath);
}

bool renderPoster(const QString &outPath, const QString &assetDir)
{
    // 1) 先渲一张实机画面
    QImage shot(1280, 720, QImage::Format_ARGB32);
    {
        Assets A;
        if (!A.load(assetDir)) return false;
        ensureGameFont();

        World w;
        w.reset(MapData::arena());
        w.state = World::State::Playing;
        BotManager bots;
        for (int i = 0; i < 4; ++i) {
            int id = w.addTank(i % 2, "p");
            w.tanks[size_t(id)].isBot = true;
            bots.ensure(id, 1);
        }
        bots.setSeed(777);
        FxSystem fx;
        FogState fog;
        const float dt = 1.f / 60.f;
        for (int i = 0; i < int(16.f / dt); ++i) {
            bots.update(w, dt);
            w.tick(dt);
            for (const auto &e : w.events())
                if (e.type == EventType::Fire) fx.spawn(FxSystem::Muzzle, e.pos, e.team, 0.09f);
                else if (e.type == EventType::Explode) fx.spawn(FxSystem::ExplodeSmall, e.pos, e.team, 0.35f);
            w.clearEvents();
            fx.update(dt);
        }
        QPainter sp(&shot);
        RenderOpts o;
        o.width = 1280;
        o.height = 720;
        o.zoom = 1.5f;
        o.showHud = true;
        o.showFog = false;          // 海报底图要看清战场，不套迷雾
        renderScene(sp, w, A, 0, o, 16.f, &fx, &fog);
        sp.end();
    }

    // 2) 5:8 竖版海报
    const int W = 800, H = 1280;
    QImage poster(W, H, QImage::Format_ARGB32);
    poster.fill(QColor(12, 13, 16));
    QPainter p(&poster);
    p.setRenderHint(QPainter::Antialiasing, true);
    ensureGameFont();

    // 背景：画面铺满上方，向下渐隐
    {
        QImage bg = shot.scaled(W, int(W * 720.f / 1280.f), Qt::KeepAspectRatioByExpanding,
                                Qt::SmoothTransformation);
        p.drawImage(QRect(0, 0, W, bg.height()), bg);
        QLinearGradient g(0, 0, 0, H);
        g.setColorAt(0.00, QColor(6, 7, 10, 70));
        g.setColorAt(0.26, QColor(6, 7, 10, 120));
        g.setColorAt(0.44, QColor(6, 7, 10, 245));
        g.setColorAt(1.00, QColor(6, 7, 10, 255));
        p.fillRect(QRect(0, 0, W, H), g);
    }

    // 标题
    QFont ft("Microsoft YaHei");
    ft.setPixelSize(88);
    ft.setBold(true);
    p.setFont(ft);
    p.setPen(QColor(240, 245, 250));
    p.drawText(QRect(0, 560, W, 110), Qt::AlignCenter, QStringLiteral("折线坦克"));

    ft.setPixelSize(24);
    ft.setBold(false);
    p.setFont(ft);
    p.setPen(QColor(120, 200, 255));
    p.drawText(QRect(0, 668, W, 32), Qt::AlignCenter, QStringLiteral("L I N E   T A N K S"));

    p.setPen(QColor(150, 158, 168));
    ft.setPixelSize(21);
    p.setFont(ft);
    p.drawText(QRect(0, 704, W, 32), Qt::AlignCenter,
               QStringLiteral("2v2 局域网迷雾坦克对战"));

    // 分隔线
    p.setPen(QPen(QColor(60, 140, 210, 170), 2));
    p.drawLine(300, 752, 500, 752);

    // 特性
    struct Item { const char *t; const char *d; };
    const Item items[] = {
        {"有限视野 · 真实迷雾", "只能看到自己与队友看得见的区域"},
        {"蓝条技能 · 战术博弈", "逐风 / 集中意念 / 战术监控 / 裁断"},
        {"2v2 局域网联机", "房主权威 · 约 60Hz 快照 · 断线托管"},
        {"即刻补位的人机", "人不够时一键加入，只用本队视野"},
    };
    int y = 796;
    ft.setPixelSize(25);
    ft.setBold(true);
    p.setFont(ft);
    for (const auto &it : items) {
        p.setPen(QColor(232, 238, 245));
        p.drawText(QRect(70, y, W - 140, 32), Qt::AlignLeft | Qt::AlignVCenter,
                   QString::fromUtf8(it.t));
        ft.setBold(false);
        ft.setPixelSize(19);
        p.setFont(ft);
        p.setPen(QColor(140, 150, 162));
        p.drawText(QRect(70, y + 32, W - 140, 28), Qt::AlignLeft | Qt::AlignVCenter,
                   QString::fromUtf8(it.d));
        ft.setBold(true);
        ft.setPixelSize(25);
        p.setFont(ft);
        y += 92;
    }

    // 底部
    p.setPen(QColor(90, 98, 108));
    ft.setPixelSize(18);
    ft.setBold(false);
    p.setFont(ft);
    p.drawText(QRect(0, H - 110, W, 24), Qt::AlignCenter,
               QStringLiteral("Qt 6 · C++20 · 局域网联机"));
    p.drawText(QRect(0, H - 78, W, 24), Qt::AlignCenter,
               QStringLiteral("高级语言编程实训 2 · 大作业"));
    p.end();

    return poster.save(outPath);
}

} // namespace lt
