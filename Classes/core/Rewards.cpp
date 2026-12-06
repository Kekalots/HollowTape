#include "core/Rewards.h"

#include "core/Rng.h"

#include <algorithm>

namespace ht {

namespace {

Rarity rarityOf(const std::string& id) {
    const CardDef* card = findCard(id);
    return card ? card->rarity : Rarity::Common;
}

bool contains(const std::vector<std::string>& list, const std::string& id) {
    return std::find(list.begin(), list.end(), id) != list.end();
}

}

RewardPool rewardPoolFor(NodeKind kind) {
    // 从这一版起，奖励里不再出现 C 牌。
    //
    // C 是「起手那几张」：斩击、招架这种 1 费打 6 的填充件。奖励位只有三个，
    // 三个里出现一张打 6 的牌，等于这一场白打。基础件靠起始牌组和商店之外
    // 的途径补，不占奖励。
    //
    // 权重写成百分比，直接读作「这一档出现的概率」：
    //   普通战 60 / 30 / 10，精英 70 / 30，首领 100% S。
    // 普通战给 10% 的 S 是有意的：一局里普通战最多，S 全靠精英的话，
    // 走右边那条少打精英的路就等于放弃所有大牌 —— 现在两条路都有机会摸到。
    RewardPool pool;
    switch (kind) {
        case NodeKind::Battle:
            pool.common = 0;
            pool.uncommon = 60;
            pool.rare = 30;
            pool.legendary = 10;
            break;
        case NodeKind::Elite:
            // 精英战：A 是主力，S 三成。打完精英的「升级感」全靠这里。
            pool.common = 0;
            pool.uncommon = 0;
            pool.rare = 70;
            pool.legendary = 30;
            break;
        case NodeKind::Passage:
            // 换乘节点「取一张牌」用的是和精英战完全一样的池子。
            //
            // 理由不是「顺便复用」，而是位置等价：它紧跟在首领后面，
            // 是全图强度跳一阶的地方。这里发一张 B 牌，等于让跨层的
            // 强度差自己消失；发一张 S，才配得上「换了张地图」。
            pool.common = 0;
            pool.uncommon = 0;
            pool.rare = 70;
            pool.legendary = 30;
            break;
        case NodeKind::Boss:
            // 首领：必出 S。三选一的三个位置全是这一档 ——
            // 打完最终战拿到的应该是「这一局最后想拿的那张」。
            //
            // 注意这一格目前走不到：首领是地图最后一个节点，赢了直接通关，
            // 不经过奖励界面（见 BattleScene::finishBattle）。配置留着是对的 ——
            // 以后要让首领也发奖，改那一处的分支就行，不必再回来动这里。
            pool.common = 0;
            pool.uncommon = 0;
            pool.rare = 0;
            pool.legendary = 100;
            break;
        case NodeKind::Rest:
        case NodeKind::Shop:
        case NodeKind::Event:   // 事件的产出由事件自己结算，不走三选一
            break;
    }
    return pool;
}

std::vector<std::string> rollRewards(const RewardPool& pool,
                                     std::uint32_t seed,
                                     int count,
                                     CharacterId owner) {
    std::vector<std::string> out;
    if (count <= 0 || pool.empty()) {
        return out;
    }

    // 把权重摊成一张票箱，再洗一遍。这样「权重」和「顺序」都由同一个 Rng 决定，
    // 不需要为每一步单独设计概率表。
    std::vector<Rarity> tickets;
    auto fill = [&tickets](Rarity rarity, int weight) {
        for (int i = 0; i < weight; ++i) {
            tickets.push_back(rarity);
        }
    };
    fill(Rarity::Common, pool.common);
    fill(Rarity::Uncommon, pool.uncommon);
    fill(Rarity::Rare, pool.rare);
    fill(Rarity::Legendary, pool.legendary);

    Rng rng(seed);
    rng.shuffle(tickets);

    for (Rarity rarity : tickets) {
        if (static_cast<int>(out.size()) >= count) {
            break;
        }

        std::vector<std::string> fresh;
        for (const std::string& id : cardsOfRarity(rarity, owner)) {
            if (!contains(out, id)) {
                fresh.push_back(id);
            }
        }
        if (fresh.empty()) {
            continue;
        }

        out.push_back(fresh[rng.range(0, static_cast<int>(fresh.size()) - 1)]);
    }

    // 兜底只从「这个池子允许的档次」里补。
    //
    // 之前它扫的是整个卡池，于是普通战的 B 被抽空之后会补出一张 C ——
    // 奖励里出现「斩击」，正是这一版要消掉的东西。池子的权重是 0，
    // 兜底也必须当它是 0，否则「永远不出 C」只是主循环里的一句愿望。
    auto allowed = [&pool](Rarity rarity) {
        switch (rarity) {
            case Rarity::Common:    return pool.common > 0;
            case Rarity::Uncommon:  return pool.uncommon > 0;
            case Rarity::Rare:      return pool.rare > 0;
            case Rarity::Legendary: return pool.legendary > 0;
        }
        return false;
    };

    if (static_cast<int>(out.size()) < count) {
        std::vector<std::string> rest;
        for (const std::string& id : allCardIds(owner)) {
            const CardDef* card = findCard(id);
            if (card == nullptr || !allowed(card->rarity)) {
                continue;
            }
            if (!contains(out, id)) {
                rest.push_back(id);
            }
        }
        rng.shuffle(rest);
        for (const std::string& id : rest) {
            if (static_cast<int>(out.size()) >= count) {
                break;
            }
            out.push_back(id);
        }
    }

    // 展示顺序按品质从高到低排，好牌放左边 —— 视线从左往右扫，第一眼看到最好的那张。
    std::sort(out.begin(), out.end(), [](const std::string& a, const std::string& b) {
        const int ra = static_cast<int>(rarityOf(a));
        const int rb = static_cast<int>(rarityOf(b));
        if (ra != rb) {
            return ra > rb;
        }
        return a < b;
    });

    return out;
}

}
