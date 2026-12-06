#pragma once

#include <QColor>
#include <QElapsedTimer>
#include <QPointF>
#include <QSet>
#include <QWidget>
#include <vector>

#include "core/Types.h"
#include "core/World.h"
#include "ui/Assets.h"

namespace lt {

// 世界坐标 -> 屏幕坐标
struct Camera {
    Vec2 center;
    Vec2 anchor;                // 跟随坦克或出生点的世界坐标
    float zoom = 1.f;
    int followedTank = -1;
    QPointF toScreen(Vec2 w) const {
        return QPointF((w.x - center.x) * zoom, (w.y - center.y) * zoom);
    }
};

// 特效池
class FxSystem {
public:
    enum Kind {
        ExplodeSmall, ExplodeMid, ExplodeBig, Muzzle, Impact,
        Shield, Dash, WallRise, WallBreak, Smoke, Spawn, Radar, HitSpark, BrickDust
    };

    void spawn(Kind k, Vec2 pos, int team, float dur, int extra = -1);
    void update(float dt);
    void clear() { items_.clear(); }
    void draw(QPainter &p, const Assets &assets, const World &world, int team, bool showFog) const;
    float strength(Kind kind, int tankId) const;

private:
    struct Item {
        Kind kind;
        Vec2 pos;
        int team;
        float t;
        float dur;
        int extra;
    };
    std::vector<Item> items_;
};

// 迷雾记忆：0 未见 / 1 见过 / 2 当前可见
struct FogState {
    std::vector<uint8_t> seen;
    void ensure(size_t n) {
        if (seen.size() != n) seen.assign(n, 0);
    }
    void clear() { std::fill(seen.begin(), seen.end(), 0); }
};

// 渲染配置
struct RenderOpts {
    int width = 1280;
    int height = 720;
    float zoom = 1.f;
    bool showHud = true;
    bool showFog = true;
    QPointF shake;
    QString notice;
    float damageFlash = 0.f;
    bool showControls = false;
};

// 纯绘制：不依赖窗口，便于 --shot 离屏出图
void renderScene(QPainter &p, const World &w, const Assets &assets, int localTank,
                 const RenderOpts &opts, float time, FxSystem *fx, FogState *fog);

// 相机跟随（渲染与鼠标拾取共用）
Camera makeCamera(const World &w, int localTank, const RenderOpts &opts);

// 交互式视图
class GameView : public QWidget {
public:
    explicit GameView(QWidget *parent = nullptr);

    void setAssets(Assets *a) { assets_ = a; }
    void setWorld(World *w) { world_ = w; }
    void setLocalTank(int id) { local_ = id; }
    void setShowFog(bool v) { opts_.showFog = v; }
    void setZoom(float z) { opts_.zoom = z; }
    void setCameraKick(bool enabled) { cameraKick_ = enabled; }
    void setAssetError(const QString &msg) { assetError_ = msg; }
    int  localTank() const { return local_; }

    FxSystem &fx() { return fx_; }
    void feedEvents();

    Input currentInput() const;
    bool  anyKeyDown() const;
    int   takeSkill() { int s = pendingSkill_; pendingSkill_ = -1; return s; }

    void frameTick(float dt);
    void resetPresentation();
    void reportSkill(int skill);

protected:
    void paintEvent(QPaintEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void keyReleaseEvent(QKeyEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void focusOutEvent(QFocusEvent *) override;

private:
    Assets *assets_ = nullptr;
    World *world_ = nullptr;
    int local_ = 0;
    RenderOpts opts_;
    FxSystem fx_;
    FogState fog_;
    QSet<int> keys_;
    QPointF mouse_;
    bool mouseDown_ = false;
    int pendingSkill_ = -1;
    QString assetError_;
    float time_ = 0.f;
    bool cameraKick_ = true;
    float shakeT_ = 0.f;
    float damageT_ = 0.f;
    float noticeT_ = 0.f;
};

} // namespace lt
