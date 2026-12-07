#include "ui/CardArtwork.h"

#include <algorithm>
#include <array>

namespace CardArtwork {

namespace {

struct Atlas {
    ht::CharacterId owner;
    const char* path;
    std::array<const char*, 13> cards;
};

// 图集从左到右、从上到下排列，每张牌的插画跟随基础牌 ID。
constexpr Atlas kAtlases[] = {
    {ht::CharacterId::Ye, "ui/cards/ye-atlas.png", {
        "quick_slash", "no_trace", "cloud_art", "soar",
        "ward", "halt", "split_flow", "slash_swarm",
        "flowing_cut", "flying_light", "reflect", "sky_cleave",
        "return_dust",
    }},
    {ht::CharacterId::Liu, "ui/cards/liu-atlas.png", {
        "liu_serve", "liu_busy", "liu_roshambo", "liu_transfer",
        "liu_reject", "liu_welcome", "liu_rock", "liu_scissors",
        "liu_paper", "liu_chain", "liu_sendoff", "liu_mat",
        "liu_hangup",
    }},
    {ht::CharacterId::Wan, "ui/cards/wan-atlas.png", {
        "wan_thorn", "wan_oath", "wan_spear", "wan_banner",
        "wan_aid", "wan_zeal", "wan_dawn", "wan_dusk",
        "wan_torch", "wan_night", "wan_dream", "wan_together",
        "wan_wish",
    }},
};

}

Tile find(const ht::CardDef& card) {
    const std::string& id = card.baseId.empty() ? card.id : card.baseId;
    for (const Atlas& atlas : kAtlases) {
        if (atlas.owner != card.owner) {
            continue;
        }
        const auto tile = std::find(atlas.cards.begin(), atlas.cards.end(), id);
        if (tile != atlas.cards.end()) {
            return {atlas.path, static_cast<int>(tile - atlas.cards.begin())};
        }
        break;
    }
    return {};
}

}
