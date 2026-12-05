#pragma once

#include "core/CardTable.h"
#include "core/MapData.h"

#include <cstdint>
#include <string>
#include <vector>

namespace ht {

// 经济层。金币和商店的所有规则都收在这里，
// 战斗层只负责「打赢了，该给多少钱」，不知道一张牌卖多少。
//
// 为什么金币值得单独存在：
// 三选一奖励是「赌」，商店是「买」。有了钱，玩家第一次能说
// 「我就要那张坍缩弹」而不是「这轮给什么算什么」—— 这是构筑感的来源。

struct ShopItem {
    std::string id;
    int price = 0;
};

// 打赢一场战斗掉多少金币。
// seed 由跑图层从「本局种子 + 节点」派生，同一节点反复进出不会变成刷钱机。
int coinReward(NodeKind kind, std::uint32_t seed);

// 一张牌的售价。品质越高越贵，且贵得不线性 ——
// A 级的价格刚好卡在「打完一场精英就买得起」这条线上。
int cardPrice(Rarity rarity);

// 商店货架。固定给 N 件，其中保证至少一张 A 级：
// 一屏全是 C 卡的话，商店就只是个摆设，玩家看完就走，没有任何犹豫。
// owner 是本局角色的卡池，不给默认值 —— 理由同 rollRewards。
std::vector<ShopItem> rollShopStock(std::uint32_t seed, int count,
                                    CharacterId owner);

// 商店的两项服务，价格固定。
//
// 为什么不做「越刷越贵」：递增价格必须把次数写进存档，否则退出重进就等于
// 免费重置，玩家能在商店里无限刷。而金币本身是存档里的 —— 固定价天然防刷，
// 也就不用为了两个数字把存档格式再升一版。
const int kShopRerollPrice = 40;
const int kShopRemovalPrice = 70;

// 商店里摆出来的邦布。只上「还没有的」：重复的邦布在这个系统里没有意义，
// 摆上去玩家看到了也只会想「这只我有了」。
// 音擎一律不上架 —— 它是角色固有一件，不是商品。
std::vector<ShopItem> rollShopRelics(std::uint32_t seed, int count,
                                     const std::vector<std::string>& owned);

}
