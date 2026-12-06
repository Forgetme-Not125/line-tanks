#include "Audio.h"

#include <QAudioOutput>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSoundEffect>
#include <QUrl>

#include <cstdio>

namespace lt {

namespace {

constexpr float kMusicGain = 0.26f;

struct Def {
    const char *name;
    int voices;      // 同时可叠几层
};

// 声部数量按"一秒内可能触发几次"来定
const Def kDefs[] = {
    {"fire", 6},
    {"explode_small", 4},
    {"explode_big", 3},
    {"hit", 5},
    {"brick_hit", 3},
    {"ricochet", 3},
    {"dash", 3},
    {"shield_on", 3},
    {"shield_block", 3},
    {"wall_place", 3},
    {"wall_break", 3},
    {"camera_place", 3},
    {"camera_kill", 3},
    {"tank_die", 2},
    {"respawn", 2},
    {"radar", 2},
    {"skill_ready", 2},
    {"low_mana", 2},
    {"ui_click", 3},
    {"match_start", 1},
    {"victory", 1},
    {"defeat", 1},
};

} // namespace

Audio &Audio::get()
{
    static Audio a;
    return a;
}

bool Audio::init(const QString &assetDir)
{
    if (ready_) return true;
    if (assetDir.isEmpty()) return false;

    const QString dir = assetDir + "/audio";
    if (!QDir(dir).exists()) {
        std::fprintf(stderr, "[audio] 找不到音效目录：%s\n",
                     dir.toLocal8Bit().constData());
        return false;
    }

    QCoreApplication *app = QCoreApplication::instance();

    for (const auto &d : kDefs) {
        const QString file = QString::fromLatin1(d.name) + ".wav";
        QString path = dir + "/industrial/" + file;
        if (!QFile::exists(path)) path = dir + "/" + file;
        if (!QFile::exists(path)) {
            std::fprintf(stderr, "[audio] 缺少 %s\n", path.toLocal8Bit().constData());
            continue;
        }
        QVector<QSoundEffect *> voices;
        voices.reserve(d.voices);
        for (int i = 0; i < d.voices; ++i) {
            auto *fx = new QSoundEffect(app);   // 交给 Qt 管理生命周期
            fx->setSource(QUrl::fromLocalFile(path));
            fx->setLoopCount(1);
            fx->setVolume(0.0);
            voices.push_back(fx);
        }
        pool_.insert(QString::fromLatin1(d.name), voices);
        cursor_.insert(QString::fromLatin1(d.name), 0);
        ++loaded_;
    }

    const QString enginePath = dir + "/industrial/engine.wav";
    if (QFile::exists(enginePath)) {
        engine_ = new QSoundEffect(app);
        engine_->setSource(QUrl::fromLocalFile(enginePath));
        engine_->setLoopCount(QSoundEffect::Infinite);
        ++loaded_;
    }
    ready_ = loaded_ > 0;
    std::fprintf(stderr, "[audio] Loaded %d sound effects\n", loaded_);
    return ready_;
}

void Audio::play(const QString &name, float vol)
{
    if (!ready_ || muted_) return;
    auto it = pool_.find(name);
    if (it == pool_.end() || it.value().isEmpty()) return;

    float v = master_ * vol;
    if (v <= 0.001f) return;
    if (v > 1.f) v = 1.f;

    int &idx = cursor_[name];
    QSoundEffect *fx = it.value()[idx % it.value().size()];
    idx = (idx + 1) % it.value().size();

    fx->setVolume(v);
    if (fx->isPlaying()) fx->stop();
    fx->play();
}

int Audio::readyVoices() const
{
    int n = engine_ && engine_->status() == QSoundEffect::Ready ? 1 : 0;
    for (auto it = pool_.constBegin(); it != pool_.constEnd(); ++it)
        for (auto *fx : it.value())
            if (fx->status() == QSoundEffect::Ready) ++n;
    return n;
}

void Audio::setMusicOutput(QAudioOutput *output)
{
    musicOutput_ = output;
    if (!output) return;
    output->setVolume(kMusicGain * master_);
    output->setMuted(muted_);
}

void Audio::setMaster(float v)
{
    master_ = clampf(v, 0.f, 1.f);
    if (musicOutput_) musicOutput_->setVolume(kMusicGain * master_);
}

void Audio::toggleMute()
{
    muted_ = !muted_;
    if (musicOutput_) musicOutput_->setMuted(muted_);
    if (!muted_) return;
    setEngine(0.f);
    for (const auto &voices : pool_)
        for (auto *fx : voices) fx->stop();
}

void Audio::setEngine(float volume)
{
    if (!engine_) return;
    if (muted_ || master_ <= 0.f || volume <= 0.f) {
        if (engine_->isPlaying()) engine_->stop();
        return;
    }
    engine_->setVolume(master_ * volume);
    if (!engine_->isPlaying() && engine_->status() == QSoundEffect::Ready)
        engine_->play();
}

void Audio::playAt(const QString &name, Vec2 pos, Vec2 listener, float vol, float maxDist)
{
    if (!ready_ || muted_) return;
    float d = (pos - listener).len();
    if (d > maxDist) return;
    float k = 1.f - d / maxDist;      // 线性
    k = k * k;                        // 平方衰减，近处更突出
    if (k < 0.03f) return;
    play(name, vol * k);
}

} // namespace lt
