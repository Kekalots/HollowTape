#pragma once

#include "core/Effect.h"
#include "core/Keyword.h"

#include <string>
#include <vector>

namespace ht {

// 四档品质。稀有度不只是卡面上的一个颜色 —— 它同时决定这张牌出现在哪个奖励池里
// （见 Rewards.h）。这样「卡牌分级」和「掉落分级」是同一份数据，不会写着写着两边对不上。
enum class Rarity {
    Common,     // C 绿：起手就有的基础件，靠数量堆
    Uncommon,   // B 蓝：功能性补强，改变节奏但不改变打法
    Rare,       // A 紫：能当核心用的牌
    Legendary,  // S 橙：一局摸到一张就够爽
};

// 角色。三个角色三套牌，卡池之间不共享任何一张。
//
// 它和 Keyword 是两件事，必须分开存：
//   Keyword  决定这张牌吃哪套机制修正（照影只加「连击」牌的段数）
//   Character 决定这张牌出现在谁的卡池里
// 混成一个字段的话，「快剑」要么被当成连击牌（被照影 +1 段，明显错），
// 要么被当成通用牌（琉音也能抽到，破坏独立卡池）。两种错法都很难看。
enum class CharacterId {
    None = 0,   // 未指定：入口处的默认值，以及旧版测试牌的归属。不是一套可玩的牌组。
    Ye,         // 叶瞬光 · 连击
    Liu,        // 琉音 · 失衡
    Wan,        // 挽昼 · 烬痕
};

// 显示名。"叶瞬光" / "琉音" / "挽昼"，None 返回空串。
const char* characterName(CharacterId ch);

// 流派反推角色。一个角色只有一个关键字，所以这层映射是双向的；
// 通用牌（None）没有角色，返回 CharacterId::None。
CharacterId characterOfFocus(Keyword focus);

// 「按卡牌自己的费用显示」的哨兵值。
//
// 卡面画费用时，战斗里要传本场的实际费用（晦尽会随结算次数降费），
// 而图鉴、牌库、奖励界面必须显示卡面费用 —— 那是这张牌的定义，不是这一局的状态。
// 用 -100 当哨兵：0 是合法费用（呼叫转移），-1 是 X 费，两个都不能拿来占位。
constexpr int kCostAsIs = -100;

// 一张牌 = 一串按顺序结算的效果。
//
// 早期这里是 damage / block / stagger / draw / energyGain 五个固定字段，
// 那套写法撑得住 11 张基础牌，撑不住「打 3 段」「先弃后抽」这类组合。每来一种新玩法
// 就要加一个字段，playCard 里就会长出「if (aoe && hits > 1 && ...)」——到第三张牌就失控。
// 改成效果列表之后，卡牌只声明「做哪几件事、按什么顺序」，结算逻辑统一收在 Battle 一处。
struct CardDef {
    std::string id;
    std::string name;
    int cost = 0;                 // kCostX 表示「X」：消耗当前全部能量
    std::vector<Effect> effects;  // 按数组顺序依次结算
    bool aoe = false;             // 伤害/失衡作用到全体，而非单个目标
    Rarity rarity = Rarity::Common;

    // 这张牌属于哪个流派。None 是「不吃任何流派修正」的牌 ——
    // 注意它不等于「通用牌」，通用与否看下面的 owner。
    Keyword keyword = Keyword::None;

    // 这张牌进谁的卡池。None = 不属于任何角色 ——
    // 现在那个位置只剩流派探针（测试用的脚手架），它们不进任何一局的起手、
    // 奖励或商店。正式卡牌一律挂到三个角色之一。
    CharacterId owner = CharacterId::None;

    // 升级形态。卡表里「斩击」和「斩击+」仍然是两条独立记录：
    // 升级不是「改几个数字」，而是换一张属性固定的牌 —— 这样战斗、存档、
    // 奖励全都只认一个 id，不必到处传「这张牌升过几级」。
    bool upgraded = false;
    std::string baseId;        // 升级形态指向的基础 id；普通牌为空
};

// 找不到返回 nullptr。id 是英文标识，name 是显示用中文。
// "quick_slash+" 也能查到 —— 升级牌在表里有自己的记录。
const CardDef* findCard(const std::string& id);

// 这张牌升级后的形态。传 "quick_slash" 或 "quick_slash+" 都行，没有升级形态返回 nullptr。
// "已升级的牌不能再升"这条规则由调用方（RunState）判断，这里只回答「升完长什么样」。
const CardDef* findUpgrade(const std::string& id);

// 存档 / 牌组里用的两个小工具。"quick_slash+" ⇄ "quick_slash"。
bool isUpgradedCard(const std::string& id);
std::string baseCardId(const std::string& id);

// 这张卡里的第一项某类效果，没有则 nullptr。
// 视图要写卡面描述、AI 要估牌力，都从这里取，不必各自遍历一遍 effects。
const Effect* effectOf(const CardDef& card, EffectKind kind);

// 这张卡是否需要玩家指定一个敌人。
// AoE 卡不需要，纯防御/抽牌卡也不需要 —— 视图靠它决定「点完是直接结算还是进入选目标」。
bool needsTarget(const CardDef& card);

// 这张牌「能不能造成失衡」。
//
// 它是送客的条件和迎宾踏垫的计数共用的判据，所以只能有一份定义。
// 按**效果**判，不按关键字：琉音一半以上的牌挂着失衡关键字却不推条
// （剪刀、布、连环呼叫、送客、迎宾踏垫、拨打用户），
// 按关键字判的话「手牌里没有失衡牌」永远不会成立，送客从 0 费清场变成一张废纸。
//
// 强制失衡也算 —— 它不推条，但确实把目标送进了失衡状态。
bool isStaggerCard(const CardDef& card);

// "C" / "B" / "A" / "S"。卡面右下角那个字母，给色弱玩家和截图看。
const char* rarityLetter(Rarity rarity);

// "常见" / "优良" / "稀有" / "传说"
const char* rarityName(Rarity rarity);

// 某一档里属于 owner 这个角色的全部卡牌 id。奖励抽样从这里取，
// 避免在别处再手写一遍卡牌清单。
//
// owner 不给默认值是有意的：以前默认 None 指向「通用池」，那套牌组删掉之后，
// 一个漏传 owner 的调用会静默拿到空池 —— 奖励页变成空白却没有任何报错。
// 现在漏传就是编译错误。
std::vector<std::string> cardsOfRarity(Rarity rarity, CharacterId owner);

// 某个角色池里的全部卡牌 id，按表内顺序。抽样兜底时用。
std::vector<std::string> allCardIds(CharacterId owner);

// 整张表，按表内顺序（基础牌与升级形态都在里面）。
//
// 给测试遍历用：要断言「每张基础牌都有升级形态」「表里没有重复 id」
// 这类全表性质时，需要一个不按角色切开的入口。游戏逻辑不该用它发牌 ——
// 发牌只该走 cardsOfRarity / allCardIds，否则又会漏出别人的牌。
const std::vector<CardDef>& cardTable();

// 这组牌代表哪个流派：牌组里出现次数最多的那个关键字，通用牌（None）不投票。
//
// 一个角色只带一套流派的牌，所以这在正常牌组上永远等于角色本身。
// 战斗用它决定敌人挂哪条资源条，商店和掉落用它决定发不发专属遗物 ——
// 三处都调这一个函数，才不会出现「战斗认成烬痕、商店还给你推连击遗物」。
Keyword focusOfDeck(const std::vector<std::string>& deckIds);

}
