#include "Assets.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>

namespace lt {

namespace {
QString g_lastError;

// 素材目录可能叫这些名字（工程自带、旧路径、仓库重命名后的目录）
const char *kDirNames[] = {"assets", "04_兜底素材", "fallback_assets", "art", "resource"};
} // namespace

QString lastAssetError() { return g_lastError; }

QString resolveAssetDir()
{
    auto usable = [](const QString &p) {
        return QFile::exists(p + "/atlas.json") && QFile::exists(p + "/atlas.png");
    };

    // 1) 环境变量覆盖
    QString env = qEnvironmentVariable("LT_ASSETS");
    if (!env.isEmpty() && usable(env)) return env;

    // 2) 从可执行文件目录逐级向上找（兼容 Qt Creator 的 build/xxx/debug 深层目录）
    QDir d(QCoreApplication::applicationDirPath());
    QStringList tried;
    for (int level = 0; level < 8; ++level) {
        for (const char *n : kDirNames) {
            QString p = QDir::cleanPath(d.absoluteFilePath(QString::fromLatin1(n)));
            if (usable(p)) return p;
            tried << p;
        }
        if (!d.cdUp()) break;
    }

    // 3) 工作目录兜底
    for (const char *n : kDirNames) {
        QString p = QDir::cleanPath(QDir::current().absoluteFilePath(QString::fromLatin1(n)));
        if (usable(p)) return p;
    }

    g_lastError = QStringLiteral("找不到素材目录（需要包含 atlas.json 与 atlas.png）。已尝试：\n")
                  + QStringList(tried.mid(0, 6)).join("\n") + QStringLiteral("\n…\n"
                    "解决办法：把 assets 目录放到工程根目录，或设置环境变量 LT_ASSETS 指向它。");
    return QString();
}

bool Assets::load(const QString &dir)
{
    QFile jf(dir + "/atlas.json");
    if (!jf.open(QIODevice::ReadOnly)) {
        g_lastError = QStringLiteral("无法打开 ") + dir + "/atlas.json";
        return false;
    }
    QJsonParseError err{};
    auto doc = QJsonDocument::fromJson(jf.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        g_lastError = QStringLiteral("atlas.json 解析失败：") + err.errorString();
        return false;
    }

    QJsonObject root = doc.object();
    QJsonObject fr = root.value("frames").toObject();
    frames_.clear();
    cache_.clear();
    for (auto it = fr.begin(); it != fr.end(); ++it) {
        QJsonObject o = it.value().toObject();
        frames_.insert(it.key(), QRect(o.value("x").toInt(), o.value("y").toInt(),
                                       o.value("w").toInt(), o.value("h").toInt()));
    }

    QImage img(dir + "/atlas.png");
    if (img.isNull()) {
        g_lastError = QStringLiteral("无法加载 ") + dir + "/atlas.png（可能是图片插件缺失）";
        return false;
    }
    if (frames_.isEmpty()) {
        g_lastError = QStringLiteral("atlas.json 里没有任何帧数据");
        return false;
    }
    atlas_ = QPixmap::fromImage(img);
    healthPickup_ = QPixmap(dir + "/health-pickup.png");
    industrial_.clear();
    for (const QString &name : {QStringLiteral("hull_blue"), QStringLiteral("hull_red"),
                               QStringLiteral("turret_blue"), QStringLiteral("turret_red"),
                               QStringLiteral("cargo"), QStringLiteral("tracks")}) {
        QPixmap sprite(dir + "/industrial/" + name + ".png");
        if (!sprite.isNull()) industrial_.insert(name, sprite);
    }
    skillIcons_.clear();
    for (const QString &name : {QStringLiteral("dash"), QStringLiteral("shield"),
                               QStringLiteral("camera"), QStringLiteral("wall")}) {
        QPixmap icon(dir + "/skill-icons/" + name + ".png");
        if (!icon.isNull()) skillIcons_.insert(name, icon);
    }
    return true;
}

QPixmap Assets::get(const QString &name) const
{
    auto c = cache_.constFind(name);
    if (c != cache_.constEnd()) return c.value();
    auto f = frames_.constFind(name);
    if (f == frames_.constEnd() || atlas_.isNull()) {
        QPixmap ph(16, 16);
        ph.fill(QColor(255, 0, 255, 160));
        return ph;
    }
    QPixmap px = atlas_.copy(f.value());
    cache_.insert(name, px);
    return px;
}

QPixmap Assets::frame(const QString &prefix, int index, int digits) const
{
    QString n = QString("%1_%2").arg(prefix).arg(index, digits, 10, QChar('0'));
    return get(n);
}

QSize Assets::sizeOf(const QString &name) const
{
    auto f = frames_.constFind(name);
    return f == frames_.constEnd() ? QSize(0, 0) : f.value().size();
}

void ensureGameFont()
{
    static bool done = false;
    if (done) return;
    done = true;
    // offscreen 平台没有系统字体库，必须显式注册
    const char *cands[] = {
        "C:/Windows/Fonts/msyh.ttc",
        "C:/Windows/Fonts/msyhl.ttc",
        "C:/Windows/Fonts/simhei.ttf",
        "C:/Windows/Fonts/Deng.ttf",
        "C:/Windows/Fonts/arial.ttf",
    };
    for (const char *p : cands) {
        if (QFile::exists(QString::fromLatin1(p))) {
            int id = QFontDatabase::addApplicationFont(QString::fromLatin1(p));
            if (id >= 0) return;
        }
    }
}

} // namespace lt
