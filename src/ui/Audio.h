#pragma once

#include <QHash>
#include <QPointer>
#include <QString>
#include <QVector>

#include "core/Types.h"

class QAudioOutput;
class QSoundEffect;

namespace lt {

// 音效管理器：每个音效维护一组"声部"，轮流播放以支持重叠。
// 未初始化或静音时所有调用都是空操作，因此无音频设备的环境不会崩溃。
class Audio {
public:
    static Audio &get();

    bool init(const QString &assetDir);
    bool ready() const { return ready_; }
    int  loadedCount() const { return loaded_; }
    // 被解码器成功加载的声部数量（用于自检：证明 WAV 真的能被解码）
    int  readyVoices() const;

    void play(const QString &name, float vol = 1.0f);
    // 按距离衰减：listener 通常是本地坦克
    void playAt(const QString &name, Vec2 pos, Vec2 listener, float vol = 1.0f,
                float maxDist = 900.f);
    void setEngine(float volume);

    void setMusicOutput(QAudioOutput *output);
    void setMaster(float v);
    float master() const { return master_; }
    void toggleMute();
    bool muted() const { return muted_; }

private:
    Audio() = default;

    QHash<QString, QVector<QSoundEffect *>> pool_;
    QHash<QString, int> cursor_;
    QSoundEffect *engine_ = nullptr;
    QPointer<QAudioOutput> musicOutput_;
    float master_ = 0.85f;
    bool muted_ = false;
    bool ready_ = false;
    int loaded_ = 0;
};

} // namespace lt
