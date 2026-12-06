#pragma once

#include <QHash>
#include <QPixmap>
#include <QRect>
#include <QString>

namespace lt {

// 图集加载器：读 atlas.png + atlas.json。
// 找不到素材时返回占位色块，保证程序不会因为缺图崩溃。
class Assets {
public:
    bool load(const QString &dir);
    bool loaded() const { return !atlas_.isNull(); }

    QPixmap get(const QString &name) const;
    QPixmap industrial(const QString &name) const { return industrial_.value(name); }
    QPixmap skillIcon(const QString &name) const { return skillIcons_.value(name); }
    const QPixmap &healthPickup() const { return healthPickup_; }
    QPixmap frame(const QString &prefix, int index, int digits = 1) const;
    QPixmap seq(const QString &prefix, int frame) const {
        return get(QString("%1_%2").arg(prefix).arg(frame));
    }

    QSize sizeOf(const QString &name) const;

private:
    QPixmap atlas_;
    QPixmap healthPickup_;
    QHash<QString, QRect> frames_;
    QHash<QString, QPixmap> industrial_;
    QHash<QString, QPixmap> skillIcons_;
    mutable QHash<QString, QPixmap> cache_;
};

// 全局字体（offscreen 平台没有字体库，必须显式加载 TTF）
void ensureGameFont();

// 自动定位素材目录：从可执行文件所在目录逐级向上找被认可的素材目录名。
// 支持环境变量 LT_ASSETS 覆盖。找不到返回空字符串。
QString resolveAssetDir();

// 最近一次失败的说明（用于界面提示）
QString lastAssetError();

} // namespace lt
