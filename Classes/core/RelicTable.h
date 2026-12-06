#pragma once

#include "core/CardTable.h"
#include "core/MapData.h"

#include <cstdint>
#include <string>
#include <vector>

namespace ht {

// 遗物分两类，共用这一张表、这一套存档字段：
//
//   邦布  战场上捡到的。谁都能带，八只同一个等级，任意战斗都可能掉。
//   音擎  角色固有。开局就在身上，永不掉落、不进商店、不进事件。
//         靠 owner 字段区分 —— owner == None 就是邦布。
//
// 之所以不拆成两张表：聚合逻辑、存档、遗物栏全都只认「一串 id」。
// 拆表就要在四个地方各写一遍「音擎也算遗物」，那才是真的乱。
enum class RelicEffect {
    AttackBonus,     // value：伤害牌每段 +N（真伤不经过这条通道）
    TurnHeal,        // value：每回合开始回复 N 点生命
    ReduceDamage,    // value：每次受到的伤害 -N
    VictoryHeal,     // value：战斗胜利后回复 N 点生命（不溢出上限）
    CycleEnergy,     // value：回几点能量；value2：每几回合一次（第 3、6、9… 回合）
    EndTurnTrue,     // value：玩家回合结束时，随机对一个敌人造成的真伤
    StartBlock,      // value：战斗开始时的护盾（必须给在 startTurn 之后）
    BigHitTrue,      // value：阈值；value2：追加的真伤。单次伤害达到阈值才触发
    EmberBurstReward,// 音擎：烬痕结算够重（击杀或 ≥ kEmberBigBurst）时回能 + 抽牌
    ComboDamageRamp, // 音擎：每打出一张连击牌，连击牌每段 +1，封顶 value
    StaggerEnergy,   // 音擎：敌人失衡倒地时回复 value 点能量
};

// 一件遗物 = 整局生效的一条被动。
//
// 邦布的数字都刻意压在「一张牌的三分之一到一半」这个量级：
// 它们不是构筑的核心，是每一回合都在的底噪。真正改变打法的还是牌。
struct RelicDef {
    std::string id;
    std::string name;
    std::string glyph;      // 界面上的单字标记，横排时挤得下
    std::string text;       // 一句话说清它改了什么
    Rarity tier = Rarity::Uncommon;   // 八只邦布同一个等级，只影响标价与配色
    RelicEffect effect = RelicEffect::AttackBonus;
    int value = 0;

    // 第二个数值。目前只有 CycleEnergy（每几回合）和 BigHitTrue（追加伤害）用它。
    int value2 = 0;

    // 归属流派。None = 邦布，谁都能拿；
    // 非 None 的音擎只属于对应角色 —— 既不掉落，也不会被别的角色拿到。
    Keyword owner = Keyword::None;
};

inline bool isEngine(const RelicDef& relic) {
    return relic.owner != Keyword::None;
}

const RelicDef* findRelic(const std::string& id);
const std::vector<RelicDef>& relicTable();

// 一局里所有遗物折算成的修正值。
//
// Battle 只认这一个结构体，不需要知道「这一点能量是哪个邦布给的」。
// 好处是加新邦布时只改一张数据表，战斗代码一行不动。
struct RelicMods {
    int attackBonus = 0;
    int turnHeal = 0;
    int damageReduce = 0;
    int victoryHeal = 0;
    int cycleEnergy = 0;
    int cycleTurns = 0;
    int endTurnTrue = 0;
    int startBlock = 0;
    int bigHitThreshold = 0;
    int bigHitTrue = 0;
    int emberKillEnergy = 0;
    int emberKillDraw = 0;
    int comboRampCap = 0;
    int staggerEnergy = 0;

    // 全零 = 没有遗物。战斗层用它跳过一整套判断，也让「没遗物」的战斗
    // 和加遗物之前跑出完全一样的结果 —— 便于对比难度有没有被改动。
    bool empty() const {
        return attackBonus == 0 && turnHeal == 0 && damageReduce == 0 &&
               victoryHeal == 0 && cycleEnergy == 0 && cycleTurns == 0 &&
               endTurnTrue == 0 && startBlock == 0 && bigHitThreshold == 0 &&
               bigHitTrue == 0 && emberKillEnergy == 0 && emberKillDraw == 0 &&
               comboRampCap == 0 && staggerEnergy == 0;
    }
};

RelicMods buildRelicMods(const std::vector<std::string>& owned);

// 还没拿到的邦布 id，顺序按表里的原始顺序（不洗牌）。
//
// 三处在用它：普通掉落建池、事件的两选一、换乘节点的两选一。
// 三处各写一遍「跳过音擎、跳过已拥有」，迟早有一处忘了跳过音擎，
// 于是玩家在某条路上白捡到一件角色固有遗物。
//
// 返回空 = 八只全拿满了。这时候界面要压暗选项并说「已获得全部邦布」，
// 而不是发一只重复的 —— 后者等于这一格什么都没有。
std::vector<std::string> availableBangboos(const std::vector<std::string>& owned);

// 这一场战斗掉什么邦布。返回空串表示不掉。
//
// 规则：普通战 30%，精英战 60%，首领 100%（打完就通关，实际上用不到）。
// 整备点、商店和换乘节点不给，事件和换乘节点自己发。
// 只掉「还没有的」，也只掉邦布 —— 音擎是角色自带的，永远不进这个池子。
std::string rollRelicDrop(NodeKind kind, std::uint32_t seed,
                          const std::vector<std::string>& owned);

// 邦布标价。八只同一个等级，所以只有一个价。
int relicPrice(Rarity tier);

}
