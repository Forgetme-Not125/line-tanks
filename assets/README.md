# 折线坦克 · 备用素材包（程序化生成）

本页记录原版程序生成素材。新版坦克、货箱与混音的来源见 [外部素材](THIRD_PARTY.md)。

- 风格：2D 俯视 · 灰色工业主题 · 像素风
- 主色：中性灰混凝土 + 苔藓绿植被 + 四色队伍（红/蓝/黄/绿）
- 生成脚本：`D:\ds\tools\gen_assets\`（纯 Python 标准库，零依赖）

---

## 一、目录结构

```
fallback_assets/
├─ atlas.png            全量图集（2048×1042，395 帧）
├─ atlas.json           帧索引：名字 → {x,y,w,h}
├─ png/                 单帧 PNG（按类别分目录）
│  ├─ tiles/            地形瓦片与装饰叠加层
│  ├─ tanks/            车体 / 炮塔 / 残骸 / 出生光圈
│  ├─ projectiles/      炮弹
│  ├─ fx/               爆炸、护盾、烟雾、摄像头、雷达…
│  ├─ ui/               UI 与技能图标
│  ├─ fog/              迷雾与视野遮罩
│  └─ sheets/           精灵表（坦克用）
└─ preview/             预览图与合成示例
   ├─ mock_1x.png       模拟战斗画面（1 倍）
   ├─ mock_2x.png       模拟战斗画面（2 倍）← 先看这张
   ├─ all_tiles.png / all_tanks.png / all_fx.png / all_ui.png
   ├─ ui_icons.png      10 个技能图标
   └─ fx_explosion.png  爆炸序列
```

## 二、规格与锚点（重要）

| 类别 | 画布 | 锚点 | 说明 |
|---|---|---|---|
| 地形瓦片 | **32×32** | 左上 | 严格网格对齐，裂纹与藤蔓做了环绕处理，可无缝平铺 |
| 车体 / 炮塔 | **73×73** | **(36,36) 正中** | 8 方向；炮口位于 (36,10) |
| 炮弹 | 16×16 | (8,8) 正中 | **弹头朝 +x**，按飞行角度旋转用 |
| 爆炸 | 32 / 64 / 96 | 中心 | 小 6 帧 / 中 8 帧 / 大 10 帧 |
| 护盾 | 84×84 | 中心 | 8 帧脉冲 |
| 雷达脉冲 | 200×200 | 中心 | 8 帧扩散 |
| 摄像头 | 32×32 | 左上 | 部署 4 帧 / 待机 2 帧 / 损毁 2 帧 |
| 视野渐变遮罩 | 256×256 | 中心 | 中心不透明白 → 边缘全透明 |
| 迷雾 | 32×32 | 左上 | 黑色 / 记忆层 / 带噪声三种 |
| 技能图标 | 64×64 | 左上 | 10 个 |
| 血条蓝条 | 16×16 | 左上 | 九宫格，边角 3px |
| 面板 | 24×24 | 左上 | 九宫格，边角 6px |

### 坦克方向约定

`tank_body_<team>_d<0..7>_f<0..1>`：**d0 = 车头朝上**，d 每加 1 顺时针旋转 45°。
车体与炮塔**独立**旋转：车体跟移动方向，炮塔跟瞄准方向，绘制时都以 (36,36) 对齐叠放。

```
dir:   0    1    2    3    4    5    6    7
angle: 0°  45°  90° 135° 180° 225° 270° 315°（顺时针）
```

### 坦克精灵表

- `sheets/SHEET_tank_body_<team>.png`：8 列（方向）× 2 行（履带帧），每格 73×73
- `sheets/SHEET_tank_turret_<team>.png`：8 列（方向），每格 73×73

## 三、调色板

| 用途 | 色值 |
|---|---|
| 深灰阶 | `#222427 #2F3236 #3E4247 #50555A #656A70 #7C8288 #989EA4 #B7BDC3` |
| 苔藓绿 | `#213620 #304E2A #446836 #5F8B46 #80B060` |
| 裂纹 | `#1A1B1E` |
| 火焰 | `#FFF8E0 #FFDE6C #FA9E34 #D64E28 #802C1E` |
| 弹体黄铜 | `#78501A #C6942A #F4CE60 #FFFA00` |
| 危险条纹 | `#E2B834 / #201E1A` |
| 红队 | `#6C2022 #AA3430 #D65446 #F69276` |
| 蓝队 | `#1C3668 #2E589E #4E84CE #8CBAEC` |
| 黄队 | `#785A16 #BA9022 #E2BC3A #FAE482` |
| 绿队 | `#224E2A #3A7A3E #5CA658 #98D680` |

## 四、在 Qt 中怎么用

### 方式 A：直接读单帧 PNG（最省事）

```cpp
QPixmap body(QString(":/assets/tanks/tank_body_%1_d%2_f%3.png")
                 .arg(team).arg(dir).arg(frame));
painter.drawPixmap(QPointF(pos.x() - 36, pos.y() - 36), body);
```

### 方式 B：从图集切图（推荐，减少 IO）

```cpp
// 启动时读一次
QPixmap atlas(":/assets/atlas.png");
QJsonObject frames = json["frames"].toObject();

QPixmap cut(const QString &name) {
    QJsonObject f = frames[name].toObject();
    return atlas.copy(f["x"].toInt(), f["y"].toInt(),
                      f["w"].toInt(), f["h"].toInt());
}
// 使用
QPixmap body = cut("tanks/tank_body_blue_d3_f0");
```

### 绘制顺序（坦克叠加）

```cpp
QPainter p(&canvas);
p.setRenderHint(QPainter::SmoothPixmapTransform, false); // 像素风必须关掉平滑
p.drawPixmap(bodyTopLeft, bodyPix);   // 车体
p.drawPixmap(turretTopLeft, turretPix); // 炮塔（同一个左上角）
```

### 视野迷雾的三层渲染

```cpp
// 1) 未知区域：全黑
// 2) 已探索但当前不可见：fog_memory.png 平铺（半透明黑）
// 3) 当前可见：先铺黑，再用 vision_gradient.png 作为 DestinationIn 遮罩开洞
QPainter p(&fogLayer);
p.fillRect(rect, QColor(8, 9, 11));
p.setCompositionMode(QPainter::CompositionMode_DestinationIn);
for (auto &v : visibleCircles) {          // 己方 + 友方视野
    p.drawPixmap(QRectF(v.pos.x() - r, v.pos.y() - r, r * 2, r * 2),
                 visionGradient);
}
```

## 五、素材清单速查

**地形（32×32）**：`floor_a..f_0..2`（混凝土 / 裂纹 / 藤蔓 / 重藤蔓 / 钢板 / 碎石）、
`wall_brick_0..2`（三档破损）、`wall_brick_top_0..1`（墙顶专用）、`wall_metal_0..1`、
`wall_player_<team>_0..1`（玩家建造墙，带危险条纹，与地图墙强区分）、
`grass_00..05` + `grass_tall_0..1`（泰拉瑞亚风格草丛）、
`water_0` / `pit_0` / `border_0`、`flag_<team>`、`control_<neutral|blue|red>`、
装饰叠加层 `deco_vine_00..07` / `deco_moss_00..02` / `deco_crack_00..02`（透明底，可随意叠在地板或墙面上）。

**坦克**：4 色 × 8 方向 × 2 帧 + 炮塔 4 色 × 8 方向 + 残骸 4 + 出生光圈 4 色 × 8 帧。

**炮弹**：`shell_normal_0..2`（普通，黄铜+火焰尾）、`shell_ricochet_0..2`（折射，青蓝能量）、
`shell_ap_0..2`（穿甲，钢灰+红热芯）。

**特效**：爆炸三档、炮口火焰 3 帧、命中火花 4 帧、烟雾 8 帧、
护盾 4 色 × 8 帧、冲刺残影 4 色 × 3 帧、筑墙升起 4 色 × 5 帧、墙破碎 4 色 × 5 帧、
全息诱饵 4 色 × 4 帧、摄像头三态、雷达脉冲 8 帧。

**UI**：10 个技能图标（dash / shield / camera / wall / ricochet / radar / smoke / decoy / emp / pierce）、
血条蓝条九宫格 + 高光、面板、冷却遮罩、就绪光圈、准星两种、
屏幕外队友箭头 4 向、信号标记 4 种。

## 六、使用建议

1. **地板以 `floor_a` 为主**（干净混凝土），把 `floor_b..f` 和装饰层当作点缀，否则地面会太花。
2. **`wall_brick_top_*` 只放在墙体最上一排**，用来表现墙的厚度；墙体内部用 `wall_brick_*`。
3. **玩家建造墙与地图砖墙视觉差异极大**（危险条纹 + 钢制闸板），这是有限视野玩法的关键信息，不要改。
4. **像素风必须关掉平滑缩放**：`SmoothPixmapTransform = false`，并把纹理过滤设为 Nearest。
5. 视野遮罩用的 `vision_gradient.png` 是白色遮罩图，只取 alpha，颜色无关。

## 七、未包含的部分

- **音效与音乐**：程序化生成音效质量不可靠，建议直接取 Kenney 的 Impact / Digital Audio 系列（CC0）。
- **字体**：技能键位提示可用 `ui_keycap.png` 做底，字自己贴。
- **大厅 / 结算界面**：只给了九宫格面板，具体排版需要自己拼。

## 八、如何重新生成 / 修改

```bash
cd D:\ds\tools\gen_assets
python build.py all     # 重新生成全部 PNG 与预览
python pack.py          # 重新打包 atlas 与 zip
```

各模块职责：
| 文件 | 内容 |
|---|---|
| `pixel.py` | 像素画引擎：PNG 编码、绘制、旋转、描边、图集 |
| `palette.py` | 全部配色常量 |
| `gen_tiles.py` | 地形、砖墙、金属墙、玩家墙、草丛、装饰层 |
| `gen_tanks.py` | 坦克四色 × 8 方向、炮塔、残骸 |
| `gen_fx.py` | 炮弹、爆炸、护盾、烟雾、摄像头、雷达、诱饵 |
| `gen_ui.py` | 技能图标、血蓝条、准星、箭头、迷雾 |
| `gen_mock.py` | 合成模拟战斗画面，用来验证可读性 |
| `pack.py` | 图集打包 + 预览 + zip |

改配色：只改 `palette.py` 即可全局生效（坦克四色是 `TEAM` 字典）。
改瓦片尺寸：改 `gen_tiles.py` 的 `TS`，但注意草丛与装饰层是按 32 设计的。
