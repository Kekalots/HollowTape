#pragma once

#include "core/CardTable.h"

namespace CardArtwork {

constexpr int kColumns = 4;
constexpr int kRows = 4;

struct Tile {
    const char* path;
    int index;
};

Tile find(const ht::CardDef& card);

}
