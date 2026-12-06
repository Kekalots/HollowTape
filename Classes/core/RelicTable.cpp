#include "core/RelicTable.h"

#include "core/Rng.h"

#include <algorithm>

namespace ht {

namespace {

// 字段顺序：id, 名称, 字, 说明, 档次, 效果, 数值, 第二数值, 归属
//
// 八只邦布都是同一个等级，所以这里 tier 全部写 Uncommon，
// 只用来统一标价和配色 —— 界面上不该再出现「这只比那只高级」的暗示。
//
// 数值的尺度：一张斩击 6 伤、一费，一回合 3 费。
//   芽芽 +1 伤是「每张攻击牌多六分之一」；
//   梦游布只在 30 点以上的单击里触发，是给烬痕结算和失衡爆发准备的放大镜；
//   狮耶一场大约白嫖 15~25 点真伤，但摊在每一回合，不会一次打死人。
const RelicDef kRelics[] = {
    // —— 邦布 ——
    { "sprout",  "芽芽",       "芽", "造成的伤害 +1（真伤不受影响）",
      Rarity::Uncommon, RelicEffect::AttackBonus,   1 },

    { "afan",    "阿饭",       "饭", "战斗胜利后回复 6 点生命",
      Rarity::Uncommon, RelicEffect::VictoryHeal,   6 },

    { "kacha",   "咔嚓仔",     "咔", "每回合开始回复 1 点生命",
      Rarity::Uncommon, RelicEffect::TurnHeal,      1 },

    // 第 3、6、9 回合额外 +1 能。触发点在 startTurn 里、能量重置之后 ——
    // 给早了会被覆盖成 3 点，等于这件邦布不存在。
    { "jack",    "超级杰克",   "杰", "第 3、6、9… 回合额外获得 1 点能量",
      Rarity::Uncommon, RelicEffect::CycleEnergy,   1, 3 },

    // 真伤：无视护盾、不吃芽芽、不参与任何增伤。结算在敌人行动之前，
    // 先飘字再挨打，读起来是「这一回合我顺手收了它 6 点」。
    { "lion",    "狮耶",       "狮", "玩家回合结束时，随机对一个敌人造成 6 点真伤",
      Rarity::Uncommon, RelicEffect::EndTurnTrue,   6 },

    // 阈值从「同一张牌合计 40」改成「单次 30」——
    // 合计口径会让连击流的 5×8 也吃到，而这件邦布是给
    // 「挽昼一发结算 30+」和「琉音倒地增伤后的单张爆发」用的。
    // 追加的 10 点本身是真伤，不再参与判定 —— 否则每一发都自带复利。
    { "dreamer", "梦游布",     "梦", "单次对敌造成 30 点以上伤害后，追加 10 点真伤",
      Rarity::Uncommon, RelicEffect::BigHitTrue,   30, 10 },

    // 开场护盾必须给在 startTurn 之后：护盾每回合开头清零，给早了当场消失。
    { "shark",   "鲨牙布",     "鲨", "战斗开始时获得 10 点护盾",
      Rarity::Uncommon, RelicEffect::StartBlock,   10 },

    { "aisimi",  "艾丝弥小姐", "艾", "每次受到的伤害 -1",
      Rarity::Uncommon, RelicEffect::ReduceDamage,  1 },

    // —— 音擎 —— 角色固有，开局带入，永不掉落。
    //
    // 蜃炎梦火：结算击杀 或 单次结算 ≥ 15 点，回 1 能抽 2 牌。
    // 第二条是给首领战留的：烬痕只有掉血的一半，85 血要走完三分之二才追得上击杀线。
    //
    // 抽 2 而不是抽 1：她的结算牌本身就是「花一张牌换一笔真伤」，
    // 手牌掉得比另外两位快，抽 1 只够把打出的一张补回来，接不上第二发。
    // 一张牌只发一次 —— 群体结算打三只不会变成回 3 抽 6，见 Battle::applyEmberBurst。
    { "mirageCore", "蜃炎梦火", "蜃", "烬痕结算击杀敌人、或单次结算 ≥ 15 点时，回 1 点能量并抽 2 张牌",
      Rarity::Rare, RelicEffect::EmberBurstReward, 1, 2, Keyword::Ember },

    // 云霓孤光：每打出一张连击牌，之后连击牌每段 +1，封顶 +3。
    // 封顶的理由：5 段的斩流光会变成 5 段 5 点（25），和「照影 +1 段」同量级；
    // 不封顶的话后期一回合四张连击牌就是 +4，金卡会被白卡反超。
    { "cloudGlow",  "云霓孤光", "霓", "每打出一张连击牌，连击牌每段伤害 +1（最多 +3）",
      Rarity::Rare, RelicEffect::ComboDamageRamp, 3, 0, Keyword::Combo },

    // 昨夜来电：条推满、目标真的倒地时回 3 能 —— 刚好够接一张 S 牌。
    // 不给「每推一次条回能」：那笔能量会被回合结束清空，玩家留不住。
    { "lastCall",   "昨夜来电", "电", "敌人失衡倒地时，回复 3 点能量",
      Rarity::Rare, RelicEffect::StaggerEnergy, 3, 0, Keyword::Stagger },
};

const int kRelicCount = static_cast<int>(sizeof(kRelics) / sizeof(kRelics[0]));

// 掉落率。一局有 5~6 场普通战 + 2 场精英：
//   普通战 20% → 期望 1.0~1.2 只；精英 50% → 再补 1 只。
//
// 首领战不再掉邦布：现在两张图之间站着换乘节点，那里固定能领一只。
// 首领再掉一只，等于一次换层白拿两只，邦布池（八只）两张图就见底，
// 第三张图的「领一只」就变成了没得选。把首领那一份让给换乘点，
// 玩家在每一层交界处都能做一次「升级还是邦布」的决定。
//
// 单靠战斗，一局大约 2~3 只；加上两次换乘正好凑到 4~5 只 ——
// 「捡到一只」仍然是件值得高兴的事，但不再决定这一局的走向。
const int kBattleDropPercent = 20;
const int kEliteDropPercent = 50;

}

const std::vector<RelicDef>& relicTable() {
    static const std::vector<RelicDef> table(kRelics, kRelics + kRelicCount);
    return table;
}

const RelicDef* findRelic(const std::string& id) {
    // 从 relicTable() 里找，而不是直接遍历 kRelics ——
    // 两处各持一份数据时，返回的指针和外部遍历拿到的地址不是同一个，
    // 「查到的就是表里那一件」这种断言会莫名其妙地失败。
    for (const RelicDef& relic : relicTable()) {
        if (relic.id == id) {
            return &relic;
        }
    }
    return nullptr;
}

RelicMods buildRelicMods(const std::vector<std::string>& owned) {
    RelicMods mods;
    for (const std::string& id : owned) {
        const RelicDef* def = findRelic(id);
        if (def == nullptr) {
            continue;
        }
        switch (def->effect) {
            case RelicEffect::AttackBonus:   mods.attackBonus   += def->value; break;
            case RelicEffect::TurnHeal:      mods.turnHeal      += def->value; break;
            case RelicEffect::ReduceDamage:  mods.damageReduce  += def->value; break;
            case RelicEffect::VictoryHeal:   mods.victoryHeal   += def->value; break;
            case RelicEffect::CycleEnergy:
                mods.cycleEnergy += def->value;
                // 周期取最大而不是相加：两件同周期的邦布不该把周期叠成 6，
                // 那会让「第 3 回合」这件事变得不可预测。目前只有一只，仍是保险。
                if (def->value2 > mods.cycleTurns) {
                    mods.cycleTurns = def->value2;
                }
                break;
            case RelicEffect::EndTurnTrue:   mods.endTurnTrue   += def->value; break;
            case RelicEffect::StartBlock:    mods.startBlock    += def->value; break;
            case RelicEffect::BigHitTrue:
                // 阈值取最小、追加取累加：两件同时在场时，
                // 「更容易触发」和「触发得更痛」各自成立，不会互相抵消。
                if (mods.bigHitThreshold == 0 || def->value < mods.bigHitThreshold) {
                    mods.bigHitThreshold = def->value;
                }
                mods.bigHitTrue += def->value2;
                break;
            case RelicEffect::EmberBurstReward:
                mods.emberKillEnergy += def->value;
                mods.emberKillDraw   += def->value2;
                break;
            case RelicEffect::ComboDamageRamp: mods.comboRampCap  += def->value; break;
            case RelicEffect::StaggerEnergy:   mods.staggerEnergy += def->value; break;
        }
    }
    return mods;
}

std::vector<std::string> availableBangboos(const std::vector<std::string>& owned) {
    std::vector<std::string> out;
    for (const RelicDef& relic : relicTable()) {
        if (isEngine(relic)) {
            continue;
        }
        if (std::find(owned.begin(), owned.end(), relic.id) != owned.end()) {
            continue;
        }
        out.push_back(relic.id);
    }
    return out;
}

std::string rollRelicDrop(NodeKind kind, std::uint32_t seed,
                          const std::vector<std::string>& owned) {
    int chancePercent = 0;
    switch (kind) {
        case NodeKind::Battle: chancePercent = kBattleDropPercent; break;
        case NodeKind::Elite:  chancePercent = kEliteDropPercent; break;
        case NodeKind::Boss:
            // 首领不掉邦布，理由见上面 kBattleDropPercent 的注释：
            // 换乘节点已经固定给了一只，首领再给就是一次换层两只。
            return std::string();
        case NodeKind::Rest:
        case NodeKind::Shop:
        case NodeKind::Passage:                // 换乘节点自己发，不走这条掉落
        case NodeKind::Event:                  // 事件自己发，不走这条掉落
            return std::string();
    }

    Rng rng(seed);
    // 用高位取模，而不是 rng.range(0, 99)。这个 LCG 的低位相关性很强：
    // 连续种子拿 next() % 100 会卡成「五成整」，配置的 30% 实际只掉 25%、
    // 70% 实际只掉 50%。高位没有这个问题（200 次实测 61 / 140）。
    // 掉落率是玩家能直观感受到的东西，这里不能只写个数字就算数。
    if (static_cast<int>((rng.next() >> 11) % 100u) >= chancePercent) {
        return std::string();
    }

    // 只用「还没拿到的邦布」建池。池子空了就直接不掉，
    // 而不是回头重发一只已经有了的 —— 那等于这场战斗什么都没给。
    //
    // 音擎在这里被整个排除：它是角色固有一件，不是战利品。
    // 这条判断放在建池阶段，池子空了就是真的没得掉，语义最直。
    std::vector<std::string> pool = availableBangboos(owned);
    if (pool.empty()) {
        return std::string();
    }

    return pool[rng.range(0, static_cast<int>(pool.size()) - 1)];
}

int relicPrice(Rarity tier) {
    // 八只邦布同一个等级，所以价格也只有一档。
    // 参数保留，是为了将来真要分档时不用改所有调用点。
    (void)tier;
    return 100;
}

}
