#pragma once

#include "cocos2d.h"
#include "core/CardTable.h"

namespace CardView {

// 品质色：绿 → 蓝 → 紫 → 橙。整个工程只有这一处定义 ——
// 手牌、奖励、以后的图鉴都从这里取，改配色不用满项目找硬编码。
cocos2d::Color3B rarityColor(ht::Rarity rarity);

// 更暗一档的品质色，用于描边和底衬。亮色只留给顶部的色带，
// 否则整张卡会像四块霓虹灯一样互相打架。
cocos2d::Color4F rarityStroke(ht::Rarity rarity, bool dim);

// 画一张卡面。返回的 Node 以左下角为原点，contentSize = size。
// dim = true 时整体压暗，表示「现在打不出来」（能量不够）。
//
// 布局按 138×186 等比缩放，所以同一份代码既能画手牌的小卡，
// 也能画奖励界面的大卡，不会出现两套字号各调一遍的情况。
//
// costOverride 只在战斗里传：晦进的费用随本场结算次数下降，
// 手牌左上角那个数字必须等于「点下去会扣几点」，否则玩家会以为坏了。
// 图鉴、牌库、奖励界面一律不传（默认 kCostAsIs），显示卡面费用 ——
// 那是这张牌的定义，不是这一局的状态。
cocos2d::Node* create(const ht::CardDef& card,
                      const cocos2d::Size& size,
                      bool dim,
                      int costOverride = ht::kCostAsIs);

// 卡面正文（伤害/护盾/失衡…）。奖励界面要单独排版时也用它。
std::string describe(const ht::CardDef& card);

// 升级前后差在哪：「伤害 6→9」「伤害 4→5 · 失衡 4→6」。
// 只列真的变了的字段 —— 整备界面一行就那么大，把没动的数值也抄上去等于没信息。
// 这张牌没有升级形态时返回空串。
std::string upgradeDelta(const ht::CardDef& base);

// 升级形态的金色。和地图上精英节点的金色是同一个语义：「这一份更值钱」。
cocos2d::Color3B upgradedColor();

}
