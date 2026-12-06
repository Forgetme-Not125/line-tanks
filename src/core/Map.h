#pragma once

#include "Types.h"
#include <string>

namespace lt {

// 地图：32px 网格。内置一张左右镜像对称的竞技场，也支持从文本文件加载。
class MapData {
public:
    int w = 0, h = 0;
    std::vector<Tile> tiles;
    std::vector<Vec2> spawns[2];
    Vec2 center;
    bool depotTheme = false;

    Tile at(int x, int y) const {
        if (x < 0 || y < 0 || x >= w || y >= h) return Tile::Border;
        return tiles[size_t(y) * w + x];
    }
    void set(int x, int y, Tile t) {
        if (x < 0 || y < 0 || x >= w || y >= h) return;
        tiles[size_t(y) * w + x] = t;
    }
    bool blocksMove(int x, int y) const { return tileBlocksMove(at(x, y)); }
    bool blocksSight(int x, int y) const { return tileBlocksSight(at(x, y)); }

    float worldW() const { return float(w * cfg::kTile); }
    float worldH() const { return float(h * cfg::kTile); }

    void rect(int x, int y, int rw, int rh, Tile t) {
        for (int j = y; j < y + rh; ++j)
            for (int i = x; i < x + rw; ++i) set(i, j, t);
    }
    // 以竖直中轴做镜像
    void mirrorX() {
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w / 2; ++x) set(w - 1 - x, y, at(x, y));
    }

    static MapData arena();          // 默认对称竞技场
    static MapData depot();
    bool loadText(const std::string &text);
    bool loadFile(const std::string &path);
    std::string toText() const;
};

} // namespace lt
