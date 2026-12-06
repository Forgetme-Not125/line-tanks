#include "Map.h"

#include <fstream>
#include <sstream>

namespace lt {

MapData MapData::arena()
{
    MapData m;
    m.w = cfg::kMapW;
    m.h = cfg::kMapH;
    m.tiles.assign(size_t(m.w) * m.h, Tile::Floor);
    m.center = Vec2{m.w * cfg::kTile * 0.5f, m.h * cfg::kTile * 0.5f};

    // 外墙与边界
    m.rect(0, 0, m.w, 1, Tile::Border);
    m.rect(0, m.h - 1, m.w, 1, Tile::Border);
    m.rect(0, 0, 1, m.h, Tile::Border);
    m.rect(m.w - 1, 0, 1, m.h, Tile::Border);

    // ---- 左半边手工布置，之后整体镜像，保证完全对称 ----
    // 出生口袋（左侧两个）
    m.rect(2, 3, 5, 5, Tile::Floor);
    m.rect(2, 18, 5, 5, Tile::Floor);

    // 角落砖墙掩体
    m.rect(9, 2, 2, 4, Tile::Brick);
    m.rect(9, 20, 2, 4, Tile::Brick);

    // 金属柱（挡视线且能反弹）
    m.rect(7, 7, 2, 2, Tile::Metal);
    m.rect(7, 17, 2, 2, Tile::Metal);

    // 中段砖墙
    m.rect(13, 6, 4, 2, Tile::Brick);
    m.rect(13, 18, 4, 2, Tile::Brick);

    // 纵向长墙，制造左右分割
    m.rect(15, 9, 2, 8, Tile::Brick);

    // 中央草丛（可通行、挡视线）
    m.rect(18, 10, 4, 6, Tile::Grass);

    // 中央金属核心
    m.rect(20, 5, 2, 3, Tile::Metal);
    m.rect(20, 18, 2, 3, Tile::Metal);

    // 水路（不可通行，不挡视线）
    m.rect(4, 10, 1, 6, Tile::Water);

    m.mirrorX();

    // 出生点（镜像后右侧自动对应）
    auto px = [](float tx, float ty) {
        return Vec2{(tx + 0.5f) * cfg::kTile, (ty + 0.5f) * cfg::kTile};
    };
    m.spawns[0] = {px(3.f, 5.f), px(3.f, 20.f)};
    m.spawns[1] = {px(float(m.w) - 4.f, 5.f), px(float(m.w) - 4.f, 20.f)};

    return m;
}

MapData MapData::depot()
{
    MapData m;
    m.w = 42;
    m.h = 26;
    m.depotTheme = true;
    m.tiles.assign(size_t(m.w) * m.h, Tile::Floor);
    m.center = {m.worldW() / 2.f, m.worldH() / 2.f};
    m.rect(0, 0, m.w, 1, Tile::Border);
    m.rect(0, m.h - 1, m.w, 1, Tile::Border);
    m.rect(0, 0, 1, m.h, Tile::Border);

    // 上方维修通道有两道弯，中央装卸区可以穿过，下方排水渠只能从两侧绕行。
    m.rect(6, 4, 6, 2, Tile::Metal);
    m.rect(11, 6, 2, 3, Tile::Metal);
    m.rect(16, 3, 2, 3, Tile::Metal);
    m.rect(19, 6, 2, 2, Tile::Brick);
    m.rect(6, 9, 2, 3, Tile::Brick);
    m.rect(13, 10, 4, 2, Tile::Brick);
    m.rect(19, 11, 2, 2, Tile::Metal);
    m.rect(8, 15, 4, 2, Tile::Metal);
    m.rect(13, 17, 2, 2, Tile::Brick);
    m.rect(15, 14, 5, 2, Tile::Grass);
    m.rect(18, 18, 3, 3, Tile::Water);
    m.rect(7, 22, 3, 2, Tile::Grass);
    m.rect(15, 22, 3, 2, Tile::Metal);
    m.mirrorX();

    m.spawns[0] = {{3.5f * cfg::kTile, 8.5f * cfg::kTile},
                   {3.5f * cfg::kTile, 17.5f * cfg::kTile}};
    m.spawns[1] = {{38.5f * cfg::kTile, 8.5f * cfg::kTile},
                   {38.5f * cfg::kTile, 17.5f * cfg::kTile}};
    return m;
}

bool MapData::loadText(const std::string &text)
{
    std::istringstream in(text);
    std::string line;
    std::vector<std::string> rows;
    std::vector<std::pair<int, std::pair<float, float>>> sp;

    while (std::getline(in, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        if (line.rfind("spawn ", 0) == 0) {
            std::istringstream ss(line.substr(6));
            int team; float x, y;
            if (ss >> team >> x >> y)
                sp.push_back({team, {x, y}});
            continue;
        }
        rows.push_back(line);
    }
    if (rows.empty()) return false;

    h = int(rows.size());
    w = int(rows[0].size());
    depotTheme = false;
    spawns[0].clear();
    spawns[1].clear();
    tiles.assign(size_t(w) * h, Tile::Floor);
    for (int y = 0; y < h; ++y) {
        const std::string &r = rows[size_t(y)];
        for (int x = 0; x < w; ++x) {
            char c = x < int(r.size()) ? r[size_t(x)] : '.';
            Tile t = Tile::Floor;
            switch (c) {
            case '.': t = Tile::Floor; break;
            case '#': t = Tile::Brick; break;
            case 'M': t = Tile::Metal; break;
            case 'g': t = Tile::Grass; break;
            case '~': t = Tile::Water; break;
            case 'o': t = Tile::Pit; break;
            case 'B': t = Tile::Border; break;
            default:  t = Tile::Floor; break;
            }
            set(x, y, t);
        }
    }
    center = Vec2{w * cfg::kTile * 0.5f, h * cfg::kTile * 0.5f};
    for (auto &s : sp) {
        Vec2 p{(s.second.first + 0.5f) * cfg::kTile, (s.second.second + 0.5f) * cfg::kTile};
        spawns[s.first == 0 ? 0 : 1].push_back(p);
    }
    if (spawns[0].empty()) spawns[0].push_back({2.5f * cfg::kTile, 2.5f * cfg::kTile});
    if (spawns[1].empty())
        spawns[1].push_back({(w - 2.5f) * cfg::kTile, (h - 2.5f) * cfg::kTile});
    return true;
}

bool MapData::loadFile(const std::string &path)
{
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::stringstream ss;
    ss << f.rdbuf();
    return loadText(ss.str());
}

std::string MapData::toText() const
{
    std::ostringstream o;
    for (int team = 0; team < 2; ++team)
        for (const auto &p : spawns[team])
            o << "spawn " << team << ' ' << p.x / cfg::kTile - 0.5f << ' '
              << p.y / cfg::kTile - 0.5f << '\n';
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            switch (at(x, y)) {
            case Tile::Brick:  o << '#'; break;
            case Tile::Metal:  o << 'M'; break;
            case Tile::Grass:  o << 'g'; break;
            case Tile::Water:  o << '~'; break;
            case Tile::Pit:    o << 'o'; break;
            case Tile::Border: o << 'B'; break;
            default:           o << '.'; break;
            }
        }
        o << '\n';
    }
    return o.str();
}

} // namespace lt
