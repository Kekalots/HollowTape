#include "core/Economy.h"

#include "core/RelicTable.h"
#include "core/Rng.h"

#include <algorithm>

namespace ht {

namespace {

// 价格表。「打完 3 场普通战 + 1 场精英」大约有 110 金币，
// 于是 A 级（95）刚好是「这一次能买、但买了就什么都不剩」的位置。
// 这个价位是刻意卡出来的：让玩家在商店里有真实的取舍，而不是随便点。
const int kPriceCommon = 40;
const int kPriceUncommon = 60;
const int kPriceRare = 95;
const int kPriceLegendary = 140;

}

int coinReward(NodeKind kind, std::uint32_t seed) {
    Rng rng(seed);

    switch (kind) {
        case NodeKind::Battle:
            return 18 + rng.range(0, 7);
        case NodeKind::Elite:
            return 40 + rng.range(0, 10);
        case NodeKind::Boss:
            // 打完首领这一局就结束了，金币无处可花。
            // 仍然给一个正数而不是 0，是为了让「奖励数值」这条曲线在日志里不断档；
            // 调用侧本来就会在通关分支提前返回，不会真的发出去。
            return 80;
        case NodeKind::Rest:
        case NodeKind::Shop:
        case NodeKind::Passage:  // 换乘给的是牌和邦布，不给钱
        case NodeKind::Event:   // 事件给的是血和遗物，不给钱 —— 这是它和战斗的分别
            break;
    }
    return 0;
}

int cardPrice(Rarity rarity) {
    switch (rarity) {
        case Rarity::Common:    return kPriceCommon;
        case Rarity::Uncommon:  return kPriceUncommon;
        case Rarity::Rare:      return kPriceRare;
        case Rarity::Legendary: return kPriceLegendary;
    }
    return kPriceCommon;
}

std::vector<ShopItem> rollShopStock(std::uint32_t seed, int count, CharacterId owner) {
    std::vector<ShopItem> out;
    if (count <= 0) {
        return out;
    }

    Rng rng(seed);

    // 从某一档里挑一张还没上架的。
    auto pickFrom = [&out, &rng](const std::vector<std::string>& pool) -> std::string {
        std::vector<std::string> fresh;
        for (const std::string& id : pool) {
            const bool used = std::any_of(out.begin(), out.end(),
                [&id](const ShopItem& item) { return item.id == id; });
            if (!used) {
                fresh.push_back(id);
            }
        }
        if (fresh.empty()) {
            return std::string();
        }
        return fresh[rng.range(0, static_cast<int>(fresh.size()) - 1)];
    };

    // 保底一张 A。先放它，后面抽到重复时会被这条剔除。
    const std::string anchor = pickFrom(cardsOfRarity(Rarity::Rare, owner));
    if (!anchor.empty()) {
        out.push_back(ShopItem{ anchor, cardPrice(Rarity::Rare) });
    }

    while (static_cast<int>(out.size()) < count) {
        // 权重 B 60 / A 40。C 不进商店：起手那两张基础牌靠起始牌组就够了，
        // 花几十块买一张「打 6」，是这套经济里最没手感的一次消费。
        const int roll = rng.range(0, 99);
        const Rarity want = (roll < 60) ? Rarity::Uncommon : Rarity::Rare;

        std::string id = pickFrom(cardsOfRarity(want, owner));
        Rarity picked = want;
        if (id.empty()) {
            // 想抽的那一档已经全在货架上了，退到另一档 —— 但绝不退到 C。
            // 退到 C 的话，「商店不出基础件」就只在运气好的时候成立。
            const Rarity other = (want == Rarity::Uncommon) ? Rarity::Rare
                                                            : Rarity::Uncommon;
            id = pickFrom(cardsOfRarity(other, owner));
            picked = other;
            if (id.empty()) {
                break;
            }
        }
        out.push_back(ShopItem{ id, cardPrice(picked) });
    }

    // 便宜的在左、贵的在右：视线从左往右扫，读完价格刚好走到最想买的那张。
    std::sort(out.begin(), out.end(), [](const ShopItem& a, const ShopItem& b) {
        if (a.price != b.price) {
            return a.price < b.price;
        }
        return a.id < b.id;
    });

    return out;
}

std::vector<ShopItem> rollShopRelics(std::uint32_t seed, int count,
                                     const std::vector<std::string>& owned) {
    std::vector<ShopItem> out;
    if (count <= 0) {
        return out;
    }

    std::vector<const RelicDef*> pool;
    for (const RelicDef& relic : relicTable()) {
        // 音擎不上架：它是角色固有一件，卖不了也不该占一格货位。
        if (isEngine(relic)) {
            continue;
        }
        if (std::find(owned.begin(), owned.end(), relic.id) == owned.end()) {
            pool.push_back(&relic);
        }
    }

    Rng rng(seed);
    while (static_cast<int>(out.size()) < count && !pool.empty()) {
        const int pick = rng.range(0, static_cast<int>(pool.size()) - 1);
        out.push_back(ShopItem{ pool[pick]->id, relicPrice(pool[pick]->tier) });
        pool.erase(pool.begin() + pick);
    }

    // 便宜的在前，和卡牌货架同一个阅读顺序。
    std::sort(out.begin(), out.end(), [](const ShopItem& a, const ShopItem& b) {
        if (a.price != b.price) {
            return a.price < b.price;
        }
        return a.id < b.id;
    });
    return out;
}

}
