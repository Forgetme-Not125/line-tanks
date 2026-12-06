#pragma once

#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>

#include <functional>

#include "core/Bot.h"
#include "core/World.h"
#include "net/Net.h"
#include "ui/Assets.h"
#include "ui/GameView.h"

class QCheckBox;
class QCloseEvent;
class QComboBox;
class QFrame;
class QLabel;
class QPushButton;
class QSlider;

namespace lt {

// 三种运行模式：单机对 Bot / 房主 / 客户端
class GameWindow : public QWidget {
public:
    enum class Mode { LocalVsBots, Host, Client };

    explicit GameWindow(QWidget *parent = nullptr);
    ~GameWindow() override;

    bool initLocal(int botsPerTeam = 1, int level = 1, const MapData &map = MapData::arena());
    bool initHost(quint16 port, int botsPerTeam, int level, const QString &playerName,
                  const MapData &map = MapData::arena());
    bool initClient(const QString &host, quint16 port, const QString &playerName);

    Mode mode() const { return mode_; }
    quint16 hostPort() const { return host_.port(); }
    QString roomAddress() const { return roomAddress_; }
    World &world() { return world_; }
    GameView *view() { return view_; }
    bool isRunning() const { return running_; }

    void startMatch();
    void requestBots(int perTeam);
    void setCameraKick(bool enabled);
    std::function<void(bool)> onCameraKickChanged;

protected:
    void resizeEvent(QResizeEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void closeEvent(QCloseEvent *) override;

private:
    void onTick();
    void tickLocal(float dt);
    void tickHost(float dt);
    void tickClient(float dt);
    void configureMatch(const MapData &map, int botsPerTeam, int level);
    void showOverlay(const QString &title, const QString &detail, bool playAgain = false);
    void setPauseMenuVisible(bool visible);
    Input readMatchInput();

    World &curWorld() { return mode_ == Mode::Client ? client_.world : world_; }
    int   curLocal() const { return mode_ == Mode::Client ? client_.myTank : localId_; }
    void  notifySkillReady();

    Assets assets_;
    MapData matchMap_;
    World world_;                 // host / 本地模式的世界
    World *renderWorld_ = nullptr;
    GameClient client_;
    HostServer host_;
    BotManager bots_;
    GameView *view_ = nullptr;
    QFrame *overlay_ = nullptr;
    QLabel *overlayTitle_ = nullptr;
    QLabel *overlayDetail_ = nullptr;
    QPushButton *replay_ = nullptr;
    QWidget *roomControls_ = nullptr;
    QComboBox *roomEndpoints_ = nullptr;
    QFrame *pauseMenu_ = nullptr;
    QLabel *pauseTitle_ = nullptr;
    QPushButton *resume_ = nullptr;
    QSlider *volume_ = nullptr;
    QCheckBox *shake_ = nullptr;
    int botsPerTeam_ = 1;
    int level_ = 1;
    QString roomAddress_;
    bool connecting_ = false;
    bool connectionEnded_ = false;
    bool awaitingStart_ = false;
    bool confirmingExit_ = false;
    QTimer timer_;
    QElapsedTimer clock_;
    qint64 lastMs_ = 0;
    int localId_ = 0;
    int tick_ = 0;
    int snapAcc_ = 0;
    bool running_ = false;
    int prevCharges_[cfg::kSkillCount] = {-1, -1, -1, -1};
    bool announcedEnd_ = false;
    Mode mode_ = Mode::LocalVsBots;
};

// 离屏截图（--shot）
bool renderShot(const QString &outPath, const QString &assetDir, int warmupSecs,
                int width, int height, bool fogOn, const MapData &map = MapData::arena());

// 成果展示平台封面图（5:8 竖版，--poster）
bool renderPoster(const QString &outPath, const QString &assetDir);

} // namespace lt
