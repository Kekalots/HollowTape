#pragma once

#include <string>

namespace ht {

// 流派关键字。
//
// 一个角色只带一个关键字，整场探索也只会拿到这一个流派的牌 ——
// 所以战斗里不需要「按流派分别记一套状态」，只有一个当前生效的强度值。
//
// 新角色 = 往这个枚举加一项，加一个 keywordName 的分支。
// 不用去改 CardDef 的结构，也不用在 Battle 里再添一个字段。
enum class Keyword {
    None,     // 通用牌：不属于任何流派，不吃关键字修正
    Combo,    // 连击：这张牌的伤害分成几段打出去
    Stagger,  // 失衡：围绕把敌人的失衡条打满来打
    Ember,    // 烬痕：造成的伤害有一部分留在敌人身上，攒够了能一次结算成真伤
    Count,    // 数组长度用，不是真的关键字
};

inline const char* keywordName(Keyword keyword) {
    switch (keyword) {
        case Keyword::Combo:   return "连击";
        case Keyword::Stagger: return "失衡";
        case Keyword::Ember:   return "烬痕";
        case Keyword::None:    break;
        case Keyword::Count:   break;
    }
    return "";
}

// 每个流派的「招牌数值」被 KeywordMod 缩放成什么样。
//
// 连击的招牌数值是段数（+1 就是每张连击牌多打一段）；
// 失衡的招牌数值是每次施加的失衡点数（+2 就是每张失衡牌多推 2 点条）。
// 两个流派的规则能写成同一句话，是因为它们都归结为「这张牌的核心数字加几」。

// 连击段数的下限。修正叠成 0 或负数时，这张牌打出去就等于空过，
// 玩家会当成 bug —— 所以宁可它只打一段。
constexpr int kMinComboHits = 1;

// 把本场的连击修正套到原始段数上。战斗结算和卡面预览都走这一个函数，
// 两处算出来的段数不会分叉。
//
// rawHits 为 0 表示这段本来就不打（例如 X 费牌付了 0 能量的退化情况），
// 那种情况不参与修正，免得被下限拉成「凭空多打一段」。
inline int comboHitsWithMod(int rawHits, int mod) {
    if (rawHits <= 0) {
        return rawHits;
    }
    const int adjusted = rawHits + mod;
    return adjusted < kMinComboHits ? kMinComboHits : adjusted;
}

// 失衡点数的下限是 0 而不是 1：「失衡 -2」把一张 2 点的牌压成 0，
// 意思是这张牌现在一点条都推不动，那是负修正该有的后果，不是 bug。
// 真正不能出现的是负数 —— 那会让失衡条往回退，比不出效果更让人费解。
inline int staggerAmountWithMod(int rawAmount, int mod) {
    if (rawAmount <= 0) {
        return 0;
    }
    const int adjusted = rawAmount + mod;
    return adjusted < 0 ? 0 : adjusted;
}

// —— 「固定失衡」的换算 ——
//
// 石头剪刀布三张牌推的是「条长的 1/4」，不是固定的点数。
// 「固定」两个字指的是「不随修正变化」：它不吃 KeywordMod ——
// 「失衡 +2」的增益不会让 1/4 变成 1/4 + 2。这是它和普通失衡牌的分界线。
//
// 换来的是对体型免疫。这恰好补上固定值失衡牌的死角：
// 40 格的小怪，1/4 推 10 点；120 格的首领，1/4 推 30 点。
// 于是「固定值牌打小怪、比例牌打大怪」是一个真实的取舍，而不是一条上位路子。
//
// 向上取整：40 格的 1/4 是 10，120 格的 1/4 是 30；
// 30 格的 1/4 是 7.5 → 8。向下取整会让「1/4 条」在某些条长上小到玩家察觉不到，
// 宁可多给一点。
inline int staggerPctAmount(int threshold, int pct) {
    if (threshold <= 0 || pct <= 0) {
        return 0;
    }
    const int raw = (threshold * pct + 99) / 100;
    return raw < 1 ? 1 : raw;
}

// 「1/4」这种人话写法。除不尽时退回百分比 —— 卡面上出现「3/13」没人算得出来。
inline std::string staggerPctText(int pct) {
    if (pct <= 0) {
        return "0";
    }
    if (pct <= 50 && 100 % pct == 0) {
        return "1/" + std::to_string(100 / pct);
    }
    return std::to_string(pct) + "%";
}

// 「失衡过半」的唯一判据：严格超过条长的一半。
//
// 三个地方在读它 —— 剪刀的第二刀（条件）、布的敌人计数、界面的预览 ——
// 所以它必须只有一份。写成「≥ 一半」会让 20/40 成立，
// 而石头正好推 1/4，两张石头就是 20 —— 那条连招会变成白送的门槛。
//
// 用「乘 2 再比」而不是「阈值 / 2 再比」：阈值是奇数（21 格的条折半后是 10）时，
// 除法先取整会把边界偷偷挪一格。
inline bool staggerAboveHalf(int stagger, int threshold) {
    return threshold > 0 && stagger > 0 && stagger * 2 > threshold;
}

// —— 失衡的常数 ——

// 倒地期间受到的伤害加成（百分比）。
//
// 放在这里而不是 Battle.h：它同时出现在三处 —— 结算、伤害预览、选人界面的
// 流派说明。三处各写一个 50 迟早会对不上，而说明文字里那个数字是从这里拼的。
constexpr int kStaggerDamageBonusPct = 50;

// —— 烬痕的两个常数 ——

// 记账比例：带烬痕关键字的牌造成伤害时，实际掉血量的 50% 留在敌人身上。
constexpr int kEmberRecordPct = 50;

// 这一击在敌人身上留下多少烬痕。
//
// 传进来的是「扣完护盾之后真正掉的血」，不是卡面写的伤害 —— 打在盾上的部分
// 没有落到肉里，也就不该留痕。这让「先破盾还是先攒烬痕」成为一个真实的选择，
// 而不是攒够了就能无视对方的防御。
//
// 向下取整：3 点伤害留 1 点（1.5 落成 1）。宁可少给，也不给「1 点伤害留 1 点」
// 这种按比例算不出来的白赚。
inline int emberGainFromDamage(int dealt) {
    if (dealt <= 0) {
        return 0;
    }
    return dealt * kEmberRecordPct / 100;
}

// 烬痕够不够一次结算打死它。
//
// 视图用这个决定要不要把「可斩杀」亮出来，玩家扫一眼就知道该结算了。
// 判据是 ember >= hp 而不是 >，因为真伤不打折、也不进护盾，刚好相等就够。
inline bool emberIsLethal(int ember, int hp) {
    return hp > 0 && ember >= hp;
}

// 一次结算「够重」的门槛：单次结算达到这个点数，音擎按击杀一样给奖励。
//
// 为什么需要这条：击杀的判据是「烬痕 ≥ 剩余血量」，而烬痕只有掉血的一半，
// 换算下来要先把目标打掉三分之二。14~40 血的小怪和精英一两个回合就能走到，
// 但 85 血的首领要走完大半个血条 —— 在那之前她的音擎等于不存在，
// boss 战就变成一个没有被动的角色，这不该是「流派在大怪面前失效」的表达方式。
//
// 15 不是拍脑袋，它正好卡在「小怪走击杀、精英和首领走大额」的分界上：
// 攒到 15 点烬痕意味着已经打出 30 点伤害，30 血以下的目标这时早就死了，
// 所以那条路永远只可能走「击杀」；36 血以上才可能出现「还活着但烬痕够多」。
// 于是同一条规则自动分出两种关卡手感，不需要给两套数值。
constexpr int kEmberBigBurst = 15;

// 烬痕每回合自然消退的点数：敌人回合结束时，每只敌人身上的烬痕 -N（最低 0）。
//
// 这条规则只为一件事存在：让「收」变成一个要现在做的决定。没有它，烬痕只进不出，
// 玩家可以铺满整个牌组再一次收走，攒和花就不再是两条曲线，而是一条永远往上涨的线。
//
// 原本按 -2 设计，最后定在 -1：-2 会把残余直接抹平 —— 聚锋群体打完、留下的那几点
// 撑不到下一回合，等于把「跨回合攒着」这条路整条焊死，只剩「当回合铺完当场收」。
// -1 时两条打法都成立，代价是每回合漏掉一点，玩家得自己算这一发值不值得等。
constexpr int kEmberDecayPerTurn = 1;

}
