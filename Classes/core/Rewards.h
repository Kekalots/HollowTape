#pragma once

#include "core/CardTable.h"
#include "core/MapData.h"

#include <cstdint>
#include <string>
#include <vector>

namespace ht {

// 「这个节点该给什么档次的牌」。
//
// 权重就是百分比，读作「这一档出现的概率」：
//   普通战 B60 / A30 / S10，精英战 A70 / S30，首领 S100。
// 普通战给 S 留了一成：一局里普通战最多，把 S 全锁在精英上的话，
// 走右边那条「少打精英、多保命」的路就等于放弃所有大牌。
struct RewardPool {
    int common = 0;
    int uncommon = 0;
    int rare = 0;
    int legendary = 0;

    bool empty() const {
        return common + uncommon + rare + legendary <= 0;
    }
};

// 普通战：B 打底，A 三成，S 一成。
// 精英战：A 七成，S 三成 —— 打完精英真能感觉到「升级了」。
// 首领：全是 S（目前走不到，见 .cpp）。
// 整备点 / 商店 / 事件：空池，不给牌。
RewardPool rewardPoolFor(NodeKind kind);

// 抽 count 张候选牌。同一个 id 不会在一组里出现两次 ——
// 三选一里摊开两个「斩击」是最没诚意的奖励，玩家会直接点跳过。
//
// 种子由调用方给，所以「这一局的奖励」和牌序一样可以复现，出问题时能按同一个种子复跑。
//
// owner 是这一局所玩角色的卡池。三个角色三套牌，奖励只从自己的池子里抽 ——
// 这是「独立卡池」真正落地的地方：不是卡表分开就算数，发牌那一刻也不能串。
//
// 不给默认值：表里已经没有「谁都不属于」的牌了，漏传 owner 只会抽到空池。
std::vector<std::string> rollRewards(const RewardPool& pool,
                                     std::uint32_t seed,
                                     int count,
                                     CharacterId owner);

}
