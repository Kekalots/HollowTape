#include "core/Economy.h"

#include "core/RelicTable.h"
#include "core/Rng.h"

#include <algorithm>

namespace ht {

namespace {

// 价格表。
//
// 上一版「打完 3 场普通战 + 1 场精英」只有约 110 金币，于是每一次进商店
// 都只能看一眼那张 95 的 A 然后空手出来 —— 商店变成了装饰品。
// 现在的战斗收入是「3 场普通 + 1 场精英 ≈ 170」，A 级刚好落在
// 「攒一攒买得起、但不是每次都能买」的位置：这才是真实的取舍。
const int kPriceCommon = 40;
const int kPriceUncommon = 60;
const int kPriceRare = 95;
const int kPriceLegendary = 140;

}

int coinReward(NodeKind kind, std::uint32_t seed) {
    Rng rng(seed);

    switch (kind) {
        case NodeKind::Battle:
            // 30~39。一趟跑下来普通战最多，它是这条经济的地基 ——
            // 地基太低，商店里的每一张牌都成了「下次再来」。
            return 30 + rng.range(0, 9);
        case NodeKind::Elite:
            // 60~72。精英战本来就该是「打一场抵两场」，
            // 顺手把商店里那张 A 变成打完就能拿的东西。
            return 60 + rng.range(0, 12);
        case NodeKind::Boss:
            // 首领真的会发钱了：前两张图的首领打完还要买牌进下一层。
            // 第三张图的首领赢了直接通关，这一笔拿不到（调用侧提前返回）。
            return 100;
        case NodeKind::Rest:
        case NodeKind::Shop:
        case NodeKind::Passage:  // 换乘给的是升级和邦布，不给钱
        case NodeKind::Event:   // 事件给的是血、牌、遗物或它自己那笔钱 —— 不走这条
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
