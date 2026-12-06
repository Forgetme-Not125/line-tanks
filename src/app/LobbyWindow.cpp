#include "LobbyWindow.h"

#include "ui/Audio.h"

#include <QAudioOutput>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QFile>
#include <QFrame>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMediaPlayer>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QVBoxLayout>
#include <QUrl>
#include <utility>

namespace lt {
namespace {

const QString kDefaultMusic = QStringLiteral("die-for-you.mp3");
const QString kMusicPreference = QStringLiteral("background/music");
const QString kMusicOff = QStringLiteral("off");

const char *kStyle = R"(
QWidget#lobby { background: #171916; }
QWidget { color: #ebe8dd; font-family: "Microsoft YaHei"; font-size: 14px; }
QLabel { background: transparent; }
QLabel#title { color: #f3eee1; font-size: 40px; font-weight: bold; }
QLabel#subtitle, QLabel#muted { color: #b5b1a4; }
QLabel#section { color: #f3eee1; font-size: 18px; font-weight: bold; }
QLabel#briefTitle { color: #f3eee1; font-size: 15px; font-weight: bold; }
QLabel#skillName { color: #ecc68b; font-size: 13px; font-weight: bold; }
QLabel#skillDescription { color: #c7c3b7; font-size: 12px; }
QFrame#titleMark { background: #e5ad63; }
QFrame#rule { background: #49463b; }
QFrame#mapPane { background: #20221e; border: 1px solid #3e3d34; }
QLabel#mapPreview { background: #131512; border: 1px solid #3e3d34; }
QFrame#briefing { border-top: 1px solid #49463b; }
QPushButton { background: #282a25; border: 1px solid #545044; border-radius: 2px;
              min-height: 35px; padding: 0 12px; font-weight: bold; }
QPushButton#primary { color: #21190f; background: #e5ad63; border: 1px solid #e5ad63; min-height: 41px; }
QPushButton:hover, QPushButton:focus { border-color: #e5ad63; background: #36372e; }
QPushButton#primary:hover, QPushButton#primary:focus { background: #f0c27f; }
QLineEdit, QComboBox, QSpinBox { background: #141612; border: 1px solid #545044;
                                border-radius: 2px; padding: 4px 8px; min-height: 24px; }
QLineEdit:focus, QComboBox:focus, QSpinBox:focus { border-color: #e5ad63; }
QComboBox QAbstractItemView { background: #22241f; selection-background-color: #5a482f; }
QCheckBox { color: #d1cbbc; }
QSlider::groove:horizontal { height: 3px; background: #4f4c3e; }
QSlider::handle:horizontal { width: 10px; background: #e5ad63; margin: -5px 0; }
)";

void drawMap(QLabel *label, const MapData &map)
{
    Assets art;
    const QString assetDir = resolveAssetDir();
    const bool hasArt = !assetDir.isEmpty() && art.load(assetDir);
    QPixmap image(760, 438);
    image.fill(QColor(19, 21, 18));
    QPainter p(&image);
    constexpr int tile = 15;
    const int x0 = (image.width() - map.w * tile) / 2;
    const int y0 = (image.height() - map.h * tile) / 2;
    for (int y = 0; y < map.h; ++y) {
        for (int x = 0; x < map.w; ++x) {
            QColor tone;
            QString sprite;
            switch (map.at(x, y)) {
            case Tile::Metal:
                tone = QColor(93, 125, 127, 100);
                sprite = QStringLiteral("tiles/wall_metal_0");
                break;
            case Tile::Brick:
                tone = QColor(181, 121, 67, 115);
                sprite = QStringLiteral("tiles/wall_brick_0");
                break;
            case Tile::Grass:
                tone = QColor(95, 119, 57, 75);
                sprite = QStringLiteral("tiles/grass_00");
                break;
            case Tile::Water:
                tone = QColor(54, 118, 151, 110);
                sprite = QStringLiteral("tiles/water_0");
                break;
            case Tile::Border:
                tone = QColor(101, 104, 91, 80);
                sprite = QStringLiteral("tiles/border_0");
                break;
            default:
                tone = QColor(32, 34, 28, 36);
                sprite = QStringLiteral("tiles/floor_a_0");
                break;
            }
            const QRect target(x0 + x * tile, y0 + y * tile, tile, tile);
            if (hasArt) {
                const QPixmap texture = art.get(sprite);
                p.drawPixmap(target, texture);
                p.fillRect(target, tone);
            } else {
                tone.setAlpha(255);
                p.fillRect(target.adjusted(0, 0, -1, -1), tone);
            }
        }
    }
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor(13, 17, 15), 2));
    for (int team = 0; team < 2; ++team) {
        p.setBrush(team == 0 ? QColor(112, 200, 255) : QColor(255, 136, 114));
        for (Vec2 spawn : map.spawns[team])
            p.drawEllipse(QPointF(x0 + spawn.x * tile / cfg::kTile, y0 + spawn.y * tile / cfg::kTile), 7, 7);
    }
    p.end();
    label->setPixmap(image.scaled(label->size() - QSize(4, 4), Qt::KeepAspectRatio, Qt::SmoothTransformation));
}

QFrame *makeBriefing(QWidget *parent)
{
    auto *briefing = new QFrame(parent);
    briefing->setObjectName("briefing");
    auto *layout = new QVBoxLayout(briefing);
    layout->setContentsMargins(0, 12, 0, 2);
    layout->setSpacing(5);

    auto *title = new QLabel(QStringLiteral("开战简报"), briefing);
    title->setObjectName("briefTitle");
    layout->addWidget(title);
    auto *goal = new QLabel(QStringLiteral("先取得 %1 次击毁，或在 %2 分钟结束时领先。\n"
                                           "平分时比较全队剩余装甲。")
                                .arg(cfg::kScoreToWin).arg(int(cfg::kMatchTime / 60.f)), briefing);
    goal->setObjectName("skillDescription");
    goal->setWordWrap(true);
    layout->addWidget(goal);

    auto *skills = new QGridLayout;
    skills->setHorizontalSpacing(12);
    skills->setVerticalSpacing(7);
    skills->setColumnStretch(0, 1);
    skills->setColumnStretch(1, 1);
    for (int i = 0; i < cfg::kSkillCount; ++i) {
        const auto &skill = cfg::skill(i);
        auto *entry = new QVBoxLayout;
        entry->setSpacing(2);
        auto *name = new QLabel(QStringLiteral("%1  %2").arg(QString::fromLatin1(skill.key),
                                                            QString::fromUtf8(skill.name)), briefing);
        name->setObjectName("skillName");
        entry->addWidget(name);
        const auto lines = QString::fromUtf8(skill.description).split(QLatin1Char('\n'));
        for (const QString &line : lines) {
            auto *description = new QLabel(line, briefing);
            description->setObjectName("skillDescription");
            entry->addWidget(description);
        }
        skills->addLayout(entry, i / 2, i % 2);
    }
    layout->addLayout(skills);
    return briefing;
}

} // namespace

LobbyWindow::LobbyWindow()
{
    ensureGameFont();
    setObjectName("lobby");
    setWindowTitle(QStringLiteral("折线坦克 · 大厅"));
    setMinimumSize(960, 590);
    resize(1010, 626);
    setStyleSheet(QString::fromUtf8(kStyle));
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(26, 19, 26, 17);
    root->setSpacing(13);

    auto *title = new QLabel(QStringLiteral("折线坦克"), this);
    title->setObjectName("title");
    auto *subtitle = new QLabel(QStringLiteral("2v2 局域网坦克对战"), this);
    subtitle->setObjectName("subtitle");
    auto *heading = new QVBoxLayout;
    heading->setSpacing(0);
    heading->addWidget(title);
    heading->addWidget(subtitle);
    auto *masthead = new QHBoxLayout;
    masthead->setSpacing(13);
    auto *titleMark = new QFrame(this);
    titleMark->setObjectName("titleMark");
    titleMark->setFixedSize(4, 48);
    masthead->addWidget(titleMark, 0, Qt::AlignVCenter);
    masthead->addLayout(heading, 1);
    root->addLayout(masthead);

    auto *columns = new QHBoxLayout;
    columns->setSpacing(21);
    root->addLayout(columns, 1);

    auto *field = new QFrame(this);
    field->setObjectName("mapPane");
    auto *fieldLayout = new QVBoxLayout(field);
    fieldLayout->setContentsMargins(14, 13, 14, 13);
    fieldLayout->setSpacing(9);
    auto *mapLabel = new QLabel(QStringLiteral("对战地图"), field);
    mapLabel->setObjectName("section");
    auto *mapRow = new QHBoxLayout;
    mapRow->addWidget(mapLabel);
    mapRow->addStretch();
    map_ = new QComboBox(field);
    map_->addItem(QStringLiteral("废弃中转站"));
    map_->addItem(QStringLiteral("经典竞技场"));
    mapRow->addWidget(map_);
    fieldLayout->addLayout(mapRow);

    auto *preview = new QLabel(field);
    preview->setObjectName("mapPreview");
    preview->setAlignment(Qt::AlignCenter);
    preview->setFixedSize(492, 284);
    fieldLayout->addWidget(preview, 0, Qt::AlignHCenter);
    auto *legend = new QLabel(QStringLiteral(
        "<span style='color:#70c8ff'>●</span> 蓝队出生点"
        "&nbsp;&nbsp;&nbsp;&nbsp;<span style='color:#ff8872'>●</span> 红队出生点"), field);
    legend->setObjectName("muted");
    fieldLayout->addWidget(legend);
    auto *mapHint = new QLabel(field);
    mapHint->setObjectName("muted");
    mapHint->setWordWrap(true);
    fieldLayout->addWidget(mapHint);
    connect(map_, &QComboBox::currentIndexChanged, this, [this, preview, mapHint](int index) {
        drawMap(preview, selectedMap());
        mapHint->setText(index == 0 ? QStringLiteral("从装卸区正面推进，或经维修通道绕侧。砖墙轰开后可形成捷径。")
                                    : QStringLiteral("从两翼绕开中央草丛，并用「%1」扩大视野。")
                                          .arg(QString::fromUtf8(cfg::skill(cfg::SK_Camera).name)));
    });
    drawMap(preview, selectedMap());
    mapHint->setText(QStringLiteral("从装卸区正面推进，或经维修通道绕侧。砖墙轰开后可形成捷径。"));

    auto *settings = new QHBoxLayout;
    settings->addWidget(new QLabel(QStringLiteral("每队电脑"), field));
    bots_ = new QSpinBox(field);
    bots_->setRange(0, 2);
    bots_->setValue(2);
    bots_->setToolTip(QStringLiteral("每队最多两个位置。联机玩家可以接替电脑。"));
    settings->addWidget(bots_, 1);
    settings->addSpacing(10);
    settings->addWidget(new QLabel(QStringLiteral("难度"), field));
    difficulty_ = new QComboBox(field);
    difficulty_->addItems({QStringLiteral("入门"), QStringLiteral("标准"), QStringLiteral("进阶")});
    difficulty_->setCurrentIndex(1);
    settings->addWidget(difficulty_, 1);
    fieldLayout->addLayout(settings);
    fieldLayout->addStretch(1);
    columns->addWidget(field, 1);

    auto *divider = new QFrame(this);
    divider->setObjectName("rule");
    divider->setFixedWidth(1);
    columns->addWidget(divider);

    auto *play = new QFrame(this);
    auto *playLayout = new QVBoxLayout(play);
    playLayout->setContentsMargins(0, 5, 0, 0);
    playLayout->setSpacing(8);
    auto *playLabel = new QLabel(QStringLiteral("开始游戏"), play);
    playLabel->setObjectName("section");
    playLayout->addWidget(playLabel);

    auto *solo = new QPushButton(QStringLiteral("单机练习"), play);
    solo->setObjectName("primary");
    playLayout->addWidget(solo);
    auto *hostRow = new QHBoxLayout;
    nickname_ = new QLineEdit(play);
    nickname_->setPlaceholderText(QStringLiteral("昵称（可选）"));
    nickname_->setMaxLength(24);
    auto *host = new QPushButton(QStringLiteral("创建房间"), play);
    hostRow->addWidget(nickname_, 1);
    hostRow->addWidget(host);
    playLayout->addLayout(hostRow);

    auto *joinRow = new QHBoxLayout;
    address_ = new QLineEdit(play);
    address_->setMaxLength(128);
    address_->setPlaceholderText(QStringLiteral("粘贴房主 IP:端口"));
    auto *join = new QPushButton(QStringLiteral("加入房间"), play);
    joinRow->addWidget(address_, 1);
    joinRow->addWidget(join);
    playLayout->addLayout(joinRow);

    status_ = new QLabel(play);
    status_->setTextFormat(Qt::PlainText);
    status_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    status_->setWordWrap(true);
    status_->setMinimumHeight(28);
    playLayout->addWidget(status_);
    setStatus(QStringLiteral("队友在同一局域网时，可通过房间地址加入。"));
    copy_ = new QPushButton(QStringLiteral("复制房间地址"), play);
    copy_->hide();
    playLayout->addWidget(copy_);
    playLayout->addWidget(makeBriefing(play));
    playLayout->addStretch(1);
    columns->addWidget(play, 1);

    auto *footerRule = new QFrame(this);
    footerRule->setObjectName("rule");
    footerRule->setFixedHeight(1);
    root->addWidget(footerRule);
    auto *footer = new QHBoxLayout;
    footer->setSpacing(10);
    auto *controls = new QLabel(QStringLiteral("WASD 移动  ·  鼠标瞄准  ·  左键或空格开火"), this);
    controls->setObjectName("muted");
    footer->addWidget(controls);
    footer->addStretch();

    auto *music = new QComboBox(this);
    music->setObjectName("lobbyMusic");
    music->setAccessibleName(QStringLiteral("大厅音乐"));
    music->addItem(QStringLiteral("关闭"), kMusicOff);
    const QString assetDir = resolveAssetDir();
    const QString musicDir = assetDir.isEmpty() ? QString() : assetDir + "/music/";
    if (!musicDir.isEmpty() && QFile::exists(musicDir + kDefaultMusic))
        music->addItem(QStringLiteral("Die For You"), kDefaultMusic);
    const std::pair<const char *, const char *> tracks[] = {
        {"Dark Things Loop", "dark-things.mp3"},
        {"Main Menu Music", "main-menu.mp3"},
    };
    for (const auto &[title, file] : tracks) {
        const QString name = QString::fromLatin1(file);
        if (!musicDir.isEmpty() && QFile::exists(musicDir + name))
            music->addItem(QString::fromLatin1(title), name);
    }
    music->setEnabled(music->count() > 1);
    footer->addWidget(new QLabel(QStringLiteral("大厅音乐"), this));
    footer->addWidget(music);

    musicPlayer_ = new QMediaPlayer(this);
    auto *musicOutput = new QAudioOutput(this);
    musicPlayer_->setAudioOutput(musicOutput);
    musicPlayer_->setLoops(QMediaPlayer::Infinite);
    Audio::get().setMusicOutput(musicOutput);
    connect(musicPlayer_, &QMediaPlayer::errorOccurred, this, [this](QMediaPlayer::Error error, const QString &) {
        if (error != QMediaPlayer::NoError && !active_)
            setStatus(QStringLiteral("这首背景音乐无法播放，请试试另一首。"), true);
    });
    auto applyMusic = [this, musicDir](const QString &file) {
        if (file == kMusicOff) {
            musicPlayer_->setSource(QUrl());
            return;
        }
        musicPlayer_->setSource(QUrl::fromLocalFile(musicDir + file));
        if (!active_) musicPlayer_->play();
    };
    QSettings preferences(QSettings::IniFormat, QSettings::UserScope,
                          QStringLiteral("Line Tanks"), QStringLiteral("Line Tanks"));
    const QString savedMusic = preferences.value(kMusicPreference, kDefaultMusic).toString();
    int selectedTrack = music->findData(savedMusic);
    if (selectedTrack < 0) selectedTrack = music->findData(kDefaultMusic);
    music->setCurrentIndex(qMax(0, selectedTrack));
    applyMusic(music->currentData().toString());
    connect(music, &QComboBox::currentIndexChanged, this, [music, applyMusic](int) {
        const QString file = music->currentData().toString();
        QSettings settings(QSettings::IniFormat, QSettings::UserScope,
                           QStringLiteral("Line Tanks"), QStringLiteral("Line Tanks"));
        settings.setValue(kMusicPreference, file);
        applyMusic(file);
    });

    footer->addWidget(new QLabel(QStringLiteral("音量"), this));
    volume_ = new QSlider(Qt::Horizontal, this);
    volume_->setRange(0, 100);
    volume_->setValue(int(Audio::get().master() * 100.f + .5f));
    volume_->setFixedWidth(82);
    volume_->setAccessibleName(QStringLiteral("总音量"));
    footer->addWidget(volume_);
    shake_ = new QCheckBox(QStringLiteral("画面震动"), this);
    shake_->setChecked(true);
    footer->addWidget(shake_);
    root->addLayout(footer);

    connect(solo, &QPushButton::clicked, this, [this]() { doSolo(); });
    connect(host, &QPushButton::clicked, this, [this]() { doHost(); });
    connect(join, &QPushButton::clicked, this, [this]() { doJoin(); });
    connect(address_, &QLineEdit::returnPressed, this, [this]() { doJoin(); });
    connect(volume_, &QSlider::valueChanged, this, [](int v) { Audio::get().setMaster(v / 100.f); });
    connect(shake_, &QCheckBox::toggled, this, [this](bool v) {
        if (active_) active_->setCameraKick(v);
    });
    connect(copy_, &QPushButton::clicked, this, [this]() {
        if (!active_) return;
        const QString endpoint = active_->roomAddress();
        QGuiApplication::clipboard()->setText(endpoint);
        setStatus(QStringLiteral("已复制 %1").arg(endpoint));
    });
}

MapData LobbyWindow::selectedMap() const
{
    return map_->currentIndex() == 0 ? MapData::depot() : MapData::arena();
}

QString LobbyWindow::playerName() const
{
    return nickname_->text().trimmed().isEmpty() ? QStringLiteral("坦克手") : nickname_->text().trimmed();
}

void LobbyWindow::setStatus(const QString &text, bool error)
{
    status_->setStyleSheet(error ? "color: #ffac92;" : "color: #c1baaa;");
    status_->setText(text);
}

void LobbyWindow::doSolo()
{
    if (active_) { active_->activateWindow(); return; }
    Audio::get().play("ui_click", 0.6f);
    auto *game = new GameWindow;
    game->initLocal(bots_->value(), difficulty_->currentIndex(), selectedMap());
    openGame(game);
}

void LobbyWindow::doHost()
{
    if (active_) { active_->activateWindow(); return; }
    Audio::get().play("ui_click", 0.6f);
    auto *game = new GameWindow;
    if (!game->initHost(cfg::kDefaultPort, bots_->value(), difficulty_->currentIndex(), playerName(),
                        selectedMap())) {
        delete game;
        setStatus(QStringLiteral("创建房间失败，无法监听网络端口。"), true);
        return;
    }
    copy_->show();
    setStatus(QStringLiteral("已创建房间，可在房主窗口选择网卡地址。"));
    openGame(game);
}

void LobbyWindow::doJoin()
{
    if (active_) { active_->activateWindow(); return; }
    const QString endpoint = address_->text().trimmed();
    QString host = endpoint;
    quint16 port = cfg::kDefaultPort;
    if (endpoint.count(':') == 1) {
        host = endpoint.section(':', 0, 0).trimmed();
        bool ok = false;
        port = endpoint.section(':', 1, 1).trimmed().toUShort(&ok);
        if (!ok || port == 0) {
            setStatus(QStringLiteral("请输入 1 到 65535 之间的端口。"), true);
            return;
        }
    }
    if (host.isEmpty()) {
        setStatus(QStringLiteral("请输入房主发给你的房间地址。"), true);
        address_->setFocus();
        return;
    }
    Audio::get().play("ui_click", 0.6f);
    auto *game = new GameWindow;
    if (!game->initClient(host, port, playerName())) {
        delete game;
        setStatus(QStringLiteral("无法加入房间，请核对房主地址。"), true);
        return;
    }
    setStatus(QStringLiteral("房间地址  %1").arg(endpoint));
    openGame(game);
}

void LobbyWindow::openGame(GameWindow *game)
{
    active_ = game;
    musicPlayer_->pause();
    game->setAttribute(Qt::WA_DeleteOnClose);
    game->setCameraKick(shake_->isChecked());
    game->onCameraKickChanged = [checkbox = QPointer<QCheckBox>(shake_)](bool enabled) {
        if (checkbox) checkbox->setChecked(enabled);
    };
    connect(game, &QObject::destroyed, this, [this]() {
        const QSignalBlocker block(volume_);
        volume_->setValue(int(Audio::get().master() * 100.f + .5f));
        copy_->hide();
        setStatus(QStringLiteral("队友在同一局域网时，可通过房间地址加入。"));
        if (isVisible() && !musicPlayer_->source().isEmpty()) musicPlayer_->play();
        activateWindow();
    });
    game->show();
    game->raise();
    game->activateWindow();
    if (game->mode() == GameWindow::Mode::LocalVsBots) game->view()->setFocus();
}

} // namespace lt
