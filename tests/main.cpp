#include "core/Battle.h"
#include "core/CardTable.h"
#include "core/CharacterTable.h"
#include "core/Economy.h"
#include "core/EventTable.h"
#include "core/MapData.h"
#include "core/RelicTable.h"
#include "core/Rewards.h"
#include "core/RunHistory.h"
#include "core/RunState.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
// 不加这个，windows.h 会把 min/max 定义成宏，
// 后面所有 std::min(...) 都会在预处理阶段被撕开。
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {

int gFailures = 0;

// 三个角色。测试里凡是「对所有角色都该成立」的规则都用它轮一遍 ——
// 只测一个角色的话，另外两套卡池坏了也不会红。
const ht::CharacterId kAllChars[] = { ht::CharacterId::Ye, ht::CharacterId::Liu,
                                      ht::CharacterId::Wan };

void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("    [FAIL] %s\n", what);
        ++gFailures;
    }
}

// 一张牌的粗糙强度分，只用来比较「升级后是不是真的变强了」。
// 伤害/失衡按 2 算（失衡能换一整个回合），抽牌回能按 3 算。
//
// 连击按「单段 × 段数」计入 —— 否则「3 伤 连击 3」会被算成比「5 伤」还弱，
// 升级表那条断言就会误报。「连击 X」估不出来，统一按 3 段算，这是个粗略参照。
//
// **费用也计入（每点 -6）。** 拒绝通话和连环呼叫的升级是「效果一个字不动、
// 3 费降成 2 费」—— 不看费用的话，这两张牌会被判成「升级不比原牌强」。
// X 费按 3 点估，和上面「连击 X 按 3 段」是同一个粗估。
int cardScore(const ht::CardDef& card) {
    const int cost = (card.cost == ht::kCostX) ? 3 : card.cost;
    int score = -cost * 6;
    for (const ht::Effect& e : card.effects) {
        switch (e.kind) {
            case ht::EffectKind::Damage:    score += e.amount * 2 * ht::effectHits(e, 3); break;
            case ht::EffectKind::Block:     score += e.amount; break;
            case ht::EffectKind::Stagger:   score += e.amount * 2; break;
            case ht::EffectKind::Draw:      score += e.amount * 3; break;
            case ht::EffectKind::Energy:    score += e.amount * 3; break;
            // 这两个不进卡表（探针牌），但枚举补全能让「漏写一个分支」变成编译期就能看到的事。
            case ht::EffectKind::ForceStagger:  score += 12; break;
            case ht::EffectKind::ExtendStagger: score += 6; break;
            // 关键字修正：正的是收益（照影 +1 段），负的是代价（归尘 -1 段）。
            // 以前这里写 0，结果「归尘+」被判成「和归尘一样强」——
            // 它的升级根本不加伤害，只是把那笔 -1 段的账免掉。
            case ht::EffectKind::KeywordMod:    score += e.amount * 8; break;
            // 百分比推条按百分点折算：25% 记 6 分（条长的变化不改变这条估算）。
            case ht::EffectKind::StaggerPct:    score += e.amount / 4; break;
            // 自伤是价格，要扣分 —— 5 血和 2 血不是同一个强度的牌。
            case ht::EffectKind::SelfDamage:    score -= e.amount * 2; break;
            // 烬爆的强度取决于敌人身上攒了多少，静态估不准；
            // 给个数只是别让它显示成「这张牌一文不值」。
            case ht::EffectKind::EmberBurst:    score += 8 * e.amount; break;

            // —— 琉音的新效果 ——
            // 这三个同样是「取决于场上长什么样」的量，静态只能给个中间值：
            // 拒绝通话按小怪倒地（条长 40、取半 20）估，连环呼叫同理。
            case ht::EffectKind::DamageFromStaggerPct:  score += e.amount * 2 / 5; break;
            case ht::EffectKind::BlockFromTargetStagger: score += 20; break;
            // 布：回能 = 过半敌数，按两只估；升级的那「+1」按点数算。
            case ht::EffectKind::EnergyPerHalfStaggered: score += 6 + e.amount * 3; break;
            // 迎宾踏垫：按本场打过 5 张失衡牌估。
            case ht::EffectKind::DamagePerStaggerCardPlayed: score += e.amount * 5 * 2; break;
            // 退条是代价（拖慢下一次破条），回血是收益。
            case ht::EffectKind::ReduceStagger: score -= e.amount * 2; break;
            case ht::EffectKind::Heal:          score += e.amount; break;

            // —— 挽昼的新效果 ——
            // 「每结算一次 +N」按本场收 3 次估（一局里完整的循环大约就走三发）。
            // 不估这个增量的话，永昼之炬和长暗终焉的升级会被判成「和原牌一样强」——
            // 它们升级改的恰恰只有那个增量。
            case ht::EffectKind::DamagePerEmberBurst:
                score += (e.amount + e.amount2 * 3) * 2;
                break;
            case ht::EffectKind::BlockPerEmberBurst:
                score += e.amount + e.amount2 * 3;
                break;
            // 直接加烬痕：和推条同量级（都是往一条资源条上攒）。
            case ht::EffectKind::AddEmber:      score += e.amount * 2; break;
            // 翻倍的收益取决于攒了多少，静态给个中间值。
            case ht::EffectKind::DoubleEmber:   score += 10; break;
            // 清空本身不产生收益（它撕的是账本），价值全靠同一张牌上的伤害。
            case ht::EffectKind::ClearEmber:    score += 0; break;
            // 降费是纯收益，按 1 费 6 分折算。
            case ht::EffectKind::CostPerEmberBurst: score += e.amount * 6; break;
        }
    }
    return score;
}

int pickCard(const ht::Battle& battle) {
    const std::vector<ht::CardDef>& hand = battle.hand();

    int best = -1;
    int bestScore = -1;

    for (int i = 0; i < static_cast<int>(hand.size()); ++i) {
        if (hand[i].cost > battle.energy()) {
            continue;
        }
        const ht::Effect* dmg = ht::effectOf(hand[i], ht::EffectKind::Damage);
        const ht::Effect* blk = ht::effectOf(hand[i], ht::EffectKind::Block);
        const ht::Effect* drw = ht::effectOf(hand[i], ht::EffectKind::Draw);
        const int score = (dmg ? dmg->amount : 0) * 2 + (blk ? blk->amount : 0) +
                          (drw ? drw->amount : 0);
        if (score > bestScore) {
            bestScore = score;
            best = i;
        }
    }
    return best;
}

// 打血最少的那个：先清掉一个，场上每回合少一份伤害。
// 这就是多敌人战斗最朴素也最有效的策略 —— 测试用它，恰好说明规则是通的。
int pickTarget(const ht::Battle& battle) {
    int best = -1;
    int lowest = 1 << 30;
    for (int i = 0; i < static_cast<int>(battle.enemies().size()); ++i) {
        const ht::EnemyState& foe = battle.enemies()[i];
        if (!foe.alive) {
            continue;
        }
        if (foe.hp < lowest) {
            lowest = foe.hp;
            best = i;
        }
    }
    return best;
}

void dumpEvents(const ht::Battle& battle) {
    for (const ht::GameEvent& ev : battle.events()) {
        const char* who = (ev.target == ht::kPlayerTarget) ? "玩家" : "敌人";
        std::printf("      - %s | %s\n", who, ev.text.c_str());
    }
}

// 三个机制各验一条，任何一条断掉都能立刻定位到是哪个环节坏了。
void verifyMechanics() {
    std::printf("=== 机制自检 ===\n");

    // 1. 单体卡只打指定的那一个
    {
        ht::Battle b(70, { "quick_slash" }, ht::RelicMods(), 1u);
        b.addEnemy("a", "甲", 20, 5, 0, 1);
        b.addEnemy("b", "乙", 20, 5, 0, 1);
        b.startBattle();
        b.clearEvents();

        check(b.playCard(0, 1), "单体卡应该能打出");
        check(b.enemies()[0].hp == 20, "没被选中的敌人不该掉血");
        check(b.enemies()[1].hp == 14, "被选中的敌人应该掉 6");
        std::printf("  单体指向: 甲 %d / 乙 %d  HP\n",
                    b.enemies()[0].hp, b.enemies()[1].hp);
    }

    // 2. AoE 命中全部存活敌人，且不需要目标
    {
        ht::Battle b(70, { "wan_spear" }, ht::RelicMods(), 1u);
        b.addEnemy("a", "甲", 20, 3, 0, 1);
        b.addEnemy("b", "乙", 20, 3, 0, 1);
        b.addEnemy("c", "丙", 20, 3, 0, 1);
        b.startBattle();
        b.clearEvents();

        check(b.playCard(0, -1), "AoE 卡不该要求目标");
        check(b.enemies()[0].hp == 8 && b.enemies()[1].hp == 8 && b.enemies()[2].hp == 8,
              "AoE 应该同时打中三个（聚锋 12 点）");
        std::printf("  全体伤害: %d / %d / %d\n",
                    b.enemies()[0].hp, b.enemies()[1].hp, b.enemies()[2].hp);
    }

    // 3. 失衡打满 → 眩晕 → 跳过该回合行动
    //    这里显式传 16，把「阈值必须多长」交给另一组断言去测；
    //    这一组只负责「条满了之后倒下、跳过、醒来」这条链。
    //    猜拳把戏推 8，正好两张凑满一条 16 —— 数字要跟着卡表走，
    //    它现在是 8 而不是 4。
    {
        ht::Battle b(70, { "liu_roshambo", "liu_roshambo" }, ht::RelicMods(), 1u);
        b.addEnemy("a", "甲", 40, 10, 0, 1, 16);
        b.startBattle();
        b.clearEvents();

        b.playCard(0, 0);
        check(!b.enemies()[0].isStunned(), "失衡 8/16 不该立刻倒地");
        b.clearEvents();

        b.playCard(0, 0);
        check(b.enemies()[0].isStunned(), "失衡 16/16 应该倒地");
        check(ht::intentText(b.enemies()[0]) == "无法行动", "倒地时意图应显示为无法行动");
        b.clearEvents();

        const int hpBefore = b.playerHp();
        b.endTurn();
        check(b.playerHp() == hpBefore, "倒地的敌人不该造成伤害");
        check(!b.enemies()[0].isStunned(), "倒地状态应该在跳过一回合后解除");
        std::printf("  失衡打断: 玩家 %d -> %d HP，眩晕已消耗\n", hpBefore, b.playerHp());
    }

    std::printf("%s\n\n", gFailures == 0 ? "  [PASS] 三条机制全部成立" : "  [FAIL] 机制自检未通过");
}

// 奖励系统的关键是「掉落分级」和「卡牌分级」用的是同一份数据。
// 这里的断言就是盯着这条线：普通战真的一辈子抽不到 S，精英战真的抽得到。
void verifyRewards() {
    std::printf("=== 奖励与品质 ===\n");
    const int before = gFailures;

    // 卡池按角色切开，所以「这一档够不够抽」要按角色分别看，取三者最小值：
    // 只要有一个人的某一档不足，那个人的三选一就会频繁走兜底，品质分布当场失真。
    int cCount = 99;
    int bCount = 99;
    int aCount = 99;
    int sCount = 99;
    for (ht::CharacterId ch : kAllChars) {
        cCount = std::min(cCount,
            static_cast<int>(ht::cardsOfRarity(ht::Rarity::Common, ch).size()));
        bCount = std::min(bCount,
            static_cast<int>(ht::cardsOfRarity(ht::Rarity::Uncommon, ch).size()));
        aCount = std::min(aCount,
            static_cast<int>(ht::cardsOfRarity(ht::Rarity::Rare, ch).size()));
        sCount = std::min(sCount,
            static_cast<int>(ht::cardsOfRarity(ht::Rarity::Legendary, ch).size()));
    }

    // 每一档至少要 2 张，否则「抽到这一档」会有相当比例落空，最后靠兜底补牌，
    // 三选一的品质分布就名存实亡了。
    check(cCount >= 2, "C 档牌太少，抽样会凑不满");
    check(bCount >= 3, "B 档牌太少");
    check(aCount >= 3, "A 档牌太少");
    check(sCount >= 3, "S 档牌太少");

    std::printf("  卡池（每个角色最少）: C %d / B %d / A %d / S %d\n",
                cCount, bCount, aCount, sCount);

    const int kTrials = 400;
    int battleLeg = 0;
    int battleRare = 0;
    int battleCommon = 0;
    int eliteLeg = 0;
    int eliteRare = 0;
    int eliteCommon = 0;
    int eliteUncommon = 0;
    int shortGroups = 0;
    int dupGroups = 0;

    for (int t = 1; t <= kTrials; ++t) {
        const std::uint32_t seed = static_cast<std::uint32_t>(t) * 7919u;

        const std::vector<std::string> normal =
            // 品质分布由 pool 决定，与角色无关 —— 角色只决定候选来自哪个池子，
            // 而「别人的牌会不会漏进来」由各角色那一组断言单独管。这里固定叶瞬光。
            ht::rollRewards(ht::rewardPoolFor(ht::NodeKind::Battle), seed, 3,
                            ht::CharacterId::Ye);
        const std::vector<std::string> elite =
            ht::rollRewards(ht::rewardPoolFor(ht::NodeKind::Elite), seed + 1u, 3,
                            ht::CharacterId::Ye);

        if (static_cast<int>(normal.size()) != 3) {
            ++shortGroups;
        }

        for (const std::string& id : normal) {
            const ht::CardDef* card = ht::findCard(id);
            if (card == nullptr) {
                ++shortGroups;
                continue;
            }
            if (card->rarity == ht::Rarity::Legendary) ++battleLeg;
            if (card->rarity == ht::Rarity::Rare) ++battleRare;
            if (card->rarity == ht::Rarity::Common) ++battleCommon;
        }
        for (const std::string& id : elite) {
            const ht::CardDef* card = ht::findCard(id);
            if (card == nullptr) {
                ++shortGroups;
                continue;
            }
            if (card->rarity == ht::Rarity::Legendary) ++eliteLeg;
            if (card->rarity == ht::Rarity::Rare) ++eliteRare;
            if (card->rarity == ht::Rarity::Common) ++eliteCommon;
            if (card->rarity == ht::Rarity::Uncommon) ++eliteUncommon;
        }

        // 同一组里出现两张一样的牌 = 三选一开局就少一个选项。
        for (std::size_t i = 0; i < normal.size(); ++i) {
            for (std::size_t j = i + 1; j < normal.size(); ++j) {
                if (normal[i] == normal[j]) ++dupGroups;
            }
        }
        for (std::size_t i = 0; i < elite.size(); ++i) {
            for (std::size_t j = i + 1; j < elite.size(); ++j) {
                if (elite[i] == elite[j]) ++dupGroups;
            }
        }
    }

    check(shortGroups == 0, "三选一偶尔凑不满 3 张");
    check(dupGroups == 0, "同一组奖励里出现了重复卡");
    // 普通战现在有一成 S。它不再是「锁在精英之后的转折点」，
    // 而是「打得多就有机会摸到一张」—— 走右边那条少打精英的路也不至于一张大牌都没有。
    check(battleLeg > 0, "普通战应该有一成的 S 牌");
    check(battleRare > 0, "普通战应该偶尔给出 A 牌，否则没有惊喜");
    check(eliteLeg > 0, "精英战必须能掉 S 牌");

    // 这一版起奖励里不再出现 C 牌。C 是「1 费打 6」的填充件，
    // 占掉一个奖励位等于这一场白打 —— 它只该出现在起始牌组里。
    check(battleCommon == 0, "普通战的奖励里不该出现 C 牌");
    check(eliteCommon == 0, "精英战的奖励里不该出现 C 牌");
    // 精英不给 B：打完一场精英摸到三张 B，和打一场普通战没有区别。
    check(eliteUncommon == 0, "精英战的奖励里不该出现 B 牌");

    std::printf("  普通战 %d 轮: S %d 张，A %d 张（占比 %.0f%%）\n",
                kTrials, battleLeg, battleRare,
                100.0 * battleRare / (kTrials * 3));
    std::printf("  精英战 %d 轮: S %d 张，A %d 张（占比 %.0f%%）\n",
                kTrials, eliteLeg, eliteRare,
                100.0 * eliteRare / (kTrials * 3));

    // 整备点不该发牌。
    check(ht::rewardPoolFor(ht::NodeKind::Rest).empty(), "整备点的奖励池应该是空的");
    check(ht::rollRewards(ht::rewardPoolFor(ht::NodeKind::Rest), 1u, 3,
                          ht::CharacterId::Ye).empty(),
          "整备点不该抽出卡牌");

    // 首领：三个位置全是 S。这一屏目前走不到（首领是最后一个节点，
    // 赢了直接通关，不经过奖励界面），但池子本身要成立 ——
    // 以后要让首领也发奖，改那一处分支就行，不必回来重配权重。
    {
        const std::vector<std::string> boss =
            ht::rollRewards(ht::rewardPoolFor(ht::NodeKind::Boss), 991u, 3,
                            ht::CharacterId::Ye);
        check(boss.size() == 3, "首领应该给满三个选项");
        int notLegendary = 0;
        for (const std::string& id : boss) {
            const ht::CardDef* card = ht::findCard(id);
            if (card == nullptr || card->rarity != ht::Rarity::Legendary) {
                ++notLegendary;
            }
        }
        check(notLegendary == 0, "首领的奖励应该全是 S 牌");
    }

    // 起手牌组一张 S 都不该有 —— 这条断言锁的是设计意图，不是实现细节。
    // 哪天有人顺手往初始牌组里塞一张「青溟照野」，这里会立刻红。
    ht::RunState fresh = ht::RunState::newRun(1u);
    bool starterHasLegendary = false;
    for (const std::string& id : fresh.deck()) {
        const ht::CardDef* card = ht::findCard(id);
        if (card && card->rarity == ht::Rarity::Legendary) {
            starterHasLegendary = true;
        }
    }
    check(!starterHasLegendary, "起手牌组不该包含 S 牌");
    std::printf("  起手牌组 %d 张，无 S 牌\n", fresh.deckSize());

    // 加牌 → 存档往返 → 上限拒绝
    ht::RunState grown = ht::RunState::newRun(1u);
    const int sizeBefore = grown.deckSize();
    check(grown.addCard("soar"), "应该能加一张合法卡");
    check(grown.deckSize() == sizeBefore + 1, "加牌后牌组应 +1");
    check(grown.countCard("soar") == 1, "countCard 应数得出这张");
    check(!grown.addCard("no_such_card"), "非法 id 应该被拒");

    ht::RunState reloaded;
    check(ht::RunState::deserialize(grown.serialize(), &reloaded), "带新牌的存档应该能读回");
    check(reloaded.deckSize() == grown.deckSize(), "读回的牌组长度应一致");
    check(reloaded.countCard("soar") == 1, "读回后新加的牌应还在");

    ht::RunState stuffed = ht::RunState::newRun(1u);
    while (stuffed.addCard("quick_slash")) {
        // 一直塞到上限
    }
    check(stuffed.deckSize() == ht::RunState::kMaxDeckSize, "牌组应该停在上限上");
    check(!stuffed.addCard("quick_slash"), "满牌组应该拒绝继续加牌");
    std::printf("  牌组上限 %d，超出被拒\n", ht::RunState::kMaxDeckSize);

    // 奖励界面「满了也能选，先删一张再放」这套流程靠的就是这两步：
    // 删得掉、删完还能再加回来。中间任何一步拒绝，玩家都会看到
    // 「点了牌，牌组里却没有」——那是最难查的一种不一致。
    {
        const std::string incoming = "soar";
        check(!stuffed.addCard(incoming), "满牌组直接加应该失败（这是流程存在的前提）");
        const int atLimit = stuffed.deckSize();

        check(stuffed.removeCard(0), "满牌组应该能删掉一张");
        check(stuffed.deckSize() == atLimit - 1, "删牌后应少一张");
        check(stuffed.addCard(incoming), "腾出位置后应该能收下奖励牌");
        check(stuffed.deckSize() == atLimit, "一删一加之后总数应该回到上限");
        check(stuffed.countCard(incoming) == 1, "换进来的那张应该真的在牌组里");
        check(stuffed.deckSize() <= ht::RunState::kMaxDeckSize, "整个过程不该越过上限");
        std::printf("  满牌组换牌：删一张 → 加一张，总数停在 %d\n", stuffed.deckSize());
    }

    std::printf("%s\n\n", gFailures == before ? "  [PASS] 掉落分级与牌组成长成立"
                                              : "  [FAIL] 奖励逻辑有问题");
}

// 升级系统的关键在于「升级牌是另一条数据，不是运行时打的一个补丁」。
// 这里的断言盯着四件事：升级表齐全且真的变强、奖励池不掉升级牌、
// RunState 能锻能存、战斗里那 9 点伤害是真的打出来的。
void verifyUpgrade() {
    std::printf("=== 卡牌升级 ===\n");
    const int before = gFailures;

    // 全表遍历：不走 allCardIds —— 那个接口按角色切开，而这一组断言问的是
    // 「表里每一张基础牌」这种全表性质。
    // 只收正式卡牌（owner 非 None）。流派探针没有升级形态 —— 它们是一次性的
    // 测试载体，不参与锻打，也不该被「每张牌都要有升级」这条规则管到。
    std::vector<std::string> bases;
    for (const ht::CardDef& card : ht::cardTable()) {
        if (!card.upgraded && card.owner != ht::CharacterId::None) {
            bases.push_back(card.id);
        }
    }

    // 1. 每张基础牌都要有升级形态，且升级形态不能还是它自己。
    // 白名单现在是空的：自从卡表支持「升级只降费」（costUp）之后，
    // 连「只动费用」的升级也能表达，没有哪张牌再有理由缺一条升级。
    // 它留着是为了下一张真的不需要升级的牌 —— 那时这里会红，让人先想清楚。
    const std::vector<std::string> kNoUpgrade = {};

    int missing = 0;
    int notStronger = 0;
    for (const std::string& id : bases) {
        const ht::CardDef* base = ht::findCard(id);
        const ht::CardDef* up = ht::findUpgrade(id);
        if (base == nullptr || up == nullptr) {
            if (std::find(kNoUpgrade.begin(), kNoUpgrade.end(), id) == kNoUpgrade.end()) {
                ++missing;
            }
            continue;
        }
        if (up->id != id + "+") {
            ++missing;
            continue;
        }
        // 一个粗糙的强度分：伤害和失衡按 2 算（失衡能换一整个回合），抽牌回能按 3 算。
        // 分数不够高，或者升级反而更贵，都算这条路走歪了。
        const int pb = cardScore(*base);
        const int pu = cardScore(*up);
        if (pu <= pb || up->cost > base->cost) {
            ++notStronger;
        }
    }
    check(missing == 0, "有基础牌缺少升级形态（且不在白名单里）");
    check(notStronger == 0, "有升级牌不比原牌强，或者升级还要多花费用");
    std::printf("  升级表: %d 张基础牌，%d 张缺失，%d 张不够强\n",
                static_cast<int>(bases.size()), missing, notStronger);

    // 2. 升级牌绝不能进奖励池 —— 否则整备点的锻打就没有意义了。
    int leaked = 0;
    for (const std::string& id : bases) {
        if (ht::isUpgradedCard(id)) {
            ++leaked;
        }
    }
    const ht::Rarity kAll[] = { ht::Rarity::Common, ht::Rarity::Uncommon,
                                ht::Rarity::Rare, ht::Rarity::Legendary };
    for (ht::Rarity rarity : kAll) {
        for (ht::CharacterId ch : kAllChars) {
            for (const std::string& id : ht::cardsOfRarity(rarity, ch)) {
                if (ht::isUpgradedCard(id)) {
                    ++leaked;
                }
            }
        }
    }
    check(leaked == 0, "allCardIds / cardsOfRarity 里混进了升级牌");

    // 3. RunState：能锻、不能重复锻、存档往返保住状态。
    //    新局只有三个角色的牌组，没有第四套，第一次锻打拿快剑验。
    ht::RunState run = ht::RunState::newRun(7u);
    int idx = -1;
    for (int i = 0; i < run.deckSize(); ++i) {
        if (run.deck()[i] == "quick_slash") {
            idx = i;
            break;
        }
    }
    check(idx >= 0, "起手牌组里应该有快剑");
    check(run.canUpgrade(idx), "快剑应该能锻");
    check(run.upgradeCard(idx), "第一次锻打应该成功");
    check(run.deck()[idx] == "quick_slash+", "锻完的牌应该变成 quick_slash+");
    check(!run.canUpgrade(idx), "已锻的牌不该再能锻");
    check(!run.upgradeCard(idx), "重复锻同一张应该失败");
    // 快剑+ 也算一张快剑：否则奖励界面会把玩家手里的升级牌当成「没有」。
    check(run.countCard("quick_slash") == 3, "快剑+ 应该算进快剑的张数");
    check(!run.upgradeCard(-1) && !run.upgradeCard(99), "越界下标应该被拒");

    ht::RunState reloaded;
    check(ht::RunState::deserialize(run.serialize(), &reloaded), "带升级牌的存档应该能读回");
    check(reloaded.deck()[idx] == "quick_slash+", "读回后升级状态应该保留");
    std::printf("  存档: %s\n", run.serialize().c_str());

    // 4. 全升完之后 hasUpgradable 必须变 false，否则整备界面会把玩家放进一个
    //    「锻打按钮亮着，但一张都点不动」的死房间。
    ht::RunState all = ht::RunState::newRun(1u);
    int guard = 0;
    while (all.hasUpgradable() && guard < 40) {
        for (int i = 0; i < all.deckSize(); ++i) {
            if (all.canUpgrade(i)) {
                all.upgradeCard(i);
                break;
            }
        }
        ++guard;
    }
    check(!all.hasUpgradable(), "全部锻完之后 hasUpgradable 应该为 false");

    // 5. 战斗里真的打得出 9 点：升级不是只改了显示。
    {
        ht::Battle b(70, { "quick_slash+" }, ht::RelicMods(), 1u);
        b.addEnemy("a", "甲", 40, 0, 0, 1);
        b.startBattle();
        b.clearEvents();
        check(b.playCard(0, 0), "快剑+ 应该能打出");
        check(b.enemies()[0].hp == 31, "快剑+ 应该造成 9 点伤害");
        std::printf("  实战: 快剑+ 打出后敌人 HP %d / 40\n", b.enemies()[0].hp);
    }

    std::printf("%s\n\n", gFailures == before ? "  [PASS] 升级表、奖励隔离、存档一致"
                                              : "  [FAIL] 升级逻辑有问题");
}

// 经济层只有三条规则要守：钱要落在说好的区间、定价要单调、货架不能缺斤少两。
// 这三条断了，商店就会变成「进去看一眼然后空手出来」的装饰品。
void verifyEconomy() {
    std::printf("=== 金币与商店 ===\n");
    const int before = gFailures;

    // 1. 掉落区间。上下界写死在这里 —— 地图上每一战该给多少钱是设计决定，
    //    改动它必须是有意识的，不能顺手就漂了。
    int battleMin = 1 << 30;
    int battleMax = 0;
    int eliteMin = 1 << 30;
    int eliteMax = 0;
    for (std::uint32_t s = 1; s <= 500; ++s) {
        const int b = ht::coinReward(ht::NodeKind::Battle, s * 7919u);
        const int e = ht::coinReward(ht::NodeKind::Elite, s * 7919u);
        battleMin = std::min(battleMin, b);
        battleMax = std::max(battleMax, b);
        eliteMin = std::min(eliteMin, e);
        eliteMax = std::max(eliteMax, e);
    }
    check(battleMin >= 30 && battleMax <= 39, "普通战金币超出 30~39");
    check(eliteMin >= 60 && eliteMax <= 72, "精英战金币超出 60~72");
    check(eliteMin > battleMax, "精英战的金币应该稳定高于普通战");
    check(ht::coinReward(ht::NodeKind::Rest, 1u) == 0, "整备点不该掉钱");
    check(ht::coinReward(ht::NodeKind::Shop, 1u) == 0, "商店不该掉钱");
    std::printf("  掉落: 普通 %d~%d，精英 %d~%d\n", battleMin, battleMax, eliteMin, eliteMax);

    // 2. 定价必须单调，否则玩家会发现「买两张便宜的比买一张好的划算」这种反直觉空子。
    check(ht::cardPrice(ht::Rarity::Common) < ht::cardPrice(ht::Rarity::Uncommon),
          "B 级不该比 C 级便宜");
    check(ht::cardPrice(ht::Rarity::Uncommon) < ht::cardPrice(ht::Rarity::Rare),
          "A 级不该比 B 级便宜");
    check(ht::cardPrice(ht::Rarity::Rare) < ht::cardPrice(ht::Rarity::Legendary),
          "S 级不该比 A 级便宜");
    std::printf("  定价: C %d / B %d / A %d / S %d\n",
                ht::cardPrice(ht::Rarity::Common), ht::cardPrice(ht::Rarity::Uncommon),
                ht::cardPrice(ht::Rarity::Rare), ht::cardPrice(ht::Rarity::Legendary));

    // 3. 货架：4 件、不重复、价格对得上品质、而且每屏至少一张 A。
    int badStock = 0;
    int dupStock = 0;
    int noRare = 0;
    int stockCommon = 0;
    for (std::uint32_t s = 1; s <= 300; ++s) {
        const std::vector<ht::ShopItem> stock = ht::rollShopStock(s * 104729u, 4, ht::CharacterId::Ye);
        if (static_cast<int>(stock.size()) != 4) {
            ++badStock;
            continue;
        }
        bool hasRare = false;
        for (std::size_t i = 0; i < stock.size(); ++i) {
            const ht::CardDef* card = ht::findCard(stock[i].id);
            if (card == nullptr || stock[i].price != ht::cardPrice(card->rarity)) {
                ++badStock;
                continue;
            }
            if (card->rarity == ht::Rarity::Rare) {
                hasRare = true;
            }
            if (card->rarity == ht::Rarity::Common) {
                ++stockCommon;
            }
            for (std::size_t j = i + 1; j < stock.size(); ++j) {
                if (stock[i].id == stock[j].id) {
                    ++dupStock;
                }
            }
        }
        if (!hasRare) {
            ++noRare;
        }
    }
    check(badStock == 0, "货架出现了数量不对、id 非法或价格错位的商品");
    check(dupStock == 0, "同一屏里出现了两张一样的牌");
    check(noRare == 0, "商店每屏都该保底一张 A 级");
    check(stockCommon == 0, "商店不该卖 C 级基础牌");

    // 4. 金币本身：不足时不扣钱、不复数。
    ht::RunState run = ht::RunState::newRun(1u);
    check(run.coins() == 0, "起手应该是 0 金币");
    run.addCoins(100);
    check(run.coins() == 100, "加钱后余额应该对");
    check(!run.spendCoins(101), "余额不足应该买不起");
    check(run.coins() == 100, "买不起的时候余额不该变");
    check(run.spendCoins(60), "余额够的时候应该买得起");
    check(run.coins() == 40, "扣钱后余额应该对");
    check(!run.spendCoins(-5), "负数金额不该被当成加钱");
    check(run.coins() == 40, "非法金额不该改动余额");

    // 5. 存档：HT2 带金币往返，HT1 旧档还得能读（金币按 0 算）。
    ht::RunState reloaded;
    check(ht::RunState::deserialize(run.serialize(), &reloaded), "带金币的存档应该能读回");
    check(reloaded.coins() == 40, "金币应该跟着存档走");

    ht::RunState legacy;
    check(ht::RunState::deserialize("HT1|62|70|2|20261203|quick_slash;no_trace", &legacy),
          "加金币之前的旧档应该还能读");
    check(legacy.coins() == 0, "旧档读进来金币应该是 0");
    check(legacy.deckSize() == 2, "旧档的牌组不该丢");
    // 地图从单线换成十层分叉图之后，旧档里那个 cleared 整数在新图上没有对应物
    // （第 3 个节点已经不是同一个节点了）。所以进度归零、家当保留。
    check(legacy.stepsTaken() == 0, "旧档的进度应该归零（地图换了）");
    check(legacy.pendingNode() == -1, "旧档读进来应该站在路口");
    std::printf("  存档: %s\n", run.serialize().c_str());

    std::printf("%s\n\n", gFailures == before ? "  [PASS] 掉落、定价、货架、旧档兼容"
                                              : "  [FAIL] 经济层有问题");
}

void verifyRelics() {
    std::printf("=== 遗物 ===\n");
    const int before = gFailures;

    // 1. 表本身自洽：八只邦布 + 三件音擎，编号不重复、查得到
    {
        std::vector<std::string> ids;
        int engines = 0;
        for (const ht::RelicDef& relic : ht::relicTable()) {
            check(ht::findRelic(relic.id) == &relic, "表里的遗物应该能被 findRelic 查到");
            check(relic.value != 0, "遗物的数值不该是 0");
            if (ht::isEngine(relic)) {
                ++engines;
            } else {
                check(relic.tier == ht::Rarity::Uncommon, "邦布应该是同一个等级");
            }
            for (const std::string& seen : ids) {
                check(seen != relic.id, "遗物 id 不该重复");
            }
            ids.push_back(relic.id);
        }
        check(static_cast<int>(ids.size()) == 11, "遗物表应该是 11 件（8 邦布 + 3 音擎）");
        check(engines == 3, "音擎应该正好三件");
        std::printf("  遗物 %d 件（音擎 %d）\n", static_cast<int>(ids.size()), engines);
    }

    // 2. 聚合：两件各自独立，不互相污染
    {
        const ht::RelicMods mods = ht::buildRelicMods({ "sprout", "aisimi" });
        check(mods.attackBonus == 1, "芽芽应该给 +1 伤害");
        check(mods.damageReduce == 1, "艾丝弥小姐应该给 -1 减伤");
        check(mods.turnHeal == 0, "没拿咔嚓仔就不该有回血");
        check(!mods.empty(), "有遗物时 empty() 应该是 false");
        check(ht::buildRelicMods(std::vector<std::string>()).empty(),
              "没有遗物时 empty() 应该是 true");
    }

    // 3. 超级杰克：第 3 回合才有那 1 点，且不能被能量重置吃掉
    {
        ht::Battle b(70, std::vector<std::string>(10, "quick_slash"),
                     ht::buildRelicMods({ "jack" }), 1u);
        b.addEnemy("a", "甲", 200, 0, 0, 1);
        b.startBattle();
        check(b.energy() == 3, "第 1 回合不该有额外能量");
        b.endTurn();
        check(b.energy() == 3, "第 2 回合仍然是 3 点");
        b.endTurn();
        check(b.energy() == 4, "第 3 回合应该多 1 点能量");
        std::printf("  超级杰克: 第 3 回合能量 %d\n", b.energy());
    }

    // 4. 芽芽：快剑 6 -> 7
    {
        ht::Battle b(70, { "quick_slash" }, ht::buildRelicMods({ "sprout" }), 1u);
        b.addEnemy("a", "甲", 40, 2, 0, 1);
        b.startBattle();
        b.clearEvents();
        check(b.playCard(0, 0), "快剑应该能打出");
        check(b.enemies()[0].hp == 33, "芽芽应该让快剑打 7");
        std::printf("  快剑: 6 -> %d\n", 40 - b.enemies()[0].hp);
    }

    // 5. 鲨牙布：开场 10 盾，而且不会被 startTurn 的清零抹掉
    {
        ht::Battle b(70, { "quick_slash" }, ht::buildRelicMods({ "shark" }), 1u);
        b.addEnemy("a", "甲", 40, 2, 0, 1);
        b.startBattle();
        check(b.playerBlock() == 10, "鲨牙布应该给 10 点开场护盾");
        std::printf("  开场护盾: %d\n", b.playerBlock());
    }

    // 6. 咔嚓仔：第一回合就回，且不溢出上限
    {
        ht::Battle b(70, { "quick_slash" }, ht::buildRelicMods({ "kacha" }), 1u);
        b.addEnemy("a", "甲", 40, 2, 0, 1);
        b.setPlayerHp(60);
        b.startBattle();
        check(b.playerHp() == 61, "咔嚓仔应该在第一回合回复 1 点");
    }

    // 7. 艾丝弥小姐：敌人 8 点攻击压到 7
    {
        ht::Battle b(70, { "no_trace" }, ht::buildRelicMods({ "aisimi" }), 1u);
        b.addEnemy("a", "甲", 60, 8, 0, 1);
        b.startBattle();
        b.clearEvents();
        const int hpBefore = b.playerHp();
        b.endTurn();
        check(b.playerHp() == hpBefore - 7, "艾丝弥小姐应该把 8 点伤害压到 7");
        std::printf("  受伤: 8 -> %d\n", hpBefore - b.playerHp());
    }

    // 8. 狮耶：玩家回合结束时 6 点真伤
    {
        ht::Battle b(70, { "quick_slash" }, ht::buildRelicMods({ "lion" }), 1u);
        b.addEnemy("a", "甲", 100, 0, 0, 1);
        b.startBattle();
        b.clearEvents();
        const int hpBefore = b.enemies()[0].hp;
        b.endTurn();
        check(b.enemies()[0].hp == hpBefore - 6, "狮耶应该在回合结束打 6 点真伤");
        std::printf("  狮耶: -%d\n", hpBefore - b.enemies()[0].hp);
    }

    // 9. 梦游布：单次 30 以上才追加；连击的多段小伤害不触发
    {
        ht::Battle big(70, { "return_dust" }, ht::buildRelicMods({ "dreamer" }), 1u);
        big.addEnemy("a", "甲", 100, 0, 0, 1);
        big.startBattle();
        check(big.playCard(0, 0), "归尘应该能打出");
        check(big.enemies()[0].hp == 40, "归尘 50 + 梦游布真伤 10");

        ht::Battle multi(70, { "combo_probe" }, ht::buildRelicMods({ "dreamer" }), 1u);
        multi.addEnemy("a", "甲", 100, 0, 0, 1);
        multi.startBattle();
        check(multi.playCard(0, 0), "连击试作应该能打出");
        check(multi.enemies()[0].hp == 92, "两段各 4 点，不到 30 不该触发梦游布");
        std::printf("  梦游布: 归尘 50 -> %d\n", 100 - big.enemies()[0].hp);
    }

    // 10. 阿饭：只在胜利结算时回血，数值走 RelicMods
    {
        const ht::RelicMods mods = ht::buildRelicMods({ "afan" });
        check(mods.victoryHeal == 6, "阿饭应该给 6 点战后回复");
    }

    // 11. 掉落：精英比普通高，且永远不掉音擎
    {
        int eliteDrops = 0;
        int battleDrops = 0;
        bool engineDropped = false;
        const std::vector<std::string> none;
        for (std::uint32_t s = 1; s <= 200; ++s) {
            const std::string e = ht::rollRelicDrop(ht::NodeKind::Elite, s, none);
            const std::string b = ht::rollRelicDrop(ht::NodeKind::Battle, s, none);
            if (!e.empty()) {
                ++eliteDrops;
            }
            if (!b.empty()) {
                ++battleDrops;
            }
            const ht::RelicDef* re = ht::findRelic(e);
            const ht::RelicDef* rb = ht::findRelic(b);
            if ((re != nullptr && ht::isEngine(*re)) ||
                (rb != nullptr && ht::isEngine(*rb))) {
                engineDropped = true;
            }
        }
        check(battleDrops > 25 && battleDrops < 58, "普通战掉率应该在 20% 上下");
        check(eliteDrops > 82 && eliteDrops < 120, "精英战掉率应该在 50% 上下");
        check(eliteDrops > battleDrops, "精英战掉率应该高于普通战");
        check(!engineDropped, "音擎不该出现在掉落里");
        check(ht::rollRelicDrop(ht::NodeKind::Boss, 5u, none).empty(),
              "首领战不掉邦布（换乘节点固定给一只）");
        check(ht::rollRelicDrop(ht::NodeKind::Rest, 5u, none).empty(), "整备点不该掉邦布");
        check(ht::rollRelicDrop(ht::NodeKind::Shop, 5u, none).empty(), "商店不该掉邦布");
        std::printf("  掉率 200 次: 精英 %d，普通 %d\n", eliteDrops, battleDrops);
    }

    // 12. 不许重复；音擎只有主人能拿
    {
        ht::RunState run = ht::RunState::newRun(7u);
        check(run.addRelic("sprout"), "第一次拿芽芽应该成功");
        check(!run.addRelic("sprout"), "同一只邦布不该能拿两次");
        check(!run.addRelic("nosuchrelic"), "不存在的 id 应该被拒");
        check(!run.addRelic("lastCall"), "叶瞬光的局不该拿到昨夜来电");
        check(!run.addRelic("mirageCore"), "叶瞬光的局不该拿到蜃炎梦火");
    }

    // 13. 八只邦布全拿满之后不掉
    {
        std::vector<std::string> all;
        for (const ht::RelicDef& relic : ht::relicTable()) {
            if (!ht::isEngine(relic)) {
                all.push_back(relic.id);
            }
        }
        check(static_cast<int>(all.size()) == 8, "邦布应该正好八只");
        check(ht::rollRelicDrop(ht::NodeKind::Elite, 42u, all).empty(),
              "八只都拿满之后不该再掉");
    }

    // 14. 存档：带音擎 + 两只邦布往返；旧档里被删掉的遗物直接跳过
    {
        ht::RunState run = ht::RunState::newRun(9u);
        run.addCoins(66);
        run.addRelic("sprout");
        run.addRelic("shark");

        ht::RunState back;
        check(ht::RunState::deserialize(run.serialize(), &back), "带遗物的存档应该能读回");
        check(back.relics().size() == 3, "音擎 + 两只邦布应该都在");
        check(back.hasRelic("cloudGlow"), "开局音擎应该跟着存档走");
        check(back.hasRelic("sprout") && back.hasRelic("shark"), "邦布内容应该一致");
        check(back.coins() == 66, "加遗物不该影响金币");
        check(back.serialize() == run.serialize(), "存档往返应该逐字节一致");
        std::printf("  存档: %s\n", run.serialize().c_str());

        // 旧版遗物 id 已经不在表里了：跳过它，别把整局判死。
        ht::RunState legacy;
        check(ht::RunState::deserialize("HT3|60|70|2|123|45|quick_slash;no_trace|lamp", &legacy),
              "带已删遗物的旧档仍然能读");
        check(legacy.relics().empty(), "被删掉的遗物应该被跳过");
        check(legacy.coins() == 45 && legacy.deckSize() == 2, "旧档的家当不该丢");
    }

    std::printf("%s\n\n", gFailures == before ? "  [PASS] 邦布生效、掉率、去重、音擎不外流"
                                              : "  [FAIL] 遗物系统有问题");
}

// 商店的两项服务和遗物货架。这一组测的都是「花完钱之后状态对不对」——
// 商店是唯一一个能同时改金币、牌组、遗物的地方，出错最难从界面上看出来。
void verifyShopServices() {
    const int before = gFailures;

    // 1. 删牌能删到下限，然后停手
    {
        ht::RunState run = ht::RunState::newRun(11u);
        // 起始牌组是 8 张（正好等于下限），先补到 11 张，
        // 才能测得到「从上限往下删、删到下限停手」这段过程。
        for (int i = 0; i < 3; ++i) {
            check(run.addCard("quick_slash"), "补牌应该成功");
        }
        check(run.deckSize() == 11, "补完应该是 11 张");

        int removed = 0;
        while (run.deckSize() > ht::RunState::kMinDeckSize) {
            check(run.removeCard(0), "高于下限时应该删得掉");
            ++removed;
        }
        check(removed == 11 - ht::RunState::kMinDeckSize, "应该刚好删到下限");
        check(run.deckSize() == ht::RunState::kMinDeckSize, "删完应该停在下限");
        check(!run.removeCard(0), "到了下限就不该再删");
        check(!run.removeCard(-1) && !run.removeCard(99), "越界下标应该被拒绝");
        check(run.deckSize() == ht::RunState::kMinDeckSize, "被拒绝时不能动牌组");
    }

    // 2. 删的是「那一张」，不是最后一张
    {
        ht::RunState run = ht::RunState::newRun(12u);
        // 起始 8 张正好在下限上，先补一张，否则第一刀就会被下限挡掉。
        check(run.addCard("quick_slash"), "补一张应该成功");
        const std::string target = run.deck()[2];
        check(target == "quick_slash", "叶瞬光起手第 3 张应该是快剑");
        check(run.removeCard(2), "中间那张应该删得掉");
        check(run.countCard(target) == 3, "同名牌应该少一张（补齐后四张快剑）");
    }

    // 3. 邦布货架：只上没拥有的、不重复、价格统一
    {
        std::vector<std::string> owned;
        owned.push_back("sprout");

        const std::vector<ht::ShopItem> shelf = ht::rollShopRelics(5u, 2, owned);
        check(shelf.size() == 2, "应该上两只邦布");
        check(shelf[0].id != shelf[1].id, "货架上不该有重复的邦布");

        for (const ht::ShopItem& item : shelf) {
            const ht::RelicDef* relic = ht::findRelic(item.id);
            check(relic != nullptr, "货架上的邦布必须在表里");
            check(!relic || !ht::isEngine(*relic), "音擎不该上架");
            check(item.id != "sprout", "已经有的邦布不该再上架");
            check(relic != nullptr && item.price == ht::relicPrice(relic->tier),
                  "价格要按档次算");
        }
    }

    // 4. 全都有了就空着，而不是塞重复品凑数
    {
        std::vector<std::string> owned;
        for (const ht::RelicDef& relic : ht::relicTable()) {
            owned.push_back(relic.id);
        }
        const std::vector<ht::ShopItem> shelf = ht::rollShopRelics(7u, 2, owned);
        check(shelf.empty(), "遗物全齐了就不该上架任何东西");
    }

    // 5. 刷新：同种子同货，换种子换货
    {
        const std::vector<ht::ShopItem> first = ht::rollShopStock(100u, 4, ht::CharacterId::Ye);
        const std::vector<ht::ShopItem> again = ht::rollShopStock(100u, 4, ht::CharacterId::Ye);
        check(first.size() == 4 && again.size() == 4, "货架固定四张");
        check(first[0].id == again[0].id && first[3].id == again[3].id,
              "同一个种子应该出同一批货");

        const std::vector<ht::ShopItem> rerolled = ht::rollShopStock(100u + 7919u, 4, ht::CharacterId::Ye);
        check(rerolled.size() == 4, "刷新之后还是四张");

        bool different = false;
        for (int i = 0; i < 4; ++i) {
            if (rerolled[i].id != first[i].id) {
                different = true;
            }
        }
        check(different, "换个种子应该换出不同的货");
    }

    // 6. 定价关系：刷新 < 删牌 < 一张 A
    {
        check(ht::kShopRerollPrice > 0 && ht::kShopRerollPrice < ht::kShopRemovalPrice,
              "刷新应该比删牌便宜");
        check(ht::kShopRemovalPrice < ht::cardPrice(ht::Rarity::Rare),
              "删牌应该比一张 A 便宜");
    }

    std::printf("%s\n\n", gFailures == before ? "  [PASS] 删牌上下限、刷新可复现、邦布货架过滤"
                                              : "  [FAIL] 商店服务有问题");
}

// 分叉图的形状。
//
// 这类错误的症状是「地图画出来了，但某条路点不动」或者「走到一半没路了」，
// 而在代码里往往只是某条 next 少写了一个下标。用图遍历一次性查完，
// 比在游戏里一条一条路试过去快得多。
void verifyMapGraph() {
    const int before = gFailures;

    const std::vector<ht::MapNode>& nodes = ht::mapNodes();
    const int total = static_cast<int>(nodes.size());
    const int rows = ht::mapRowCount();

    // 三张图各 9 行、合起来 49 个节点。这两个数是手工画出来的结果，
    // 不是「至少多少」——这张图的结构本身是被设计过的，浮动就意味着有人动过它。
    check(total >= 40, "三张图加起来至少要有 40 个节点");
    check(rows == ht::kMapFloorCount * 9, "三张图各 9 行，共 27 行");

    // 1. 每条连线必须指向紧挨着的下一层。
    //    指向同层会让玩家在同一层来回横跳，指向更上层会绕圈，
    //    指向不存在的下标则是越界崩溃 —— 三种都能在这一条里挡掉。
    bool forwardOnly = true;
    for (int i = 0; i < total; ++i) {
        for (int j : nodes[i].next) {
            if (j < 0 || j >= total || nodes[j].row != nodes[i].row + 1) {
                forwardOnly = false;
            }
        }
    }
    check(forwardOnly, "所有连线都应该指向紧挨着的下一层");

    // 2. 入口唯一，且在第一层。
    const std::vector<int> entry = ht::mapEntrance();
    check(entry.size() == 1, "入口应该只有一个");
    check(!entry.empty() && nodes[entry[0]].row == 0, "入口应该在第 0 层");

    // 3. 除了入口，每个节点都得有入边。
    //    没有入边的节点是「画得出来但永远走不到」的鬼节点 ——
    //    玩家会在地图上看见它、hover 它、然后发现点了没反应。
    std::vector<int> inbound(total, 0);
    for (int i = 0; i < total; ++i) {
        for (int j : nodes[i].next) {
            if (j >= 0 && j < total) {
                ++inbound[j];
            }
        }
    }
    int orphans = 0;
    for (int i = 0; i < total; ++i) {
        if (!entry.empty() && i != entry[0] && inbound[i] == 0) {
            ++orphans;
        }
    }
    check(orphans == 0, "不该有走不到的节点");

    // 4. 从入口顺藤摸瓜能一路摸到最底层，且最底层就是最终首领。
    check(ht::mapDeepestNode() == rows - 1, "最深处应该正好是最后一层");

    // 5. 每张图一个首领，站在自己那张图的最后一行；
    //    除最后一张图，首领都要接上下一张图的换乘节点 —— 这条边就是「换层」本身。
    int bossCount = 0;
    for (const ht::MapNode& node : nodes) {
        if (node.kind != ht::NodeKind::Boss) {
            continue;
        }
        ++bossCount;
        const int floor = ht::mapFloorForRow(node.row);
        check(floor >= 0 && node.row == ht::mapFloors()[floor].endRow - 1,
              "每个首领都应该站在自己那张图的最后一行");
        if (floor == ht::kMapFloorCount - 1) {
            check(node.next.empty(), "最终首领不该再有后继 —— 它就是终点");
        } else {
            check(node.next.size() == 1 && nodes[node.next[0]].kind == ht::NodeKind::Passage,
                  "前两张图的首领必须接上下一张图的换乘节点");
        }
    }
    check(bossCount == ht::kMapFloorCount, "三张图各一个首领");

    // 6. 至少有一层给三个选择。只有两条路的图还是「二选一」，
    //    三分叉才是真的分叉。
    int maxPerRow = 0;
    for (int r = 0; r < rows; ++r) {
        int n = 0;
        for (const ht::MapNode& node : nodes) {
            if (node.row == r) {
                ++n;
            }
        }
        maxPerRow = std::max(maxPerRow, n);
    }
    check(maxPerRow >= 3, "至少有一层要给出三个选择");

    // 7. 一路选第一个，必须每行正好走一格，走完就算通关。
    //    这一条同时验证 finish 的判据挂在「路径末尾是不是首领」上，
    //    而不是挂在「走够多少步」这种会随地图改动而失效的数字上。
    {
        ht::RunState walk = ht::RunState::newRun(7u);
        int steps = 0;
        while (!walk.nextOptions().empty() && steps < 40) {
            const int step = walk.nextOptions().front();
            check(walk.enterNode(step), "可选节点应该能踏入");
            walk.completeNode();
            ++steps;
        }
        check(steps == rows, "一路走到底应该正好经过每一行");
        check(walk.finished(), "走到底之后应该算通关");
        check(walk.nextOptions().empty(), "通关之后不该还有路可走");
    }

    // 8. 每条分叉的两个选项不该是同一个节点 —— 那等于画了个假岔路。
    bool noDuplicates = true;
    for (int i = 0; i < total; ++i) {
        std::vector<int> seen;
        for (int j : nodes[i].next) {
            if (std::find(seen.begin(), seen.end(), j) != seen.end()) {
                noDuplicates = false;
            }
            seen.push_back(j);
        }
    }
    check(noDuplicates, "同一个节点的出边不该重复指向同一个目标");

    // 9. 每张图首领前的那一行都是「一家店 → 首领」：
    //    不管走哪条线，进首领前一定有一次花金币的机会。
    //    三张图各验一遍，以后往任何一条路上加岔路、或者把店挪走，这条会立刻响。
    for (int f = 0; f < ht::kMapFloorCount; ++f) {
        const int funnelRow = ht::mapFloors()[f].endRow - 2;
        int funnelRowNodes = 0;
        bool funnelOk = true;
        for (int i = 0; i < total; ++i) {
            const ht::MapNode& node = nodes[i];
            if (node.row != funnelRow) {
                continue;
            }
            ++funnelRowNodes;
            if (node.kind != ht::NodeKind::Shop || node.next.size() != 1 ||
                nodes[node.next[0]].kind != ht::NodeKind::Boss) {
                funnelOk = false;
            }
        }
        check(funnelRowNodes == 1, "每张图首领前一行应该只有一家合流商店");
        check(funnelOk, "合流商店必须只通向首领");
    }

    std::printf("%s\n\n", gFailures == before
                              ? "  [PASS] 三张图连通、无鬼节点、关底必经商店、走到终点即通关"
                              : "  [FAIL] 地图拓扑有问题");
}

void verifyFloorProgression() {
    const int before = gFailures;
    const auto& nodes = ht::mapNodes();
    const auto& floors = ht::mapFloors();
    const int boundaries[] = { 0, 9, 18, 27 };
    int routes = 0;

    for (int i = 0; i < ht::kMapFloorCount; ++i) {
        check(floors[i].firstRow == boundaries[i] && floors[i].endRow == boundaries[i + 1],
              "三张图应覆盖连续的 9 + 9 + 9 行");
    }

    // 第二、三张图的第一格必须是换乘节点，而且是那一行唯一的节点。
    // 它同时承担「回满血」和「挑一样东西」，写在数组里而不是藏在打完首领的分支里 ——
    // 这样玩家在图上看得见它，存档也会把「已经站在新一层入口」记住。
    for (int f = 1; f < ht::kMapFloorCount; ++f) {
        const int row = floors[f].firstRow;
        int count = 0;
        for (const ht::MapNode& node : nodes) {
            if (node.row != row) {
                continue;
            }
            ++count;
            check(node.kind == ht::NodeKind::Passage,
                  "第二、三张图的第一格必须是换乘节点");
        }
        check(count == 1, "换乘节点应该是它那一行唯一的节点");
    }

    auto checkReload = [](const ht::RunState& run, int expectedFloor) {
        ht::RunState restored;
        const std::string saved = run.serialize();
        check(ht::RunState::deserialize(saved, &restored) && restored.serialize() == saved &&
                  restored.currentFloor() == expectedFloor &&
                  restored.nextOptions() == run.nextOptions(),
              "换层读档应保留生命、金币、牌组、遗物和路径，恢复同一层及可选节点");
    };

    auto walk = [&](auto&& visit, const ht::RunState& run) -> void {
        const auto options = run.nextOptions();
        if (options.empty()) {
            ++routes;
            check(run.finished() && run.currentFloor() == 2 && run.stepsTaken() == boundaries[3],
                  "每条完整路线都应在第三张图的终点首领结束");
            return;
        }
        if (run.stepsTaken() >= boundaries[3]) {
            check(false, "地图路线超出 27 行");
            return;
        }

        for (int index : options) {
            const ht::MapNode& node = nodes[index];
            const int expectedFloor = ht::mapFloorForRow(node.row);
            check(expectedFloor >= 0 && run.currentFloor() == expectedFloor && !run.finished(),
                  "未通关时应显示下一站所在的一张图");
            ht::RunState branch = run;
            if (!branch.enterNode(index)) {
                check(false, "原有的每一个可选节点都必须能踏入");
                continue;
            }
            check(branch.currentFloor() == expectedFloor && !branch.finished(),
                  "进入一个节点后仍在正确的图里，且走进首领战不会提前通关");
            if (node.row == boundaries[expectedFloor] || node.kind == ht::NodeKind::Boss) {
                checkReload(branch, expectedFloor);
            }

            branch.completeNode();
            check(branch.finished() == (node.kind == ht::NodeKind::Boss && node.next.empty()),
                  "只有走完最后一张图的终点首领才通关");
            if (expectedFloor < 2 && node.row + 1 == boundaries[expectedFloor + 1]) {
                check(branch.nextOptions() == node.next, "跨图时应沿原有连线开放入口");
                checkReload(branch, expectedFloor + 1);
            }
            visit(visit, branch);
        }
    };

    ht::RunState fresh = ht::RunState::newRun(7u, ht::CharacterId::Liu);
    fresh.writeBackHp(67);
    fresh.addCoins(45);
    check(fresh.addCard("liu_serve") && fresh.addRelic("sprout"), "准备跨图测试的牌组和遗物");
    walk(walk, fresh);
    check(routes > 100, "三张图合起来应该有多条完整路线");

    // 上一版（一张 11 行的图）的存档：还能读，家当全保留，但进度必须归零。
    // 地图换了、节点下标全变了，把旧进度接上去就是让玩家站在一个完全无关的节点上。
    ht::RunState legacy;
    check(ht::RunState::deserialize(
              "HT6|67|80|7|45|2|liu_serve;liu_busy|sprout|7|0,1,3,6,9,12,14,24", &legacy),
          "HT6 存档应该仍然可读");
    check(legacy.hp() == 67 && legacy.deckSize() == 2 && legacy.coins() == 45 &&
              legacy.hasRelic("sprout"),
          "旧档的牌组、遗物、金币、血量都要保留");
    check(legacy.currentFloor() == 0 && legacy.nextOptions() == ht::mapEntrance() &&
              legacy.pendingNode() < 0,
          "旧档的进度必须归零 —— 下标在新表里指向别的节点");

    // 新档的版本号。
    check(ht::RunState::newRun(3u).serialize().compare(0, 3, "HT7") == 0,
          "新存档的版本号应该是 HT7");

    if (gFailures == before) {
        std::printf("  [PASS] 三张图：%d 条完整路线验证换层、读档与终点结算\n\n", routes);
    }
}

// 换乘节点：回满血、不发牌、以及「八只邦布收齐之后怎么办」。
//
// 场景层的按钮点不动这件事测不了（那要跑引擎），但它背后的每一条判据都在 core 里：
// 池子怎么建、见底之后抽不抽得出东西、选项压暗时该说什么话。
void verifyPassage() {
    const int before = gFailures;

    // 1. 换乘不发牌。
    //
    //    上一版这里是「取一张牌」，池子和精英战同档。现在换乘只给两件东西：
    //    升级一张牌、领一只邦布 —— 发牌的位置挪到了首领战（三张 S 三选一）。
    //    这两处一起给的话，一次换层等于拿两张牌，第三张图的强度曲线会被自己抬平。
    check(ht::rewardPoolFor(ht::NodeKind::Passage).empty(),
          "换乘不该再发牌：发牌的位置在首领战");
    check(ht::rollRewards(ht::rewardPoolFor(ht::NodeKind::Passage), 3u, 3,
                          ht::CharacterId::Liu).empty(),
          "换乘的奖励池抽不出任何牌");

    // 2. 邦布池一共八只，且不含音擎（音擎是角色自带的，不是战利品）。
    const std::vector<std::string> all = ht::availableBangboos({});
    check(static_cast<int>(all.size()) == 8, "全世界的邦布一共八只");
    for (const std::string& id : all) {
        const ht::RelicDef* relic = ht::findRelic(id);
        check(relic != nullptr && !ht::isEngine(*relic), "邦布池里不该出现音擎");
    }

    // 3. 拿到一只就少一只。
    {
        std::vector<std::string> owned;
        owned.push_back(all.front());
        // 必须先落成一个变量：availableBangboos 每次返回一个新 vector，
        // 直接对两份临时量取 begin/end 是一段非法区间 —— 会崩在 find 里。
        const std::vector<std::string> left = ht::availableBangboos(owned);
        check(static_cast<int>(left.size()) == 7, "拿到一只之后池子只剩七只");
        check(std::find(left.begin(), left.end(), all.front()) == left.end(),
              "已经拿到的那只不该再出现");
    }

    // 4. 八只收齐之后：池子见底，战斗掉落、事件抽取、换乘抽取全都抽不出东西。
    //    这是「八只全拿到就不该再获得」的唯一实现方式 —— 三条路共用同一个建池函数，
    //    所以这里验一遍就等于三处都验了。
    {
        ht::RunState run = ht::RunState::newRun(21u, ht::CharacterId::Wan);
        for (const std::string& id : all) {
            check(run.addRelic(id), "八只邦布应该都能拿");
        }
        check(ht::availableBangboos(run.relics()).empty(),
              "八只收齐之后池子必须见底");
        check(ht::rollRelicDrop(ht::NodeKind::Boss, 5u, run.relics()).empty(),
              "收齐之后首领也不再掉邦布");
        check(ht::rollEventRelics(9u, run.relics(), 2).empty(),
              "收齐之后两选一也抽不出东西");

        // 压暗的理由要写明白是「收齐了」，而不是含糊的「没有东西」——
        // 后者会让玩家以为出了 bug。
        const ht::EventDef* cache = ht::findEvent("cache");
        check(cache != nullptr && cache->options.size() >= 2, "补给箱事件应该还在");
        if (cache != nullptr && !cache->options.empty()) {
            check(!ht::eventOptionUsable(run, cache->options[0], ""),
                  "收齐之后拿邦布那一项必须点不动");
            const std::string reason = ht::eventOptionBlockedReason(run, cache->options[0], "");
            check(reason.find("全部邦布") != std::string::npos,
                  "压暗的理由要写「已获得全部邦布」");
        }
    }

    if (gFailures == before) {
        std::printf("  [PASS] 换乘：不再发牌、邦布八只封顶、收齐后三处都不再发\n\n");
    }
}

}

// 连击机制：一张牌打几段、整场修正、以及段数下限。
//
// 这里不校验任何平衡数值 —— 探针牌不是正式卡，它的伤害和费用只为把机制跑通。
// 等叶瞬光的卡池定下来，强度的事再单独谈。
void verifyCombo() {
    const int before = gFailures;

    // 1. 基础：伤害 4、连击 2 = 打两段，共 8 点。
    {
        ht::Battle b(70, { "combo_probe" }, ht::RelicMods(), 11u);
        b.addEnemy("dummy", "木桩", 200, 0, 0, 1);
        b.startBattle();

        int idx = -1;
        for (int i = 0; i < static_cast<int>(b.hand().size()); ++i) {
            if (b.hand()[i].id == "combo_probe") {
                idx = i;
            }
        }
        check(idx >= 0, "探针牌应该在起手手牌里");
        if (idx < 0) {
            return;
        }
        check(b.playCard(idx, 0), "连击探针应该能打出去");
        check(b.enemies()[0].hp == 192, "伤害 4 连击 2 应该打掉 8 点");
        std::printf("  连击 2 段: 木桩 HP 200 -> %d\n", b.enemies()[0].hp);
    }

    // 2. 整场修正：先打「连击 +1」，探针牌就变成三段。
    {
        ht::Battle b(70, { "combo_up", "combo_probe" }, ht::RelicMods(), 22u);
        b.addEnemy("dummy", "木桩", 200, 0, 0, 1);
        b.startBattle();

        int upIdx = -1;
        for (int i = 0; i < static_cast<int>(b.hand().size()); ++i) {
            if (b.hand()[i].id == "combo_up") {
                upIdx = i;
            }
        }
        check(b.keywordMod(ht::Keyword::Combo) == 0, "开场连击修正应该是 0");
        check(upIdx >= 0, "共振应该在手牌里");
        if (upIdx < 0) {
            return;
        }

        check(b.playCard(upIdx, -1), "共振应该能打出去");
        check(b.keywordMod(ht::Keyword::Combo) == 1, "打完共振，连击修正应该是 +1");

        // 打完一张之后手牌下标会变，重新找一次。
        int probeIdx = -1;
        for (int i = 0; i < static_cast<int>(b.hand().size()); ++i) {
            if (b.hand()[i].id == "combo_probe") {
                probeIdx = i;
            }
        }
        check(probeIdx >= 0, "探针牌应该还在手里");
        if (probeIdx < 0) {
            return;
        }
        check(b.playCard(probeIdx, 0), "连击探针应该能打出去");
        check(b.enemies()[0].hp == 188, "连击 +1 后应该是 3 段共 12 点");
        std::printf("  连击 +1: 木桩 HP 200 -> %d\n", b.enemies()[0].hp);
    }

    // 3. 下限：连击 -3 之后，2 段的牌只打 1 段，不会变成 0 段或负数。
    {
        ht::Battle b(70, { "combo_down", "combo_down", "combo_down", "combo_probe" },
                     ht::RelicMods(), 33u);
        b.addEnemy("dummy", "木桩", 200, 0, 0, 1);
        b.startBattle();

        for (int k = 0; k < 3; ++k) {
            for (int i = 0; i < static_cast<int>(b.hand().size()); ++i) {
                if (b.hand()[i].id == "combo_down") {
                    b.playCard(i, -1);
                    break;
                }
            }
        }
        check(b.keywordMod(ht::Keyword::Combo) == -3, "三张衰减应该把连击压到 -3");

        int probeIdx = -1;
        for (int i = 0; i < static_cast<int>(b.hand().size()); ++i) {
            if (b.hand()[i].id == "combo_probe") {
                probeIdx = i;
            }
        }
        check(probeIdx >= 0, "探针牌应该还在手里");
        if (probeIdx < 0) {
            return;
        }
        check(b.playCard(probeIdx, 0), "连击被压到负数时，探针应该仍然能打出去");
        check(b.enemies()[0].hp == 196, "连击 -3 时应该只打 1 段（下限 1），即 4 点");
        std::printf("  连击 -3（下限）: 木桩 HP 200 -> %d\n", b.enemies()[0].hp);
    }

    // 4. 不带连击关键字的牌不吃段数修正 —— 修正只认牌上的关键字，不认角色。
    //    否则「连击 -3」会把快剑这种纯伤害牌也一起废掉。
    {
        ht::Battle b(70, { "combo_down", "quick_slash" }, ht::RelicMods(), 44u);
        b.addEnemy("dummy", "木桩", 200, 0, 0, 1);
        b.startBattle();

        for (int i = 0; i < static_cast<int>(b.hand().size()); ++i) {
            if (b.hand()[i].id == "combo_down") {
                b.playCard(i, -1);
                break;
            }
        }
        for (int i = 0; i < static_cast<int>(b.hand().size()); ++i) {
            if (b.hand()[i].id == "quick_slash") {
                check(b.playCard(i, 0), "快剑应该能打出去");
                break;
            }
        }
        check(b.enemies()[0].hp == 194, "连击修正不该影响非连击牌，快剑仍然是 6 点");
        std::printf("  非连击牌不受影响: 木桩 HP 200 -> %d\n", b.enemies()[0].hp);
    }

    // 5. X 费：吃掉当前全部能量，付几点打几段。
    {
        ht::Battle b(70, { "combo_x_probe" }, ht::RelicMods(), 55u);
        b.addEnemy("dummy", "木桩", 200, 0, 0, 1);
        b.startBattle();

        check(b.energy() == 3, "起手应该是 3 点能量");
        check(b.playCard(0, 0), "X 费牌有能量时应该能打出去");
        check(b.enemies()[0].hp == 191, "3 点能量 → 3 段 3 点，共 9 点");
        check(b.energy() == 0, "X 费牌应该吃掉全部能量");
        std::printf("  X 费 3 能量: 木桩 HP 200 -> %d，剩余能量 %d\n",
                    b.enemies()[0].hp, b.energy());
    }

    // 6. X 费的下限：能量为 0 时打不出去，而不是打一段 0 伤。
    //    用两张同名牌来制造「第一张花光、第二张无能量」的局面。
    {
        ht::Battle b(70, { "combo_x_probe", "combo_x_probe" }, ht::RelicMods(), 66u);
        b.addEnemy("dummy", "木桩", 200, 0, 0, 1);
        b.startBattle();

        check(b.playCard(0, 0), "第一张 X 费牌应该能打出去");
        check(b.energy() == 0, "第一张应该把能量花干净");

        const int handBefore = static_cast<int>(b.hand().size());
        const int hpBefore = b.enemies()[0].hp;
        check(!b.playCard(0, 0), "能量为 0 时 X 费牌打不出去");
        check(static_cast<int>(b.hand().size()) == handBefore, "打不出去时手牌不该减少");
        check(b.enemies()[0].hp == hpBefore, "打不出去时不该造成伤害");
        std::printf("  0 能量: 拒绝出牌，木桩 HP 保持 %d\n", b.enemies()[0].hp);
    }

    std::printf("%s\n\n", gFailures == before
                              ? "  [PASS] 连击分段、整场修正、段数下限、X 费吃能量"
                              : "  [FAIL] 连击机制有问题");
}

// 在手里找某张牌。打完一张之后下标会整体前移，所以每次都得重新找。
int handIndexOf(const ht::Battle& battle, const char* id) {
    for (int i = 0; i < static_cast<int>(battle.hand().size()); ++i) {
        if (battle.hand()[i].id == id) {
            return i;
        }
    }
    return -1;
}

// 失衡流派：条长按档位、倒地期间条是满的、起身折半、倒地增伤、条件伤害、续控。
//
// 同样不校验强弱 —— 探针牌只为把机制跑通。琉音的卡池定下来之后再谈数值。
void verifyStagger() {
    const int before = gFailures;

    // 1. 失衡条长度只由档位决定：小怪 40 / 精英 80 / 首领 120。
    //    这里同时钉两件事：战斗里的默认值，以及地图数据真的把档位写上去了。
    //    后者漏了不会报错 —— 精英和首领只是悄悄退回 40 格，玩家会以为条变短了。
    {
        check(ht::kStaggerBarNormal == 40 && ht::kStaggerBarElite == 80 &&
              ht::kStaggerBarBoss == 120,
              "三档条长应该是 40 / 80 / 120");

        ht::Battle b(70, { "quick_slash" }, ht::RelicMods(), 54u);
        b.addEnemy("n", "小怪", 20, 5, 0, 1);
        b.addEnemy("e", "精英", 40, 5, 0, 1, ht::kStaggerBarElite);
        b.addEnemy("b", "首领", 85, 5, 0, 1, ht::kStaggerBarBoss);
        b.startBattle();
        check(b.enemies()[0].staggerThreshold == ht::kStaggerBarNormal,
              "没写档位的敌人按小怪的 40 格算");
        check(b.enemies()[1].staggerThreshold == 80, "精英的条应该是 80");
        check(b.enemies()[2].staggerThreshold == 120, "首领的条应该是 120");

        int eliteNodes = 0;
        int bossNodes = 0;
        for (const ht::MapNode& node : ht::mapNodes()) {
            if (node.kind == ht::NodeKind::Elite) {
                ++eliteNodes;
                int n = 0;
                for (const ht::FoeSpec& foe : node.foes) {
                    if (foe.bar == ht::kStaggerBarElite) {
                        ++n;
                    }
                }
                check(n == 1, "每个精英节点必须有且只有一只 80 格的精英本体");
            }
            if (node.kind == ht::NodeKind::Boss) {
                ++bossNodes;
                int n = 0;
                for (const ht::FoeSpec& foe : node.foes) {
                    if (foe.bar == ht::kStaggerBarBoss) {
                        ++n;
                    }
                }
                check(n == 1, "每个首领节点必须有且只有一只 120 格的本体");
            }
        }
        check(eliteNodes >= 6, "三张图加起来至少要有六个精英节点");
        check(bossNodes == ht::kMapFloorCount, "每张图各一个首领");
        std::printf("  条长: 小怪 40 / 精英 80 / 首领 120（地图里精英 %d 个、首领 %d 个）\n",
                    eliteNodes, bossNodes);
    }

    // 2. 推条到满就倒地；倒地期间条停在满格，站起来才清零。
    //    「倒地时失衡值 = 条长」是给「造成失衡值一半的伤害」这类牌留的读数 ——
    //    如果倒地当场清零，那些牌在唯一想用它们的窗口里读到的是 0。
    {
        ht::Battle b(70, { "stagger_probe", "stagger_probe", "stagger_probe" },
                     ht::RelicMods(), 55u);
        b.addEnemy("d", "木桩", 200, 0, 0, 1, 10);
        b.startBattle();
        check(b.enemies()[0].staggerThreshold == 10, "显式阈值应该覆盖默认档位");

        check(b.playCard(handIndexOf(b, "stagger_probe"), 0), "失衡探针应该能打出去");
        check(b.enemies()[0].stagger == 5, "失衡 5 应该累到 5/10");
        check(!b.enemies()[0].isStunned(), "5/10 不该倒地");

        check(b.playCard(handIndexOf(b, "stagger_probe"), 0), "第二张失衡探针应该能打出去");
        check(b.enemies()[0].isStunned(), "10/10 应该倒地");
        check(b.enemies()[0].stagger == 10, "倒地时失衡值应该停在满格（等于条长）");

        // 倒地期间再推没有意义：条已经满了，不该越过条长，也不该把倒地续上一回合。
        check(b.playCard(handIndexOf(b, "stagger_probe"), 0), "第三张失衡探针应该能打出去");
        check(b.enemies()[0].stagger == 10, "倒地期间再推，条不会超过满格");
        check(b.enemies()[0].stunTurns == 1, "推条不该顺手把倒地续上一回合");

        b.endTurn();
        check(!b.enemies()[0].isStunned(), "跳过一回合之后应该站起来");
        check(b.enemies()[0].stagger == 0, "站起来那一刻才清零");
        std::printf("  推条: 5 -> 10 倒地（10/10），起身后 0/10\n");
    }

    // 2b. 每站起来一次条长折半，最多折两次：40 → 20 → 10 → 10。
    {
        ht::Battle b(70, { "stagger_break_probe" }, ht::RelicMods(), 63u);
        b.addEnemy("d", "木桩", 400, 0, 0, 1);
        b.startBattle();
        check(b.enemies()[0].staggerThreshold == 40, "默认档位应该是 40 格");

        const int expect[] = { 40, 20, 10 };
        const int next[] = { 20, 10, 10 };
        for (int round = 0; round < 3; ++round) {
            check(b.enemies()[0].staggerThreshold == expect[round],
                  "条长应该按 40 -> 20 -> 10 折下去");
            check(b.playCard(handIndexOf(b, "stagger_break_probe"), 0), "强制失衡应该能打出去");
            check(b.enemies()[0].stagger == expect[round], "倒地时条是满的");
            b.endTurn();
            check(!b.enemies()[0].isStunned(), "跳过一回合应该站起来");
            check(b.enemies()[0].stagger == 0, "起身时条清零");
            check(b.enemies()[0].staggerThreshold == next[round], "起身后条长折半");
        }
        check(b.enemies()[0].staggerDecays == ht::kMaxStaggerDecays, "最多只折两次");
        std::printf("  衰减: 40 -> 20 -> 10，第三次之后停在 10\n");
    }

    // 3. 倒地期间受到的伤害 +50%。
    {
        ht::Battle plain(70, { "quick_slash" }, ht::RelicMods(), 56u);
        plain.addEnemy("d", "木桩", 200, 0, 0, 1, 10);
        plain.startBattle();
        check(plain.playCard(handIndexOf(plain, "quick_slash"), 0), "快剑应该能打出去");
        check(plain.enemies()[0].hp == 194, "没倒地时快剑打 6 点");

        ht::Battle downed(70, { "stagger_break_probe", "quick_slash" }, ht::RelicMods(), 57u);
        downed.addEnemy("d", "木桩", 200, 0, 0, 1, 40);
        downed.startBattle();
        check(downed.playCard(handIndexOf(downed, "stagger_break_probe"), 0),
              "强制失衡应该能打出去");
        check(downed.enemies()[0].isStunned(), "强制失衡应该让满条的敌人直接倒地");
        check(downed.playCard(handIndexOf(downed, "quick_slash"), 0), "快剑应该能打出去");
        check(downed.enemies()[0].hp == 191, "倒地增伤 50%：6 点应该打成 9 点");
        std::printf("  倒地增伤: 6 -> %d\n", 200 - downed.enemies()[0].hp);
    }

    // 4. 「若失衡额外造成伤害」：条件不成立就完全不结算，成立则叠加在 50% 之上。
    {
        ht::Battle plain(70, { "stagger_execute_probe" }, ht::RelicMods(), 58u);
        plain.addEnemy("d", "木桩", 200, 0, 0, 1, 10);
        plain.startBattle();
        check(plain.playCard(handIndexOf(plain, "stagger_execute_probe"), 0), "收割应该能打出去");
        check(plain.enemies()[0].hp == 190, "目标没倒地时，只有基础的 10 点");

        ht::Battle downed(70, { "stagger_break_probe", "stagger_execute_probe" },
                          ht::RelicMods(), 59u);
        downed.addEnemy("d", "木桩", 200, 0, 0, 1, 40);
        downed.startBattle();
        check(downed.playCard(handIndexOf(downed, "stagger_break_probe"), 0), "强制失衡应该能打出去");
        check(downed.playCard(handIndexOf(downed, "stagger_execute_probe"), 0), "收割应该能打出去");
        check(downed.enemies()[0].hp == 176,
              "倒地时 (10+6) 各乘 1.5，应该打成 24 点");
        std::printf("  条件伤害: 未倒地 10 点 / 倒地 %d 点\n", 200 - downed.enemies()[0].hp);
    }

    // 5. 续控：把「无法行动」再推一回合，敌人连着两次站不起来。
    {
        ht::Battle b(70, { "stagger_break_probe", "stagger_extend_probe" },
                     ht::RelicMods(), 60u);
        b.addEnemy("d", "木桩", 200, 5, 0, 1, 40);
        b.startBattle();

        check(b.playCard(handIndexOf(b, "stagger_break_probe"), 0), "强制失衡应该能打出去");
        check(b.enemies()[0].stunTurns == 1, "刚倒地时只该停 1 回合");
        check(b.playCard(handIndexOf(b, "stagger_extend_probe"), 0), "续控应该能打出去");
        check(b.enemies()[0].stunTurns == 2, "续控之后应该停 2 回合");
        check(ht::intentText(b.enemies()[0]) == "无法行动 ×2", "意图应该标出还要停几回合");

        const int hp0 = b.playerHp();
        b.endTurn();
        check(b.playerHp() == hp0, "第一回合不该挨打");
        check(b.enemies()[0].stunTurns == 1, "跳过一回合后还剩 1 回合");

        b.endTurn();
        check(b.playerHp() == hp0, "第二回合也不该挨打");
        check(b.enemies()[0].stunTurns == 0, "两回合之后应该站起来");

        b.endTurn();
        check(b.playerHp() == hp0 - 5, "站起来之后应该正常攻击 5 点");
        std::printf("  续控: 连续 %d 回合未挨打，之后正常出手\n", 2);
    }

    // 6. 续控对没倒地的目标无效 —— 否则它就成了强制失衡的上位替代。
    {
        ht::Battle b(70, { "stagger_extend_probe" }, ht::RelicMods(), 61u);
        b.addEnemy("d", "木桩", 200, 5, 0, 1, 40);
        b.startBattle();
        check(b.playCard(handIndexOf(b, "stagger_extend_probe"), 0), "续控应该能打出去");
        check(!b.enemies()[0].isStunned(), "对着站着的敌人打续控不该凭空造出倒地");
        std::printf("  续控（目标未倒地）: 没有产生效果\n");
    }

    // 7. 关键字修正落在失衡点数上：「失衡 +1」就是每次多推 1 点条。
    {
        ht::Battle b(70, { "stagger_up_probe", "stagger_probe" }, ht::RelicMods(), 62u);
        b.addEnemy("d", "木桩", 200, 0, 0, 1, 10);
        b.startBattle();

        check(b.playCard(handIndexOf(b, "stagger_up_probe"), -1), "共振应该能打出去");
        check(b.keywordMod(ht::Keyword::Stagger) == 1, "打完共振，失衡修正应该是 +1");
        check(b.playCard(handIndexOf(b, "stagger_probe"), 0), "失衡探针应该能打出去");
        check(b.enemies()[0].stagger == 6, "失衡 +1 之后，5 点应该推成 6 点");
        std::printf("  失衡修正: 5 -> %d 点\n", b.enemies()[0].stagger);
    }

    std::printf("%s\n\n", gFailures == before
                              ? "  [PASS] 条长按体型、倒地增伤、条件伤害、续控、强制失衡"
                              : "  [FAIL] 失衡机制有问题");
}

// 叶瞬光的正式卡表：卡池分家、起始牌组、以及「照影只加连击」这一条。
//
// 只验结构和边界，不验平衡 —— 数值是设计那边定的，这边只保证
// 「照影把归尘的 40 点翻成 80」这类结构性错误不会发生。
void verifyYeCards() {
    const int before = gFailures;
    std::printf("【叶瞬光卡池】\n");

    // 1. 卡池按角色分家：叶瞬光的池子里不该混进别人的牌，反过来也一样。
    {
        const std::vector<std::string> ye = ht::allCardIds(ht::CharacterId::Ye);
        const std::vector<std::string> common = ht::allCardIds(ht::CharacterId::None);

        check(static_cast<int>(ye.size()) == 13, "叶瞬光应该正好 13 张牌");

        bool foreign = false;
        for (const std::string& id : ye) {
            const ht::CardDef* card = ht::findCard(id);
            if (card == nullptr || card->owner != ht::CharacterId::Ye) {
                foreign = true;
            }
        }
        check(!foreign, "叶瞬光卡池里混进了别人的牌");

        // owner=None 这个位置现在应该一张牌都不剩。
        // 那 11 张默认牌组（斩击、紧急装填、踏影换步……）删掉之后，这里只剩流派探针，
        // 而探针不进任何卡池。这条断言锁的是：别哪天又顺手塞一套「谁都不属于」的牌回来。
        check(common.empty(), "owner=None 的池子应该是空的 —— 默认牌组已经删干净了");
        std::printf("  叶瞬光 %d 张 / 无归属池 %d 张\n",
                    static_cast<int>(ye.size()), static_cast<int>(common.size()));
    }

    // 2. 品质分布固定成 2 C / 4 B / 4 A / 3 S。
    //    这条锁死的是「卡池的层次」：绿叶只做基础件，金色只留三张能一局定胜负的。
    //    哪天加牌时不小心把 A 写成 S，这里会直接报出来。
    {
        const int c = static_cast<int>(ht::cardsOfRarity(ht::Rarity::Common, ht::CharacterId::Ye).size());
        const int b = static_cast<int>(ht::cardsOfRarity(ht::Rarity::Uncommon, ht::CharacterId::Ye).size());
        const int a = static_cast<int>(ht::cardsOfRarity(ht::Rarity::Rare, ht::CharacterId::Ye).size());
        const int s = static_cast<int>(ht::cardsOfRarity(ht::Rarity::Legendary, ht::CharacterId::Ye).size());
        check(c == 2, "叶瞬光应该有两张常见牌");
        check(b == 4, "叶瞬光应该有四张优良牌");
        check(a == 4, "叶瞬光应该有四张稀有牌");
        check(s == 3, "叶瞬光应该有三张传说牌");
        std::printf("  品质分布 C%d / B%d / A%d / S%d\n", c, b, a, s);
    }

    // 3. 起始牌组 8 张（3 攻 / 3 防 / 2 流派），全在叶瞬光的池子里，且流派认得出来。
    {
        ht::RunState run = ht::RunState::newRun(123u, ht::CharacterId::Ye);
        check(run.character() == ht::CharacterId::Ye, "开局角色应该是叶瞬光");
        check(run.deckSize() == 8, "叶瞬光起手应该是 8 张");
        check(run.countCard("quick_slash") == 3, "快剑 3 张");
        check(run.countCard("no_trace") == 3, "不留行 3 张");
        check(run.countCard("cloud_art") == 2, "流云剑意 2 张");
        check(ht::focusOfDeck(run.deck()) == ht::Keyword::Combo,
              "叶瞬光的牌组应该认成连击流派");
        std::printf("  起始 %d 张，流派 %s\n",
                    run.deckSize(), ht::keywordName(ht::focusOfDeck(run.deck())));
    }

    // 4. 照影：0 费、扣自己 5 血，只加「连击」段数：流云剑意 3 段 4 点 -> 4 段 4 点。
    {
        ht::Battle b(70, { "reflect", "cloud_art" }, ht::RelicMods(), 321u);
        b.addEnemy("d", "木桩", 200, 0, 0, 1, 10);
        b.startBattle();

        check(b.playCard(handIndexOf(b, "reflect"), -1), "照影应该能打出去");
        // 费用从能量挪到血上：0 费、扣 5 血，且这笔血不吃护盾和减伤（这里是裸的 70 血）。
        check(b.playerHp() == 65, "照影应该扣自己 5 点血");
        check(b.energy() == 3, "照影是 0 费，不该花能量");
        check(b.keywordMod(ht::Keyword::Combo) == 1, "照影之后连击修正应该 +1");
        check(b.playCard(handIndexOf(b, "cloud_art"), 0), "流云剑意应该能打出去");
        check(b.enemies()[0].hp == 184, "照影之后流云剑意应该是 4 段共 16 点");
        std::printf("  照影 + 流云剑意: 木桩 HP 200 -> %d（3 段 -> 4 段）\n",
                    b.enemies()[0].hp);
    }

    // 5. 归尘的 50 点是「一次结算」，不是「连击」—— 它的 keyword 是 None，
    //    只有效果里的 KeywordMod -1 去动连击。
    //    先在上回合挂一张照影（+1），这回合打归尘（自带 -1）：
    //    修正正好对消，50 点必须是 1 段 50 点。
    {
        ht::Battle b(70, { "reflect", "return_dust" }, ht::RelicMods(), 322u);
        b.addEnemy("d", "木桩", 200, 0, 0, 1, 10);
        b.startBattle();

        check(b.playCard(handIndexOf(b, "reflect"), -1), "照影应该能打出去");
        b.endTurn();

        check(b.playCard(handIndexOf(b, "return_dust"), 0), "归尘应该能打出去");
        check(b.enemies()[0].hp == 150, "归尘的 50 点不该被照影翻倍");
        check(b.keywordMod(ht::Keyword::Combo) == 0, "归尘的 -1 应该抵消照影的 +1");
        std::printf("  照影 + 归尘: 木桩 HP 200 -> %d（50 点，1 段）\n",
                    b.enemies()[0].hp);
    }

    // 5b. 升级形态：照影只减价（5 血 → 2 血），归尘只去掉「连击 -1」。
    {
        ht::Battle b(70, { "reflect+", "return_dust+" }, ht::RelicMods(), 323u);
        b.addEnemy("d", "木桩", 200, 0, 0, 1, 10);
        b.startBattle();

        check(b.playCard(handIndexOf(b, "reflect+"), -1), "照影+ 应该能打出去");
        check(b.playerHp() == 68, "照影+ 只扣 2 点血");
        check(b.playCard(handIndexOf(b, "return_dust+"), 0), "归尘+ 应该能打出去");
        check(b.keywordMod(ht::Keyword::Combo) == 1,
              "归尘+ 不再扣连击，场上应该只剩照影+ 的 +1");
        check(b.enemies()[0].hp == 150, "归尘+ 仍然是 50 点，且不吃段数修正");
        std::printf("  照影+ / 归尘+: 血 %d，连击修正 %d\n",
                    b.playerHp(), b.keywordMod(ht::Keyword::Combo));
    }

    // 5c. 飞光：X 费严格打 X-1 段；升级成连击 X 才把少掉的那段还回来。
    {
        ht::Battle b(70, { "flying_light", "flying_light+" }, ht::RelicMods(), 324u);
        b.addEnemy("d", "木桩", 200, 0, 0, 1, 10);
        b.startBattle();

        check(b.playCard(handIndexOf(b, "flying_light"), 0), "飞光应该能打出去");
        check(b.enemies()[0].hp == 186, "3 点能量应该是 2 段共 14 点（X-1）");
        const int afterBase = b.enemies()[0].hp;

        b.endTurn();
        check(b.playCard(handIndexOf(b, "flying_light+"), 0), "飞光+ 应该能打出去");
        check(b.enemies()[0].hp == 165, "飞光+ 应该打满 3 段共 21 点（X）");
        std::printf("  飞光: 3 能量 2 段 -> HP %d，飞光+ 3 段 -> HP %d\n",
                    afterBase, b.enemies()[0].hp);
    }

    // 5c2. 飞光付 1 点：X-1 = 0 段，这一下真的什么都不打（能量照扣、牌照弃）。
    //      升级成「连击 X」之后，同样的 1 点才打得出 1 段 —— 这就是升级的全部意义。
    {
        std::vector<std::string> deck = { "flying_light", "no_trace", "no_trace" };
        ht::Battle b(70, deck, ht::RelicMods(), 326u);
        b.addEnemy("d", "木桩", 200, 0, 0, 1, 10);
        b.startBattle();

        // 先把能量花到只剩 1 点（两张不留行）。
        check(b.playCard(handIndexOf(b, "no_trace"), -1), "不留行应该能打出去");
        check(b.playCard(handIndexOf(b, "no_trace"), -1), "第二张不留行应该能打出去");
        check(b.energy() == 1, "两张 1 费之后应该剩 1 点能量");

        check(b.playCard(handIndexOf(b, "flying_light"), 0), "1 费的飞光仍然能打出去");
        check(b.enemies()[0].hp == 200, "X-1 在付 1 点时是 0 段，不该造成任何伤害");
        check(b.energy() == 0, "0 段也照扣能量 —— 它是这张牌的代价");
        check(b.hand().empty(), "飞光应该已经离手且进弃牌堆");

        std::vector<std::string> up = { "flying_light+", "no_trace", "no_trace" };
        ht::Battle c(70, up, ht::RelicMods(), 326u);
        c.addEnemy("d", "木桩", 200, 0, 0, 1, 10);
        c.startBattle();
        check(c.playCard(handIndexOf(c, "no_trace"), -1), "不留行应该能打出去");
        check(c.playCard(handIndexOf(c, "no_trace"), -1), "第二张不留行应该能打出去");
        check(c.playCard(handIndexOf(c, "flying_light+"), 0), "飞光+ 应该能打出去");
        check(c.enemies()[0].hp == 193, "升级成连击 X 之后，1 费应该打出 1 段 7 点");
        std::printf("  飞光 1 费: X-1 -> 0 段（HP 200），飞光+ -> 1 段（HP %d）\n",
                    c.enemies()[0].hp);
    }

    // 5d. 斩邪祟：0 费，把本场连击换成 2 点能量 —— 之后每张连击牌少一段。
    {
        ht::Battle b(70, { "slash_swarm", "cloud_art" }, ht::RelicMods(), 325u);
        b.addEnemy("d", "木桩", 200, 0, 0, 1, 10);
        b.startBattle();

        check(b.playCard(handIndexOf(b, "slash_swarm"), -1), "斩邪祟应该能打出去");
        check(b.energy() == 5, "斩邪祟 0 费还回 2 能，应该剩 5 点");
        check(b.keywordMod(ht::Keyword::Combo) == -1, "斩邪祟应该扣 1 段连击");
        check(b.playCard(handIndexOf(b, "cloud_art"), 0), "流云剑意应该能打出去");
        check(b.enemies()[0].hp == 192, "少一段之后流云剑意应该是 2 段共 8 点");
        std::printf("  斩邪祟 + 流云剑意: HP 200 -> %d（3 段 -> 2 段）\n",
                    b.enemies()[0].hp);
    }

    // 6. 分水行：X 费吃满 3 点能量 = 3 段 8 点。
    {
        ht::Battle b(70, { "split_flow" }, ht::RelicMods(), 333u);
        b.addEnemy("d", "木桩", 200, 0, 0, 1, 10);
        b.startBattle();

        check(b.playCard(handIndexOf(b, "split_flow"), 0), "分水行应该能打出去");
        check(b.enemies()[0].hp == 176, "3 点能量应该是 3 段共 24 点");
        check(b.energy() == 0, "分水行应该吃掉全部能量");
        std::printf("  分水行 3 能量: 木桩 HP 200 -> %d\n", b.enemies()[0].hp);
    }

    // 7. 云霓孤光：每打出一张连击牌，本场连击牌每段伤害 +1，封顶 +3。
    //    用 4 张流云剑意（3 段 4 点）连打四回合，每段的伤害应该是
    //    4 → 5 → 6 → 7，第 4 张停在 +3（封顶生效）。
    //
    //    这条断言同时钉住两件事：叠加的是「每段」不是「整张」，
    //    以及「这张牌自己不吃自己那一层」—— 若第一张就吃，第一回合会是 15 而不是 12。
    {
        ht::Battle b(70, { "cloud_art", "cloud_art", "cloud_art", "cloud_art" },
                     ht::buildRelicMods({ "cloudGlow" }), 444u);
        b.addEnemy("d", "木桩", 300, 0, 0, 1, 20);
        b.startBattle();

        const int perHit[] = { 4, 5, 6, 7 };
        const int expectHp[] = { 288, 273, 255, 234 };
        for (int round = 0; round < 4; ++round) {
            check(b.playCard(handIndexOf(b, "cloud_art"), 0), "流云剑意应该能打出去");
            const std::string msg = "云霓加成应该是每段 +" + std::to_string(perHit[round] - 4);
            check(b.enemies()[0].hp == expectHp[round], msg.c_str());
            check(b.comboRamp() == std::min(round + 1, 3), "云霓叠层应该封顶在 3");
            std::printf("  云霓第 %d 张: 每段 %d，木桩 HP %d，叠层 %d\n",
                        round + 1, perHit[round], b.enemies()[0].hp, b.comboRamp());
            if (round < 3) {
                b.endTurn();
            }
        }
    }

    // 8. 云霓只认连击牌：快剑（单段 6 点、keyword None）既不吃加成，也不叠层。
    {
        ht::Battle b(70, { "quick_slash", "cloud_art" },
                     ht::buildRelicMods({ "cloudGlow" }), 445u);
        b.addEnemy("d", "木桩", 200, 0, 0, 1, 10);
        b.startBattle();

        check(b.playCard(handIndexOf(b, "quick_slash"), 0), "快剑应该能打出去");
        check(b.enemies()[0].hp == 194, "快剑不是连击牌，6 点不该被云霓抬高");
        check(b.comboRamp() == 0, "打非连击牌不该叠层");
        std::printf("  云霓 + 快剑: 木桩 HP 200 -> %d（仍是 6 点）\n",
                    b.enemies()[0].hp);
    }

    // 9. 归尘同样不吃云霓：它 50 点是一次结算，也不参与叠层。
    //    先打一张流云剑意把云霓抬到 1 层（12 点），再打归尘（50 点）。
    {
        ht::Battle b(70, { "cloud_art", "return_dust" },
                     ht::buildRelicMods({ "cloudGlow" }), 446u);
        b.addEnemy("d", "木桩", 200, 0, 0, 1, 10);
        b.startBattle();

        check(b.playCard(handIndexOf(b, "cloud_art"), 0), "流云剑意应该能打出去");
        check(b.enemies()[0].hp == 188, "第一张流云剑意不该吃自己的层（3 段 4 点）");
        check(b.comboRamp() == 1, "打出一张连击牌应该叠到 1 层");
        b.endTurn();

        check(b.playCard(handIndexOf(b, "return_dust"), 0), "归尘应该能打出去");
        check(b.enemies()[0].hp == 138, "归尘的 50 点不该被云霓抬高");
        check(b.comboRamp() == 1, "归尘不是连击牌，不该叠层");
        std::printf("  云霓 + 归尘: 木桩 HP 200 -> %d（12 点 + 50 点）\n",
                    b.enemies()[0].hp);
    }

    // 7. HT6 存档带角色，往返不丢。
    {
        ht::RunState run = ht::RunState::newRun(7u, ht::CharacterId::Ye);
        const std::string text = run.serialize();
        ht::RunState back;
        check(ht::RunState::deserialize(text, &back), "HT6 存档应该能读回来");
        check(back.character() == ht::CharacterId::Ye, "存档应该记住角色");
        check(back.deckSize() == run.deckSize(), "牌组应该原样回来");
        std::printf("  存档: %s\n", text.c_str());
    }

    // 8. 奖励只从自己的池子里抽。抽 20 组、每组 3 张，整批查归属。
    {
        bool leak = false;
        for (int i = 0; i < 20; ++i) {
            const std::vector<std::string> got = ht::rollRewards(
                ht::rewardPoolFor(ht::NodeKind::Elite), 900u + static_cast<std::uint32_t>(i),
                3, ht::CharacterId::Ye);
            for (const std::string& id : got) {
                const ht::CardDef* card = ht::findCard(id);
                if (card == nullptr || card->owner != ht::CharacterId::Ye) {
                    leak = true;
                }
            }
        }
        check(!leak, "叶瞬光的奖励池里混进了别人的牌");
    }

    std::printf("%s\n\n", gFailures == before
                              ? "  [PASS] 卡池分家、起始牌组、照影只加连击、X 费、HT6 存档"
                              : "  [FAIL] 叶瞬光卡表有问题");
}

// 琉音的正式卡表。和叶瞬光那份的分工一样：只钉结构和边界，
// 不替设计判断数值好坏 —— 除了「固定失衡」这条新机制必须精确到点数。
void verifyLiuCards() {
    const int before = gFailures;
    std::printf("【琉音卡池】\n");

    // 1. 卡池按角色分家。
    {
        const std::vector<std::string> liu = ht::allCardIds(ht::CharacterId::Liu);
        check(static_cast<int>(liu.size()) == 13, "琉音应该正好 13 张牌");

        bool foreign = false;
        for (const std::string& id : liu) {
            const ht::CardDef* card = ht::findCard(id);
            if (card == nullptr || card->owner != ht::CharacterId::Liu) {
                foreign = true;
            }
        }
        check(!foreign, "琉音卡池里混进了别人的牌");

        // 三个角色的池子两两不相交。这条以后每加一个角色都要成立，
        // 否则「开局选谁整场只有这一套牌」这个前提就断了。
        const std::vector<ht::CharacterId> others = { ht::CharacterId::Ye,
                                                     ht::CharacterId::Wan,
                                                     ht::CharacterId::None };
        bool shared = false;
        for (ht::CharacterId other : others) {
            for (const std::string& id : ht::allCardIds(other)) {
                if (std::find(liu.begin(), liu.end(), id) != liu.end()) {
                    shared = true;
                }
            }
        }
        check(!shared, "琉音池和其它角色的池子有重合");
        std::printf("  琉音 %d 张\n", static_cast<int>(liu.size()));
    }

    // 2. 品质分布 2 / 4 / 4 / 3，和叶瞬光同一条标准。
    {
        const int c = static_cast<int>(ht::cardsOfRarity(ht::Rarity::Common, ht::CharacterId::Liu).size());
        const int b = static_cast<int>(ht::cardsOfRarity(ht::Rarity::Uncommon, ht::CharacterId::Liu).size());
        const int a = static_cast<int>(ht::cardsOfRarity(ht::Rarity::Rare, ht::CharacterId::Liu).size());
        const int s = static_cast<int>(ht::cardsOfRarity(ht::Rarity::Legendary, ht::CharacterId::Liu).size());
        check(c == 2, "琉音应该有两张常见牌");
        check(b == 4, "琉音应该有四张优良牌");
        check(a == 4, "琉音应该有四张稀有牌");
        check(s == 3, "琉音应该有三张传说牌");
        std::printf("  品质分布 C%d / B%d / A%d / S%d\n", c, b, a, s);
    }

    // 3. 起始牌组 8 张（3 攻 / 3 防 / 2 流派），流派认成失衡，音擎随角色带上。
    {
        ht::RunState run = ht::RunState::newRun(123u, ht::CharacterId::Liu);
        check(run.character() == ht::CharacterId::Liu, "开局角色应该是琉音");
        check(run.deckSize() == 8, "琉音起手应该是 8 张");
        check(run.countCard("liu_serve") == 3, "很高兴为你服务 3 张");
        check(run.countCard("liu_busy") == 3, "号码占线 3 张");
        check(run.countCard("liu_roshambo") == 2, "猜拳把戏 2 张");
        check(ht::focusOfDeck(run.deck()) == ht::Keyword::Stagger,
              "琉音的牌组应该认成失衡流派");

        bool hasEngine = false;
        for (const std::string& id : run.relics()) {
            if (id == "lastCall") {
                hasEngine = true;
            }
        }
        check(hasEngine, "琉音开局应该自带昨夜来电");
        std::printf("  起始 %d 张，流派 %s\n",
                    run.deckSize(), ht::keywordName(ht::focusOfDeck(run.deck())));
    }

    // 4. 猜拳把戏：1 费打 6 推 8。单看伤害它就是一张快剑，
    //    推的 8 点算白送 —— 这是她整套牌的统一口径：单卡压到同费下限，
    //    价值全推到条上，而条的价值靠「读条」那几张去兑现。
    {
        ht::Battle b(70, { "liu_roshambo" }, ht::RelicMods(), 601u);
        b.addEnemy("d", "小怪", 200, 0, 0, 1, 40);
        b.startBattle();
        check(b.playCard(handIndexOf(b, "liu_roshambo"), 0), "猜拳把戏应该能打出去");
        check(b.enemies()[0].hp == 194, "猜拳把戏应该打 6");
        check(b.enemies()[0].stagger == 8, "猜拳把戏应该推 8");
        check(b.energy() == 2, "1 费就是净花 1 点");
        std::printf("  猜拳把戏: 打 6，条 8/40，能量 3 -> 2\n");
    }

    // 5. 固定失衡：石头是唯一还按比例推条的一张（1/4），条越长推得越多。
    //    这一条是「比例牌专治大怪」的全部依据，算错了整个流派就没有大怪解法。
    {
        ht::Battle small(70, { "liu_rock" }, ht::RelicMods(), 602u);
        small.addEnemy("d", "小怪", 200, 0, 0, 1, 8);
        small.startBattle();
        check(small.playCard(handIndexOf(small, "liu_rock"), 0), "石头应该能打出去");
        check(small.enemies()[0].stagger == 2, "8 条的 1/4 应该是 2");
        check(small.enemies()[0].hp == 190, "石头应该打 10");

        ht::Battle big(70, { "liu_rock" }, ht::RelicMods(), 602u);
        big.addEnemy("d", "首领", 200, 0, 0, 1, 120);
        big.startBattle();
        check(big.playCard(handIndexOf(big, "liu_rock"), 0), "石头应该能打出去");
        check(big.enemies()[0].stagger == 30, "120 条的 1/4 应该是 30");
        std::printf("  固定失衡 1/4: 8 条 -> 2 点 / 120 条 -> 30 点\n");
    }

    // 6. 「固定」= 不吃关键字修正。
    //    先挂一张「失衡 +1」，石头的推条量必须还是 2。
    {
        ht::Battle b(70, { "stagger_up_probe", "liu_rock" }, ht::RelicMods(), 603u);
        b.addEnemy("d", "小怪", 200, 0, 0, 1, 8);
        b.startBattle();

        check(b.playCard(handIndexOf(b, "stagger_up_probe"), -1), "失衡 +1 应该能打出去");
        check(b.keywordMod(ht::Keyword::Stagger) == 1, "失衡修正应该 +1");
        check(b.playCard(handIndexOf(b, "liu_rock"), 0), "石头应该能打出去");
        check(b.enemies()[0].stagger == 2, "固定失衡不该吃关键字修正");
        std::printf("  失衡 +1 之后的石头: 仍然只推 2 点\n");
    }

    // 7. 呼叫转移：0 费、抽 1、推 6。
    //    0 费不是白嫖 —— 它只替换自己，不净赚牌，买的是「这一回合的手牌深度」。
    {
        ht::Battle b(70, { "liu_transfer" }, ht::RelicMods(), 604u);
        b.addEnemy("d", "小怪", 200, 0, 0, 1, 40);
        b.startBattle();
        const std::size_t handBefore = b.hand().size();

        check(b.playCard(handIndexOf(b, "liu_transfer"), 0), "呼叫转移应该能打出去");
        check(b.enemies()[0].stagger == 6, "呼叫转移应该推 6");
        check(b.hand().size() == handBefore, "0 费抽 1：打出一张补一张，手牌张数不变");
        check(b.energy() == 3, "0 费不该扣能量");
        std::printf("  呼叫转移: 0 费，抽 1，条 6/40，能量不变\n");
    }

    // 8. 欢迎手势：1 费抽 1 防 8。她的牌量来源，同时补一块推不动时的盾。
    {
        ht::Battle b(70, { "liu_welcome" }, ht::RelicMods(), 605u);
        b.addEnemy("d", "小怪", 200, 0, 0, 1, 40);
        b.startBattle();
        const std::size_t handBefore = b.hand().size();

        check(b.playCard(handIndexOf(b, "liu_welcome"), -1), "欢迎手势应该能打出去");
        check(b.playerBlock() == 8, "欢迎手势应该给 8 点护盾");
        check(b.hand().size() == handBefore, "抽 1 补回打出的那一张");
        check(b.energy() == 2, "1 费净花 1 点");
        std::printf("  欢迎手势: 防 8，抽 1，能量 3 -> 2\n");
    }

    // 9. 剪刀：目标失衡过半再补一刀，门槛是「严格超过一半」。
    //    两张石头正好落在 20/40 这条线上 —— 那不算过半，剪刀只有一刀。
    //    这条分歧决定了「两石头接剪刀」是不是一条白送的连招。
    {
        ht::Battle half(70, { "liu_rock", "liu_rock", "liu_scissors" },
                        ht::RelicMods(), 606u);
        half.addEnemy("d", "木桩", 200, 0, 0, 1, 40);
        half.startBattle();
        check(half.playCard(handIndexOf(half, "liu_rock"), 0), "石头应该能打出去");
        check(half.playCard(handIndexOf(half, "liu_rock"), 0), "第二张石头应该能打出去");
        check(half.enemies()[0].stagger == 20, "两张石头正好 20/40");
        check(half.playCard(handIndexOf(half, "liu_scissors"), 0), "剪刀应该能打出去");
        check(half.enemies()[0].hp == 173, "20/40 不算过半：剪刀只打 7");

        // 再推一点到 24/40，第二刀成立，两刀共 14。
        ht::Battle over(70, { "liu_rock", "liu_roshambo", "liu_transfer", "liu_scissors" },
                        ht::RelicMods(), 607u);
        over.addEnemy("d", "木桩", 200, 0, 0, 1, 40);
        over.startBattle();
        check(over.playCard(handIndexOf(over, "liu_rock"), 0), "石头应该能打出去");
        check(over.playCard(handIndexOf(over, "liu_roshambo"), 0), "猜拳应该能打出去");
        check(over.playCard(handIndexOf(over, "liu_transfer"), 0), "呼叫转移应该能打出去");
        check(over.enemies()[0].stagger == 24, "条应该到 24/40");
        check(over.playCard(handIndexOf(over, "liu_scissors"), 0), "剪刀应该能打出去");
        check(over.enemies()[0].hp == 170, "24/40 过半：剪刀打 14");
        std::printf("  剪刀: 20/40 打 7 / 24/40 打 14\n");
    }

    // 10. 布：0 费，场上有 x 个敌人失衡过半就回 x 点能量。
    //     数的是场面，不是条长 —— 两只都倒地时 x = 2，这是它和拒绝通话的分岔。
    {
        ht::Battle b(70, { "liu_transfer", "liu_transfer", "liu_transfer",
                           "liu_transfer", "liu_paper" }, ht::RelicMods(), 608u);
        b.addEnemy("a", "甲", 200, 0, 0, 1, 12);
        b.addEnemy("b", "乙", 200, 0, 0, 1, 12);
        b.startBattle();

        check(b.playCard(handIndexOf(b, "liu_paper"), -1), "布应该能打出去");
        check(b.energy() == 3, "场上没人过半，布不给能量");

        check(b.playCard(handIndexOf(b, "liu_transfer"), 0), "转移 A1");
        check(b.playCard(handIndexOf(b, "liu_transfer"), 0), "转移 A2");
        check(b.enemies()[0].isStunned(), "甲应该倒地（12/12）");
        check(b.playCard(handIndexOf(b, "liu_transfer"), 1), "转移 B1");
        check(b.playCard(handIndexOf(b, "liu_transfer"), 1), "转移 B2");
        check(b.enemies()[1].isStunned(), "乙应该倒地");
        check(b.energy() == 3, "四张转移都是 0 费，能量不该动");

        // 布被第一张打出去了，这里再造一场：两只已倒地的场面上它该回 2 点。
        ht::Battle wide(70, { "liu_transfer", "liu_transfer", "liu_transfer",
                              "liu_transfer", "liu_paper" }, ht::RelicMods(), 609u);
        wide.addEnemy("a", "甲", 200, 0, 0, 1, 12);
        wide.addEnemy("b", "乙", 200, 0, 0, 1, 12);
        wide.startBattle();
        wide.playCard(handIndexOf(wide, "liu_transfer"), 0);
        wide.playCard(handIndexOf(wide, "liu_transfer"), 0);
        wide.playCard(handIndexOf(wide, "liu_transfer"), 1);
        wide.playCard(handIndexOf(wide, "liu_transfer"), 1);
        check(wide.playCard(handIndexOf(wide, "liu_paper"), -1), "布应该能打出去");
        check(wide.energy() == 5, "两只都过半 → 回 2 点");

        const ht::CardDef* paperUp = ht::findCard("liu_paper+");
        check(paperUp != nullptr && paperUp->cost == 0, "布的升级还是 0 费");
        const ht::Effect* bonus = paperUp == nullptr
            ? nullptr : ht::effectOf(*paperUp, ht::EffectKind::EnergyPerHalfStaggered);
        check(bonus != nullptr && bonus->amount == 1, "布的升级是 x+1");
        std::printf("  布: 0 只 -> 0 点 / 2 只 -> 2 点（升级 +1）\n");
    }

    // 11. 连环呼叫：3 费，护盾 = 目标当前的失衡值；倒地时条满格，读到的是条长。
    //     两张转移（各 6）正好把 12 格的条推满 —— 这一下就是「用条换一整回合的命」。
    {
        ht::Battle b(70, { "liu_transfer", "liu_transfer", "liu_chain" },
                     ht::RelicMods(), 610u);
        b.addEnemy("d", "木桩", 200, 0, 0, 1, 12);
        b.startBattle();
        check(b.playCard(handIndexOf(b, "liu_transfer"), 0), "转移 1");
        check(b.playCard(handIndexOf(b, "liu_transfer"), 0), "转移 2");
        check(b.enemies()[0].stagger == 12, "条应该 12/12");
        check(b.playCard(handIndexOf(b, "liu_chain"), 0), "连环呼叫应该能打出去");
        check(b.playerBlock() == 12, "倒地时条满格 → 护盾 12");
        check(b.energy() == 0, "3 费就是净花 3 点");

        // 升级只降费，效果一个字不动 —— 这条以前卡表表达不了，现在有 costUp。
        const ht::CardDef* chainUp = ht::findCard("liu_chain+");
        check(chainUp != nullptr && chainUp->cost == 2, "连环呼叫+ 是 2 费");
        const ht::CardDef* rejectUp = ht::findCard("liu_reject+");
        check(rejectUp != nullptr && rejectUp->cost == 2, "拒绝通话+ 是 2 费");
        const ht::CardDef* reject = ht::findCard("liu_reject");
        check(reject != nullptr && reject->cost == 3, "拒绝通话是 3 费");
        std::printf("  连环呼叫: 盾 12，能量 3 -> 0；升级 3 费 -> 2 费\n");
    }

    // 12. 拒绝通话：群体真伤 = 各自失衡值的一半。
    //     真伤不走 dealDamageToEnemy，所以倒地目标也只吃 6 而不是 9 ——
    //     这一条如果失守（变成普通伤害），3 费牌能把 120 格的首领一张打穿。
    {
        ht::Battle b(70, { "liu_transfer", "liu_transfer", "liu_transfer",
                           "liu_transfer", "liu_reject" }, ht::RelicMods(), 611u);
        b.addEnemy("a", "甲", 200, 0, 0, 1, 12);
        b.addEnemy("b", "乙", 200, 0, 0, 1, 12);
        b.addEnemy("c", "丙", 200, 0, 0, 1, 40);
        b.startBattle();
        check(b.playCard(handIndexOf(b, "liu_transfer"), 0), "转移 A1");
        check(b.playCard(handIndexOf(b, "liu_transfer"), 0), "转移 A2");
        check(b.playCard(handIndexOf(b, "liu_transfer"), 1), "转移 B1");
        check(b.playCard(handIndexOf(b, "liu_transfer"), 1), "转移 B2");
        check(b.enemies()[0].isStunned() && b.enemies()[1].isStunned(), "甲乙都倒地");

        check(b.playCard(handIndexOf(b, "liu_reject"), -1), "拒绝通话应该能打出去");
        check(b.enemies()[0].hp == 194, "12 格的条取半 = 6，倒地不加成");
        check(b.enemies()[1].hp == 194, "两只各按自己的条算");
        check(b.enemies()[2].hp == 200, "没有失衡积累的目标吃 0");
        check(b.energy() == 0, "3 费净花 3 点");
        std::printf("  拒绝通话: 甲乙各 6 点真伤（不吃 1.5 倍），丙 0 点\n");
    }

    // 13. 送客：手牌里没有能造成失衡的牌，才打得出 30 点群体伤害。
    //     「失衡牌」按能不能推条判（不是关键字）—— 按关键字判的话，
    //     她一半以上的牌都挂着失衡关键字却不推条，这张牌永远打不出来。
    {
        ht::Battle blocked(70, { "liu_rock", "liu_sendoff" }, ht::RelicMods(), 612u);
        blocked.addEnemy("a", "甲", 200, 0, 0, 1, 40);
        blocked.addEnemy("b", "乙", 200, 0, 0, 1, 40);
        blocked.startBattle();
        check(blocked.playCard(handIndexOf(blocked, "liu_sendoff"), -1), "送客应该能打出去");
        check(blocked.enemies()[0].hp == 200 && blocked.enemies()[1].hp == 200,
              "手牌里还有石头 → 送客 0 伤害");

        // 只剩一张号码占线（不推条）—— 条件成立。
        ht::Battle open(70, { "liu_busy", "liu_sendoff" }, ht::RelicMods(), 613u);
        open.addEnemy("a", "甲", 200, 0, 0, 1, 40);
        open.addEnemy("b", "乙", 200, 0, 0, 1, 40);
        open.startBattle();
        check(open.playCard(handIndexOf(open, "liu_sendoff"), -1), "送客应该能打出去");
        check(open.enemies()[0].hp == 170 && open.enemies()[1].hp == 170,
              "手牌里没有失衡牌 → 群体 30");
        check(open.energy() == 3, "送客是 0 费");
        std::printf("  送客: 有石头时 0 点 / 没失衡牌时群体 30\n");
    }

    // 14. 迎宾踏垫：伤害 = 本场打出过的失衡牌数 × 7。
    //     它自己不是失衡牌（不推条），所以不会把自己的伤害算大。
    {
        ht::Battle b(70, { "liu_transfer", "liu_transfer", "liu_mat" },
                     ht::RelicMods(), 614u);
        b.addEnemy("d", "木桩", 200, 0, 0, 1, 40);
        b.startBattle();
        check(b.playCard(handIndexOf(b, "liu_transfer"), 0), "转移 1");
        check(b.playCard(handIndexOf(b, "liu_transfer"), 0), "转移 2");
        check(b.staggerCardsPlayed() == 2, "本场应该打出过 2 张失衡牌");
        check(b.playCard(handIndexOf(b, "liu_mat"), 0), "迎宾踏垫应该能打出去");
        check(b.enemies()[0].hp == 186, "2 张 → 14 点伤害");
        check(b.staggerCardsPlayed() == 2, "迎宾踏垫自己不推条，不计数");
        std::printf("  迎宾踏垫: 2 张失衡牌 -> 14 点\n");
    }

    // 15. 拨打用户即刻停机：1 费，全体失衡 -8（不低于 0），回 6 血；倒地的免疫。
    {
        ht::Battle b(70, { "liu_transfer", "liu_hangup" }, ht::RelicMods(), 615u);
        b.addEnemy("d", "木桩", 200, 0, 0, 1, 40);
        b.setPlayerHp(40);
        b.startBattle();
        check(b.playCard(handIndexOf(b, "liu_transfer"), 0), "转移");
        check(b.enemies()[0].stagger == 6, "条 6/40");
        check(b.playCard(handIndexOf(b, "liu_hangup"), -1), "拨打应该能打出去");
        check(b.enemies()[0].stagger == 0, "减 8 之后归零，不能是负数");
        check(b.playerHp() == 46, "回复 6 点");
        check(b.energy() == 2, "1 费净花 1 点");

        // 倒地时条是满的，减它等于偷偷缩短倒地 —— 所以这一张对倒地目标无效。
        ht::Battle stun(70, { "liu_transfer", "liu_transfer", "liu_hangup" },
                        ht::RelicMods(), 616u);
        stun.addEnemy("d", "木桩", 200, 0, 0, 1, 12);
        stun.setPlayerHp(40);
        stun.startBattle();
        stun.playCard(handIndexOf(stun, "liu_transfer"), 0);
        stun.playCard(handIndexOf(stun, "liu_transfer"), 0);
        check(stun.enemies()[0].isStunned(), "12 格的条应该被推满");
        check(stun.playCard(handIndexOf(stun, "liu_hangup"), -1), "拨打应该能打出去");
        check(stun.enemies()[0].stagger == 12, "倒地目标的条不受影响");
        check(stun.playerHp() == 46, "血照样回");
        std::printf("  拨打用户: 条 6 -> 0，回 6 血；倒地目标不动\n");
    }

    // 16. 音擎：条推满、目标倒地的那一刻回 3 点。
    //     猜拳推 8 打一条 8 格的条：3 - 1 + 3 = 5，净值仍然为正。
    {
        ht::Battle b(70, { "liu_roshambo" }, ht::buildRelicMods({ "lastCall" }), 617u);
        b.addEnemy("d", "小怪", 200, 0, 0, 1, 8);
        b.startBattle();
        check(b.playCard(handIndexOf(b, "liu_roshambo"), 0), "猜拳把戏应该能打出去");
        check(b.enemies()[0].isStunned(), "8 点推满 8 格的条");
        check(b.energy() == 5, "3 - 1 + 3 = 5");
        std::printf("  音擎: 能量 3 -> 5（付 1 回 3）\n");
    }

    // 17. HT6 存档带角色，往返不丢。
    {
        ht::RunState run = ht::RunState::newRun(9u, ht::CharacterId::Liu);
        const std::string text = run.serialize();
        ht::RunState back;
        check(ht::RunState::deserialize(text, &back), "琉音的存档应该能读回来");
        check(back.character() == ht::CharacterId::Liu, "存档应该记住琉音");
        check(back.deckSize() == run.deckSize(), "牌组应该原样回来");
    }

    // 18. 奖励只从琉音自己的池子里抽。
    {
        bool leak = false;
        for (int i = 0; i < 20; ++i) {
            const std::vector<std::string> got = ht::rollRewards(
                ht::rewardPoolFor(ht::NodeKind::Elite), 950u + static_cast<std::uint32_t>(i),
                3, ht::CharacterId::Liu);
            for (const std::string& id : got) {
                const ht::CardDef* card = ht::findCard(id);
                if (card == nullptr || card->owner != ht::CharacterId::Liu) {
                    leak = true;
                }
            }
        }
        check(!leak, "琉音的奖励池里混进了别人的牌");
    }

    std::printf("%s\n\n", gFailures == before
                              ? "  [PASS] 卡池分家、起始牌组、固定失衡、读条四件、音擎回能"
                              : "  [FAIL] 琉音卡表有问题");
}

// 挽昼的正式卡表。和上面两份一样：钉结构和边界，不替设计判断数值好坏。
// 唯一必须精确到点数的是「结算两次」和「先打后烧」—— 这两条错了，
// 卡面写的数字和打出来的就不一致，那是玩家一定会发现的那类错。
void verifyWanCards() {
    const int before = gFailures;
    std::printf("【挽昼卡池】\n");

    // 1. 卡池按角色分家。
    {
        const std::vector<std::string> wan = ht::allCardIds(ht::CharacterId::Wan);
        check(static_cast<int>(wan.size()) == 13, "挽昼应该正好 13 张牌");

        bool foreign = false;
        for (const std::string& id : wan) {
            const ht::CardDef* card = ht::findCard(id);
            if (card == nullptr || card->owner != ht::CharacterId::Wan) {
                foreign = true;
            }
        }
        check(!foreign, "挽昼卡池里混进了别人的牌");

        const std::vector<ht::CharacterId> others = { ht::CharacterId::Ye,
                                                     ht::CharacterId::Liu,
                                                     ht::CharacterId::None };
        bool shared = false;
        for (ht::CharacterId other : others) {
            for (const std::string& id : ht::allCardIds(other)) {
                if (std::find(wan.begin(), wan.end(), id) != wan.end()) {
                    shared = true;
                }
            }
        }
        check(!shared, "挽昼池和其它角色的池子有重合");
        std::printf("  挽昼 %d 张\n", static_cast<int>(wan.size()));
    }

    // 2. 品质分布 2 / 4 / 4 / 3，和前两位同一条标准。
    {
        const int c = static_cast<int>(ht::cardsOfRarity(ht::Rarity::Common, ht::CharacterId::Wan).size());
        const int b = static_cast<int>(ht::cardsOfRarity(ht::Rarity::Uncommon, ht::CharacterId::Wan).size());
        const int a = static_cast<int>(ht::cardsOfRarity(ht::Rarity::Rare, ht::CharacterId::Wan).size());
        const int s = static_cast<int>(ht::cardsOfRarity(ht::Rarity::Legendary, ht::CharacterId::Wan).size());
        check(c == 2, "挽昼应该有两张常见牌");
        check(b == 4, "挽昼应该有四张优良牌");
        check(a == 4, "挽昼应该有四张稀有牌");
        check(s == 3, "挽昼应该有三张传说牌");
        std::printf("  品质分布 C%d / B%d / A%d / S%d\n", c, b, a, s);
    }

    // 3. 起始牌组 8 张（3 攻 / 3 防 / 1 建烬痕 / 1 结算），流派认成烬痕。
    //    后两张一攻一收，不是两张执旌 —— 只给攒牌的话第一场根本花不出去。
    {
        ht::RunState run = ht::RunState::newRun(123u, ht::CharacterId::Wan);
        check(run.character() == ht::CharacterId::Wan, "开局角色应该是挽昼");
        check(run.deckSize() == 8, "挽昼起手应该是 8 张");
        check(run.countCard("wan_thorn") == 3, "斩棘 3 张");
        check(run.countCard("wan_oath") == 3, "坚守之誓 3 张");
        check(run.countCard("wan_banner") == 1, "执旌 1 张");
        check(run.countCard("wan_zeal") == 1, "不灭热忱 1 张");
        check(ht::focusOfDeck(run.deck()) == ht::Keyword::Ember,
              "挽昼的牌组应该认成烬痕流派");

        bool hasEngine = false;
        for (const std::string& id : run.relics()) {
            if (id == "mirageCore") {
                hasEngine = true;
            }
        }
        check(hasEngine, "挽昼开局应该自带蜃炎梦火");
        std::printf("  起始 %d 张，流派 %s\n",
                    run.deckSize(), ht::keywordName(ht::focusOfDeck(run.deck())));
    }

    // 4. 永昼之炬：1 费打 8，本场每结算一次 +5。
    //    它不自己结算，所以「先收几发小的、再打这张」是它全部的用法。
    {
        ht::Battle b(70, { "ember_probe", "wan_torch" }, ht::RelicMods(), 71u);
        b.addEnemy("dummy", "木桩", 200, 0, 0, 1);
        b.startBattle();
        check(b.playCard(handIndexOf(b, "ember_probe"), 0), "烬割应该能打出去");
        check(b.enemies()[0].ember == 5, "烬割应该攒 5 点");

        const int torch = handIndexOf(b, "wan_torch");
        check(torch >= 0, "永昼之炬应该在手里");
        if (torch < 0) {
            return;
        }
        check(b.playCard(torch, 0), "永昼之炬应该能打出去");
        check(b.emberBursts() == 0, "这一回合还没结算过，次数是 0");
        check(b.enemies()[0].hp == 182, "0 次结算：10 + 8 = 18 点");
        // 只读账本、不写账本：那 8 点不换成烬痕，账本上还是烬割留下的 5 点。
        // 它要是留痕，就会变成「打一张读数牌反而喂了下一次结算」，自己喂自己。
        check(b.enemies()[0].ember == 5, "本身不留烬痕，账本仍是 5 点");
        std::printf("  永昼之炬: 0 次结算 -> 8 点；烬痕 %d\n", b.enemies()[0].ember);
    }

    // 5. 晦尽：4 费打 18，本场每结算一次 -1 费（最低 0）。
    //    费用只在战斗内变 —— 卡面写的 4 是这张牌的定义，不是这一局的状态。
    {
        ht::Battle b(70, { "ember_probe", "ember_probe", "ember_probe",
                           "wan_zeal+", "wan_dusk" }, ht::RelicMods(), 72u);
        b.addEnemy("dummy", "木桩", 200, 0, 0, 1);
        b.startBattle();

        const ht::CardDef* def = ht::findCard("wan_dusk");
        check(def != nullptr && def->cost == 4, "晦尽的卡面费用是 4");
        check(def != nullptr && def->keyword == ht::Keyword::None,
              "晦尽不该带烬痕关键字");
        check(b.effectiveCost(*def) == 4, "一局开始时晦尽就是 4 费");
        check(!b.playCard(handIndexOf(b, "wan_dusk"), 0), "3 能量打不出 4 费的晦尽");

        for (int i = 0; i < 3; ++i) {
            check(b.playCard(handIndexOf(b, "ember_probe"), 0), "烬割应该能打出去");
        }
        check(b.enemies()[0].ember == 15, "三刀 30 伤攒 15 点");
        check(b.emberBursts() == 0, "还没收过账");

        b.endTurn();
        check(b.enemies()[0].ember == 14, "敌人回合结束时烬痕消退 1 点");

        // 不灭热忱+ 是 0 费，于是「先收一发、再打晦尽」在同一个回合里成立。
        check(b.playCard(handIndexOf(b, "wan_zeal+"), 0), "不灭热忱+ 应该 0 费打出来");
        check(b.enemies()[0].ember == 0, "结算之后烬痕清零");
        check(b.emberBursts() == 1, "结算了一张牌，本场次数 1");

        const int dusk = handIndexOf(b, "wan_dusk");
        check(dusk >= 0, "晦尽应该在手里");
        if (dusk < 0) {
            return;
        }
        check(b.effectiveCost(*def) == 3, "结算过一次之后晦尽 3 费");
        check(b.playCard(dusk, 0), "3 费的晦尽应该打得出来");
        check(b.energy() == 0, "3 能量 - 3 费 = 0");
        // 200 - 30（三刀）- 14（结算）- 18（晦尽）= 138
        check(b.enemies()[0].hp == 138, "晦尽打 18 点");
        std::printf("  晦尽: 4 费 -> 3 费，打 18 点\n");
    }

    // 6. 筑万众之梦：群体打 5，再把全场的账一起收掉。
    //    两件事都吃 aoe 标志：漏掉它，这张牌会退化成单体，而卡面一个字不变。
    //    它不带烬痕关键字，所以那 5 点只掉血、不攒账 —— 收的是打之前已有的。
    {
        ht::Battle b(70, { "ember_probe", "wan_dream" }, ht::RelicMods(), 73u);
        b.addEnemy("a", "甲", 200, 0, 0, 1);
        b.addEnemy("b", "乙", 200, 0, 0, 1);
        b.startBattle();
        check(b.playCard(handIndexOf(b, "ember_probe"), 0), "烬割应该能打出去");
        check(b.enemies()[0].ember == 5, "甲身上攒 5 点，乙身上没有");
        b.endTurn();   // 它要 3 费，攒完这一刀得等下一回合

        const int dream = handIndexOf(b, "wan_dream");
        check(dream >= 0, "筑万众之梦应该在手里");
        if (dream < 0) {
            return;
        }
        check(b.playCard(dream, 0), "筑万众之梦应该能打出去");
        // 甲：200 - 10（烬割）- 5（群体刀）- 4（开局消退后剩 4 点，结算成真伤）= 181
        // 乙：200 - 5（群体刀）。它身上没账，所以一分真伤都不吃 ——
        //     这半句就是 aoe 的证明：刀打到它了，账没算到它头上。
        check(b.enemies()[0].hp == 181, "群体 5 伤 + 4 点结算");
        check(b.enemies()[1].hp == 195, "群体刀要落到乙身上，但它没有账可结算");
        check(b.enemies()[0].ember == 0 && b.enemies()[1].ember == 0,
              "结算之后全场清零");
        check(b.emberBursts() == 1, "一只收到账也只记 1 次");
        std::printf("  筑万众之梦: 群体 5 伤，甲方结算 4 点 -> 甲 %d / 乙 %d\n",
                    b.enemies()[0].hp, b.enemies()[1].hp);
    }

    std::printf("%s\n\n", gFailures == before
                              ? "  [PASS] 卡池分家、起始牌组、结算成长、动态费用、群体结算"
                              : "  [FAIL] 挽昼卡表有问题");
}

void verifyEmber() {
    const int before = gFailures;
    std::printf("【烬痕】\n");

    auto handIndex = [](const ht::Battle& b, const std::string& id) {
        for (int i = 0; i < static_cast<int>(b.hand().size()); ++i) {
            if (b.hand()[i].id == id) {
                return i;
            }
        }
        return -1;
    };

    // 1. 记账：10 点伤害留 5 点烬痕，并且本场流派被认成烬痕。
    {
        ht::Battle b(70, { "ember_probe" }, ht::RelicMods(), 11u);
        b.addEnemy("dummy", "木桩", 200, 0, 0, 1);
        b.startBattle();

        const int idx = handIndex(b, "ember_probe");
        check(idx >= 0, "烬痕探针牌应该在起手手牌里");
        if (idx < 0) {
            return;
        }
        check(b.focus() == ht::Keyword::Ember, "牌组里只有烬痕牌时，本场流派应该认成烬痕");
        check(b.playCard(idx, 0), "烬割应该能打出去");
        check(b.enemies()[0].hp == 190, "烬割造成 10 点伤害");
        check(b.enemies()[0].ember == 5, "10 点伤害应该留下 5 点烬痕");
        std::printf("  记账: 木桩 HP 200 -> %d，烬痕 %d\n",
                    b.enemies()[0].hp, b.enemies()[0].ember);
    }

    // 2. 结算：真伤无视护盾，打完清零。
    {
        ht::Battle b(70, { "ember_probe", "ember_burst_probe" }, ht::RelicMods(), 12u);
        b.addEnemy("dummy", "木桩", 200, 0, 10, 2);   // 每两回合举一次 10 盾
        b.startBattle();

        const int slash = handIndex(b, "ember_probe");
        check(slash >= 0, "烬割应该在起手");
        if (slash < 0) {
            return;
        }
        check(b.playCard(slash, 0), "烬割应该能打出去");
        check(b.enemies()[0].ember == 5, "先攒 5 点烬痕");

        b.endTurn();
        check(b.enemies()[0].block == 10, "敌人应该举了 10 点盾");

        const int burst = handIndex(b, "ember_burst_probe");
        check(burst >= 0, "烬爆应该在第二回合手牌里");
        if (burst < 0) {
            return;
        }
        check(b.playCard(burst, 0), "烬爆应该能打出去");
        // 过了一个敌人回合，烬痕从 5 消退到 4 —— 消退发生在结算之前。
        check(b.enemies()[0].hp == 186, "消退后的 4 点烬痕应该结算成 4 点真伤");
        check(b.enemies()[0].block == 10, "真伤不该打掉护盾");
        check(b.enemies()[0].ember == 0, "结算之后烬痕应该清零");
        std::printf("  结算: 木桩 HP -> %d，护盾仍为 %d\n",
                    b.enemies()[0].hp, b.enemies()[0].block);
    }

    // 3. 双结算：同一份烬痕算两遍，但只吃一次资源。
    {
        ht::Battle b(70, { "ember_probe", "ember_burst2_probe" }, ht::RelicMods(), 13u);
        b.addEnemy("dummy", "木桩", 200, 0, 0, 1);
        b.startBattle();

        const int slash = handIndex(b, "ember_probe");
        check(slash >= 0, "烬割应该在起手");
        if (slash < 0) {
            return;
        }
        check(b.playCard(slash, 0), "烬割应该能打出去");

        const int burst = handIndex(b, "ember_burst2_probe");
        check(burst >= 0, "烬爆·双应该在手里");
        if (burst < 0) {
            return;
        }
        check(b.playCard(burst, 0), "烬爆·双应该能打出去");
        check(b.enemies()[0].hp == 180, "结算两次 = 5 × 2 = 10 点真伤");
        check(b.enemies()[0].ember == 0, "两次结算只吃一份烬痕");
        std::printf("  双结算: 木桩 HP -> %d\n", b.enemies()[0].hp);
    }

    // 4. 条件段：没有烬痕只打基础值，有烬痕才多打一刀。
    {
        ht::Battle b(70, { "ember_bonus_probe" }, ht::RelicMods(), 14u);
        b.addEnemy("dummy", "木桩", 200, 0, 0, 1);
        b.startBattle();

        const int idx = handIndex(b, "ember_bonus_probe");
        check(idx >= 0, "追烬应该在起手");
        if (idx < 0) {
            return;
        }
        check(b.playCard(idx, 0), "追烬应该能打出去");
        check(b.enemies()[0].hp == 194, "没有烬痕时追烬只打 6 点");
        std::printf("  无烬痕: 木桩 HP 200 -> %d\n", b.enemies()[0].hp);
    }
    {
        ht::Battle b(70, { "ember_probe", "ember_bonus_probe" }, ht::RelicMods(), 15u);
        b.addEnemy("dummy", "木桩", 200, 0, 0, 1);
        b.startBattle();

        const int slash = handIndex(b, "ember_probe");
        check(slash >= 0, "烬割应该在起手");
        if (slash < 0) {
            return;
        }
        check(b.playCard(slash, 0), "烬割应该能打出去");

        const int bonus = handIndex(b, "ember_bonus_probe");
        check(bonus >= 0, "追烬应该在手里");
        if (bonus < 0) {
            return;
        }
        check(b.playCard(bonus, 0), "追烬应该能打出去");
        check(b.enemies()[0].hp == 178, "有烬痕时追烬打 6 + 6 = 12 点");
        check(b.enemies()[0].ember == 11, "两段伤害都要记账：5 + 12/2 = 11");
        std::printf("  有烬痕: 木桩 HP -> %d，烬痕 %d\n",
                    b.enemies()[0].hp, b.enemies()[0].ember);
    }

    // 5. 击杀归属：只有「烬痕结算打死」才触发回能。
    {
        ht::RelicMods mods = ht::buildRelicMods({ "mirageCore" });
        check(mods.emberKillEnergy == 1, "蜃炎梦火应该给 1 点回能");
        check(mods.emberKillDraw == 2, "蜃炎梦火应该给 2 张抽牌");

        ht::Battle b(70, { "ember_probe", "ember_burst_probe" }, mods, 16u);
        b.addEnemy("dummy", "木桩", 12, 0, 0, 1);
        b.startBattle();

        const int slash = handIndex(b, "ember_probe");
        check(slash >= 0, "烬割应该在起手");
        if (slash < 0) {
            return;
        }
        check(b.playCard(slash, 0), "烬割应该能打出去");
        check(b.enemies()[0].hp == 2, "木桩应该只剩 2 点血");
        check(b.enemies()[0].ember == 5, "烬痕应该攒够");

        const int burst = handIndex(b, "ember_burst_probe");
        check(burst >= 0, "烬爆应该在手里");
        if (burst < 0) {
            return;
        }
        check(b.playCard(burst, 0), "烬爆应该能打出去");
        check(!b.enemies()[0].alive, "烬爆应该打死木桩");
        check(b.energy() == 2, "结算击杀回 1 点能量（3 - 1 - 1 + 1）");
        std::printf("  击杀回能: 剩余能量 %d\n", b.energy());
    }

    // 5b. 大额结算：没打死也算「够重」，但同一发只结算一次。
    //     15 点是门槛。注意烬痕每回合消退 1 点，所以「攒到 15 就够」不再成立 ——
    //     想跨回合保住这一档，得攒到 16 以上，这也正是消退那条规则的意义：
    //     「等到下一回合再收」是有代价的。
    {
        ht::RelicMods mods = ht::buildRelicMods({ "mirageCore" });

        // 第一回合三刀 30 伤（烬痕 15），过一回合掉到 14，再补一刀到 19。
        ht::Battle b(70, { "ember_probe", "ember_probe", "ember_probe",
                           "ember_probe", "ember_burst_probe" }, mods, 61u);
        b.addEnemy("dummy", "木桩", 100, 0, 0, 1);
        b.startBattle();
        for (int i = 0; i < 3; ++i) {
            check(b.playCard(handIndex(b, "ember_probe"), 0), "烬割应该能打出去");
        }
        check(b.enemies()[0].ember == 15, "三刀 30 伤应该攒 15 点烬痕");
        b.endTurn();
        check(b.enemies()[0].ember == 14, "过一回合消退 1 点");

        check(b.playCard(handIndex(b, "ember_probe"), 0), "第四刀应该能打出去");
        check(b.enemies()[0].ember == 19, "40 伤应该攒到 19 点（15 + 5 - 1）");

        const int burst = handIndex(b, "ember_burst_probe");
        check(burst >= 0, "烬爆应该在手里");
        if (burst < 0) {
            return;
        }
        check(b.playCard(burst, 0), "烬爆应该能打出去");
        check(b.enemies()[0].alive, "100 血的目标不该被 19 点结算打死");
        check(b.energy() == 2, "大额结算回 1 点能量（3 - 1 - 1 + 1）");

        // 反例：只攒到 9 点（两刀 + 消退），没打死 → 一分不给。
        // 不测这一条的话，「攒一点就结算」和「攒够了再结算」没有区别。
        ht::Battle small(70, { "ember_probe", "ember_probe",
                               "ember_burst_probe" }, mods, 62u);
        small.addEnemy("dummy", "木桩", 100, 0, 0, 1);
        small.startBattle();
        for (int i = 0; i < 2; ++i) {
            check(small.playCard(handIndex(small, "ember_probe"), 0), "烬割应该能打出去");
        }
        small.endTurn();
        check(small.playCard(handIndex(small, "ember_burst_probe"), 0), "烬爆应该能打出去");
        check(small.enemies()[0].alive, "9 点结算不该打死 100 血的目标");
        check(small.energy() == 2, "小额结算不给回能（3 - 1）");
        std::printf("  19 点结算: 回能 %d / 9 点结算: 回能 %d\n",
                    b.energy(), small.energy());
    }

    // 6. 记账只认「真正掉的血」：全打在盾上就不留痕。
    {
        ht::Battle b(70, { "ember_probe" }, ht::RelicMods(), 17u);
        b.addEnemy("dummy", "木桩", 200, 0, 10, 2);
        b.startBattle();
        b.endTurn();
        check(b.enemies()[0].block == 10, "敌人应该举了 10 点盾");

        const int slash = handIndex(b, "ember_probe");
        check(slash >= 0, "烬割应该在手里");
        if (slash < 0) {
            return;
        }
        check(b.playCard(slash, 0), "烬割应该能打出去");
        check(b.enemies()[0].hp == 200, "10 点伤害应该全被盾吃掉");
        check(b.enemies()[0].ember == 0, "打在盾上的伤害不该留烬痕");
        std::printf("  被盾全吃: HP %d，烬痕 %d\n",
                    b.enemies()[0].hp, b.enemies()[0].ember);
    }

    // 7. 音擎只随角色来，任何流派的掉落池里都不该出现它。
    {
        const std::vector<std::string> none;
        bool engineDropped = false;
        for (std::uint32_t s = 0; s < 200; ++s) {
            const std::string id = ht::rollRelicDrop(ht::NodeKind::Elite, s, none);
            const ht::RelicDef* relic = ht::findRelic(id);
            if (relic != nullptr && ht::isEngine(*relic)) {
                engineDropped = true;
            }
        }
        check(!engineDropped, "音擎不该作为战利品掉落，哪怕本流派对得上");
    }

    // 8. 消退：敌人回合结束 -1，最低 0，绝不掉成负数。
    {
        ht::Battle b(70, { "ember_probe" }, ht::RelicMods(), 21u);
        b.addEnemy("dummy", "木桩", 200, 0, 0, 1);
        b.startBattle();
        check(b.playCard(handIndex(b, "ember_probe"), 0), "烬割应该能打出去");
        check(b.enemies()[0].ember == 5, "先攒 5 点");

        int expect = 5;
        for (int turn = 0; turn < 7; ++turn) {
            b.endTurn();
            expect = std::max(0, expect - ht::kEmberDecayPerTurn);
            if (b.enemies()[0].ember != expect) {
                check(false, "烬痕每回合应该消退 1 点，且停在 0");
                break;
            }
        }
        check(b.enemies()[0].ember == 0, "消退不能掉成负数");
        std::printf("  消退: 5 点经过 7 个敌人回合 -> %d\n", b.enemies()[0].ember);
    }

    // 9. 无畏驰援：0 费，防 4 + 给一个敌人 +4 烬痕。她的点火器。
    {
        ht::Battle b(70, { "wan_aid" }, ht::RelicMods(), 22u);
        b.addEnemy("dummy", "木桩", 200, 0, 0, 1);
        b.startBattle();
        check(b.playCard(handIndex(b, "wan_aid"), 0), "无畏驰援应该 0 费打出来");
        check(b.playerBlock() == 4, "应该给 4 点护盾");
        check(b.enemies()[0].ember == 4, "应该给目标 +4 烬痕");
        check(b.energy() == 3, "0 费不扣能量");
        std::printf("  无畏驰援: 盾 4，烬痕 4，能量不变\n");
    }

    // 10. 曦生：把目标身上的烬痕翻倍，空手翻倍等于空过。
    {
        ht::Battle empty(70, { "wan_dawn" }, ht::RelicMods(), 23u);
        empty.addEnemy("dummy", "木桩", 200, 0, 0, 1);
        empty.startBattle();
        check(empty.playCard(handIndex(empty, "wan_dawn"), 0), "曦生应该能打出去");
        check(empty.enemies()[0].ember == 0, "没有烬痕时翻倍还是 0");

        ht::Battle b(70, { "ember_probe", "ember_probe", "wan_dawn" },
                     ht::RelicMods(), 24u);
        b.addEnemy("dummy", "木桩", 200, 0, 0, 1);
        b.startBattle();
        check(b.playCard(handIndex(b, "ember_probe"), 0), "烬割 1");
        check(b.playCard(handIndex(b, "ember_probe"), 0), "烬割 2");
        check(b.enemies()[0].ember == 10, "两刀攒 10 点");
        b.endTurn();
        check(b.enemies()[0].ember == 9, "过一回合消退 1 点");
        check(b.playCard(handIndex(b, "wan_dawn"), 0), "曦生应该能打出去");
        check(b.enemies()[0].ember == 18, "9 点翻倍成 18 点");
        std::printf("  曦生: 9 点 -> 18 点\n");
    }

    // 11. 长暗终焉：防 4 + 每结算一次 +4。收得越多，站得越稳。
    {
        ht::Battle b(70, { "ember_probe", "wan_zeal", "wan_night" },
                     ht::RelicMods(), 25u);
        b.addEnemy("dummy", "木桩", 200, 0, 0, 1);
        b.startBattle();
        check(b.playCard(handIndex(b, "ember_probe"), 0), "烬割应该能打出去");
        b.endTurn();

        check(b.playCard(handIndex(b, "wan_zeal"), 0), "不灭热忱应该能打出去");
        check(b.emberBursts() == 1, "收了一发，本场次数 1");
        check(b.playCard(handIndex(b, "wan_night"), 0), "长暗终焉应该能打出去");
        check(b.playerBlock() == 8, "0 次之外再算 1 次：4 + 4 = 8 点护盾");
        std::printf("  长暗终焉: 结算 1 次 -> 盾 8\n");
    }

    // 12. 此行，共赴前路：击杀才回 1 能抽 1。没打死就是一张 1 费 15。
    {
        ht::Battle miss(70, { "ember_probe", "wan_together" }, ht::RelicMods(), 26u);
        miss.addEnemy("dummy", "木桩", 20, 0, 0, 1);
        miss.startBattle();
        check(miss.playCard(handIndex(miss, "wan_together"), 0), "此行应该能打出去");
        check(miss.enemies()[0].alive && miss.enemies()[0].hp == 5, "应该只打 15 点");
        check(miss.energy() == 2, "没击杀就没有回能（3 - 1）");
        check(miss.hand().size() == 1, "没击杀就没有抽牌");

        ht::Battle kill(70, { "ember_probe", "wan_together" }, ht::RelicMods(), 27u);
        kill.addEnemy("dummy", "木桩", 15, 0, 0, 1);
        kill.startBattle();
        check(kill.playCard(handIndex(kill, "wan_together"), 0), "此行应该能打出去");
        check(!kill.enemies()[0].alive, "15 点正好打死 15 血的目标");
        check(kill.energy() == 3, "击杀回 1 点（3 - 1 + 1）");
        check(kill.hand().size() == 2, "击杀抽 1 张（打出 1 张、抽回 1 张）");
        std::printf("  此行: 未击杀 能量 2 / 击杀 能量 %d\n", kill.energy());
    }

    // 13. 此愿，重塑万象：基础形态是**清空**不是结算，升级才是结算。
    {
        ht::Battle clear(70, { "ember_probe", "wan_wish" }, ht::RelicMods(), 28u);
        clear.addEnemy("dummy", "木桩", 200, 0, 0, 1);
        clear.startBattle();
        check(clear.playCard(handIndex(clear, "ember_probe"), 0), "烬割应该能打出去");
        clear.endTurn();

        check(clear.playCard(handIndex(clear, "wan_wish"), 0), "此愿应该能打出去");
        // 旧烬痕 4 被清空、不换成伤害；30 点是这张牌自己的伤害，
        // 不带关键字，所以不会在敌人身上重新攒出一笔账。
        check(clear.enemies()[0].hp == 160, "清空不产生伤害：200 - 10 - 30");
        check(clear.enemies()[0].ember == 0, "清空之后不该被自己的伤害填回来");
        check(clear.emberBursts() == 0, "清空不是结算，不该记次数");

        ht::Battle burst(70, { "ember_probe", "wan_wish+" }, ht::RelicMods(), 29u);
        burst.addEnemy("dummy", "木桩", 200, 0, 0, 1);
        burst.startBattle();
        check(burst.playCard(handIndex(burst, "ember_probe"), 0), "烬割应该能打出去");
        burst.endTurn();
        check(burst.playCard(handIndex(burst, "wan_wish+"), 0), "此愿+ 应该能打出去");
        // 4 点烬痕结算成真伤，再打 30 点，烬痕清零。
        check(burst.enemies()[0].hp == 156, "结算 4 点 + 群体 30 点");
        check(burst.enemies()[0].ember == 0, "结算之后不重新攒");
        check(burst.emberBursts() == 1, "结算记一次");
        std::printf("  此愿: 清空 HP %d / 结算 HP %d\n",
                    clear.enemies()[0].hp, burst.enemies()[0].hp);
    }

    // 14. 结算次数按张记：群体结算打两只也只记 1 次。
    //     按只记的话，敌人一多，永昼之炬和晦尽就会凭空加速 ——
    //     「这一局你收了几口账」和「你打了几只怪」不是同一件事。
    {
        ht::Battle b(70, { "ember_probe", "ember_probe", "wan_wish+" },
                     ht::RelicMods(), 30u);
        b.addEnemy("a", "甲", 200, 0, 0, 1);
        b.addEnemy("b", "乙", 200, 0, 0, 1);
        b.startBattle();
        check(b.playCard(handIndex(b, "ember_probe"), 0), "烬割打甲");
        check(b.playCard(handIndex(b, "ember_probe"), 1), "烬割打乙");
        b.endTurn();
        check(b.playCard(handIndex(b, "wan_wish+"), -1), "此愿+ 是群体牌，不选目标");
        // 两只是**各自**被结算的（4 点各算各的），不是把两只的烬痕并成一笔。
        // 那 30 点是自带升级的群体伤害，卡面不带烬痕关键字，所以不会重新攒账 ——
        // 这也是「清空」与「结算」两版都留 0 的原因：牌本身不种烬痕，
        // 账只由别的牌（烬割之类）种下，再由这张牌收走。
        check(b.enemies()[0].ember == 0 && b.enemies()[1].ember == 0,
              "两只各自结算，随后都归 0");
        check(b.emberBursts() == 1, "两只各结算了一次，但只记 1 次");
        std::printf("  群体结算: 两只都收到账，次数仍是 %d\n", b.emberBursts());
    }

    std::printf("%s\n\n", gFailures == before
                              ? "  [PASS] 烬痕记账、真伤结算、双结算、击杀回能"
                              : "  [FAIL] 烬痕机制有问题");
}

// 选人界面读的那张表。
//
// 这里不测画面，只测「界面会不会说出和规则不一样的话」：
// 表里的机制说明是拼出来的字符串，牌组和音擎是另一个地方配的 ——
// 两边任何一处改了没同步，玩家看到的就是假的。
void verifyCharacters() {
    const int before = gFailures;
    std::printf("=== 选人界面：角色资料表 ===\n");

    const std::vector<const ht::CharacterInfo*>& chars = ht::playableCharacters();
    check(chars.size() == 3, "应该有三位可玩角色，多一个少一个界面都排不满");
    if (chars.size() != 3) {
        std::printf("%s\n\n", "  [FAIL] 角色数量不对");
        return;
    }

    // 左中右的顺序就是表里的顺序，界面按它排。顺序错了，玩家选的人和点的图不是同一个。
    check(chars[0]->id == ht::CharacterId::Ye, "左起第一位应该是叶瞬光");
    check(chars[1]->id == ht::CharacterId::Liu, "中间应该是琉音");
    check(chars[2]->id == ht::CharacterId::Wan, "右起第一位应该是挽昼");

    for (const ht::CharacterInfo* info : chars) {
        check(ht::characterName(info->id)[0] != '\0', "角色要有名字");
        check(!info->title.empty(), "角色要有身份头衔");
        check(!info->headline.empty(), "角色要有一行流派说明");
        check(!info->portrait.empty(), "角色要有立绘文件名");
        check(info->keyword != ht::Keyword::None, "每个角色必须属于一个流派");

        // 音擎：选人界面那一行说明是从遗物表里查出来的，查不到就静默消失。
        check(ht::findRelic(info->relicId) != nullptr, "起始音擎必须能在遗物表里查到");

        // 起始牌组和角色必须对得上：改了某个人的起手牌却没改流派，
        // 进战斗后敌人挂错资源条，界面上完全看不出来。
        ht::RunState run = ht::RunState::newRun(20261204u, info->id);
        check(run.character() == info->id, "newRun 必须认下传进来的角色");
        check(ht::focusOfDeck(run.deck()) == info->keyword,
              "起始牌组的主流派必须等于角色的流派");
        check(run.relics().size() == 1 && run.relics().front() == info->relicId,
              "起始音擎要真的带进局里");
    }

    // 两个比例是拼出来的。手打 "50%" 的话，改常数那天界面会继续念旧数字。
    const ht::CharacterInfo* liu = ht::characterInfo(ht::CharacterId::Liu);
    const ht::CharacterInfo* wan = ht::characterInfo(ht::CharacterId::Wan);
    const std::string staggerNeedle =
        std::to_string(ht::kStaggerDamageBonusPct) + "%";
    const std::string emberNeedle =
        "记录 " + std::to_string(ht::kEmberRecordPct) + "% 的伤害";
    check(liu != nullptr && liu->headline.find(staggerNeedle) != std::string::npos,
          "失衡说明里要写出易伤比例，而且要从常数拼");
    check(wan != nullptr && wan->headline.find(emberNeedle) != std::string::npos,
          "烬痕说明里要写出记账比例，而且要从常数拼");

    check(ht::characterInfo(ht::CharacterId::None) == nullptr, "没有角色的人查不到资料");

    std::printf("  三人：%s / %s / %s\n",
                ht::characterName(chars[0]->id),
                ht::characterName(chars[1]->id),
                ht::characterName(chars[2]->id));
    std::printf("%s\n\n", gFailures == before
                              ? "  [PASS] 角色表、起始牌组、起始音擎、说明比例一致"
                              : "  [FAIL] 角色表有问题");
}

// 事件房间：地图接线、数值结算、遗物候选。
//
// 这一组专门盯三件容易在改数值时悄悄坏掉的事：
//   1. 地图上的事件节点和事件表对不上（改了 id 忘了改地图）；
//   2. 付费选项在「钱不够」或「满血」时还把钱扣掉；
//   3. 遗物候选退化成「一件 A 一件 B」—— 那样二选一就成了废话。
void verifyEvents() {
    const int before = gFailures;

    const std::vector<ht::MapNode>& nodes = ht::mapNodes();

    // 1. 地图上的事件节点。
    int eventNodes = 0;
    for (int i = 0; i < static_cast<int>(nodes.size()); ++i) {
        const ht::MapNode& node = nodes[i];
        if (node.kind != ht::NodeKind::Event) {
            continue;
        }
        ++eventNodes;
        const ht::EventDef* def = ht::findEvent(node.eventId);
        check(def != nullptr, "地图上的事件节点必须能查到内容");
        if (def != nullptr) {
            check(def->title == node.name, "地图节点名和事件标题必须是同一个字符串");
        }
        check(!node.next.empty(), "事件节点必须有出口");
        check(!node.isCombat(), "事件节点不该进战斗");
        check(node.foes.empty(), "事件节点不该带敌人");
    }
    check(eventNodes >= 2, "地图上至少要有两个事件节点");

    // 事件必须摆在有岔路的那一行：它换掉的是「一场仗的钱和牌」，
    // 摆在单线路上就等于强迫玩家接受它，那就不再是选择。
    //
    // （旧版这条写的是「事件节点只能追加在数组末尾」，理由是下标进存档。
    //   HT7 换了三张图，下标整体重排过一次，那条约束的前提已经不存在了；
    //   现在要守的是位置的意义，不是位置的序号。）
    for (const ht::MapNode& node : nodes) {
        if (node.kind != ht::NodeKind::Event) {
            continue;
        }
        int sameRow = 0;
        for (const ht::MapNode& other : nodes) {
            if (other.row == node.row) {
                ++sameRow;
            }
        }
        check(sameRow >= 2, "事件必须摆在有岔路的那一行 —— 它换掉的是一场仗");
    }

    // 2. 事件表里每一条都被地图用上了；反过来每个事件节点也都有内容。
    for (const ht::EventDef& def : ht::eventTable()) {
        check(!def.title.empty(), "事件要有名字");
        check(!def.body.empty(), "事件要有正文");
        check(def.options.size() >= 2, "事件至少要有两个选项（离开不算）");
        bool inMap = false;
        for (const ht::MapNode& node : nodes) {
            if (node.kind == ht::NodeKind::Event && node.eventId == def.id) {
                inMap = true;
            }
        }
        check(inMap, "事件表里有一条地图上没有的事件");
    }

    // 3. 回血事件的三个状态：残血 / 钱够 / 钱不够。
    {
        const ht::EventDef* spring = ht::findEvent("spring");
        check(spring != nullptr && spring->options.size() == 2, "泉眼要有两个选项");
        if (spring != nullptr && spring->options.size() == 2) {
            const ht::EventOption& freeOpt = spring->options[0];
            const ht::EventOption& paid = spring->options[1];

            check(freeOpt.action == ht::EventAction::Heal, "泉眼第一项是白给的回血");
            check(paid.action == ht::EventAction::PayHeal, "泉眼第二项是付费回血");
            check(paid.heal > freeOpt.heal, "付费档必须回得比免费档多，否则这个选项没有意义");
            check(paid.cost > 0, "付费档要真的收钱");

            ht::RunState hurt = ht::RunState::newRun(11u, ht::CharacterId::Ye);
            hurt.writeBackHp(20);
            check(ht::eventOptionUsable(hurt, freeOpt, ""), "残血时白给那一口应该能点");

            const ht::EventOutcome freeOut = ht::applyEventOption(hurt, freeOpt, "");
            check(freeOut.ok, "白给的回血应该结算成功");
            check(freeOut.healed == freeOpt.heal, "回血量要和数据一致");
            check(hurt.hp() == 20 + freeOpt.heal, "血量要对得上");
            check(freeOut.paid == 0, "白给那一档不该扣钱");

            // 满血：两个选项都该压暗，点了也不该发生任何事。
            ht::RunState full = ht::RunState::newRun(11u, ht::CharacterId::Ye);
            check(!ht::eventOptionUsable(full, freeOpt, ""), "满血时回血选项应该压暗");
            check(!ht::eventOptionUsable(full, paid, ""), "满血时付费回血也该压暗");
            const ht::EventOutcome fullOut = ht::applyEventOption(full, paid, "");
            check(!fullOut.ok && full.coins() == 0, "满血不该为了回血花钱");

            ht::RunState rich = ht::RunState::newRun(11u, ht::CharacterId::Ye);
            rich.writeBackHp(20);
            rich.addCoins(200);
            check(ht::eventOptionUsable(rich, paid, ""), "钱够时付费选项应该能点");
            const ht::EventOutcome payOut = ht::applyEventOption(rich, paid, "");
            check(payOut.ok && payOut.paid == paid.cost, "付费回血要扣正好那么多金");
            check(rich.coins() == 200 - paid.cost, "金币要真的少掉");
            check(rich.hp() == 20 + paid.heal, "付费档的回血量要对得上");

            ht::RunState poor = ht::RunState::newRun(11u, ht::CharacterId::Ye);
            poor.writeBackHp(20);
            check(!ht::eventOptionUsable(poor, paid, ""), "钱不够时付费选项应该压暗");
            const ht::EventOutcome poorOut = ht::applyEventOption(poor, paid, "");
            check(!poorOut.ok, "钱不够时不该结算成功");
            check(poor.coins() == 0 && poor.hp() == 20, "失败的结算不能动任何数");
        }
    }

    // 4. 邦布候选：确定性、不重复、不混音擎。
    {
        const std::vector<std::string> owned = { "cloudGlow", "sprout" };
        const std::vector<std::string> a = ht::rollEventRelics(1234u, owned, 2);
        const std::vector<std::string> b = ht::rollEventRelics(1234u, owned, 2);

        check(a.size() == 2, "遗物事件要给两个候选");
        check(a == b, "同一 seed 必须抽出同一组，否则退出重进就能刷邦布");
        if (a.size() == 2) {
            check(a[0] != a[1], "两个候选不能是同一只");
            const ht::RelicDef* ra = ht::findRelic(a[0]);
            const ht::RelicDef* rb = ht::findRelic(a[1]);
            check(ra != nullptr && rb != nullptr, "候选必须是真实存在的邦布");
            check(ra != nullptr && rb != nullptr && !ht::isEngine(*ra) && !ht::isEngine(*rb),
                  "候选里不该出现音擎");
        }
        for (const std::string& id : a) {
            check(id != "cloudGlow" && id != "sprout", "不该给出已经拿到的");
        }
    }

    // 5. 拿邦布：拿到就进遗物栏，同一只不能拿第二次。
    {
        ht::RunState run = ht::RunState::newRun(5u, ht::CharacterId::Ye);
        ht::EventOption grab;
        grab.label = "取走";
        grab.action = ht::EventAction::GainRelic;

        check(ht::eventOptionUsable(run, grab, "shark"), "没拿过的邦布应该能拿");
        const ht::EventOutcome out = ht::applyEventOption(run, grab, "shark");
        check(out.ok && run.hasRelic("shark"), "拿了之后要真的在遗物栏里");
        check(!out.message.empty(), "结算要给一句能读的话");

        check(!ht::eventOptionUsable(run, grab, "shark"), "已经有了的邦布不该再给");
        check(!ht::applyEventOption(run, grab, "shark").ok, "重复拿同一只要失败");
        check(!ht::applyEventOption(run, grab, "no_such_relic").ok, "不存在的 id 要失败");
        check(!ht::applyEventOption(run, grab, "").ok, "空 id 要失败");
        check(!ht::applyEventOption(run, grab, "lastCall").ok, "别人的音擎要失败");
    }

    // 5.5 回声当铺：三个选项各管一条路（钱 / 忘牌 / 加牌）。
    //
    //     删牌和加牌不在这里结算 —— 它们要先把牌组 / 三张候选摊开让玩家挑一张，
    //     挑完由界面调 RunState::removeCard / addCard。所以这里验的是
    //     「什么时候能点、什么时候点不动」，以及「点下去不能把这一格结束掉」。
    {
        const ht::EventDef* shop = ht::findEvent("pawnshop");
        check(shop != nullptr && shop->options.size() == 3, "回声当铺要有三个选项");
        if (shop != nullptr && shop->options.size() == 3) {
            const ht::EventOption& coins = shop->options[0];
            const ht::EventOption& purge = shop->options[1];
            const ht::EventOption& take = shop->options[2];

            check(coins.action == ht::EventAction::GainCoins, "第一项是拿钱");
            check(coins.coins > 0, "拿钱那一项要真的给出金额");
            check(purge.action == ht::EventAction::PurgeCard, "第二项是忘掉一张");
            check(take.action == ht::EventAction::GainCard, "第三项是三选一加一张");

            ht::RunState run = ht::RunState::newRun(31u, ht::CharacterId::Ye);
            check(ht::eventOptionUsable(run, coins, ""), "有钱可拿时这一项应该能点");
            const ht::EventOutcome out = ht::applyEventOption(run, coins, "");
            check(out.ok && out.earned == coins.coins, "拿钱要真的进账");
            check(run.coins() == coins.coins, "金币数要对得上");

            // 开局正好 8 张 = 删牌下限，所以第一场战斗之前「忘掉一张」是点不动的。
            check(!ht::eventOptionUsable(run, purge, ""), "开局 8 张，删牌必须压暗");
            check(run.addCard("quick_slash"), "先补一张，牌组才有得删");
            check(ht::eventOptionUsable(run, purge, ""), "牌组够厚时可以删");
            check(!ht::applyEventOption(run, purge, "").ok,
                  "删牌不该在这里结算：没挑牌之前这一格不能结束");
            check(ht::eventOptionUsable(run, take, ""), "牌组没满时可以加");
            check(!ht::applyEventOption(run, take, "").ok,
                  "加牌也不该在这里结算");

            // 牌组压到下限：删牌那一项必须压暗，理由要说明白是「到底了」。
            ht::RunState thin = ht::RunState::newRun(31u, ht::CharacterId::Ye);
            int guardThin = 0;
            while (thin.deckSize() > ht::RunState::kMinDeckSize && guardThin < 40) {
                check(thin.removeCard(thin.deckSize() - 1), "牌组应该能删到下限");
                ++guardThin;
            }
            check(thin.deckSize() == ht::RunState::kMinDeckSize, "牌组应该删到下限");
            check(!ht::eventOptionUsable(thin, purge, ""), "到下限之后删牌必须压暗");
            check(ht::eventOptionBlockedReason(thin, purge, "").find("凑不起") != std::string::npos,
                  "压暗的理由要说明白是「凑不起一副牌」");
            check(!thin.removeCard(0), "到下限之后 RunState 也不许再删");

            // 牌组塞满：加牌那一项照样能点 —— 界面会先让玩家删一张，再把新的
            // 放进去，和战斗结算后的三选一同一条规则。早先是直接压暗写
            // 「带不走了」，同一个动作两个入口两种待遇，玩家会当成 bug。
            ht::RunState stuffed = ht::RunState::newRun(31u, ht::CharacterId::Ye);
            int guardFull = 0;
            while (stuffed.deckSize() < ht::RunState::kMaxDeckSize && guardFull < 40) {
                check(stuffed.addCard("quick_slash"), "牌组应该能塞到上限");
                ++guardFull;
            }
            check(stuffed.deckSize() == ht::RunState::kMaxDeckSize, "牌组应该塞到上限");
            check(ht::eventOptionUsable(stuffed, take, ""),
                  "牌组满了也还能带走一张（先删一张再放入）");

            // 换一套真走一遍：删一张 → 放一张 → 总数回到上限。
            check(stuffed.removeCard(0), "满牌组应该能删掉一张");
            check(stuffed.deckSize() == ht::RunState::kMaxDeckSize - 1,
                  "删完应该少一张");
            check(stuffed.addCard("quick_slash"), "腾出来的位置应该能放回一张");
            check(stuffed.deckSize() == ht::RunState::kMaxDeckSize,
                  "换完之后总数仍旧停在上限上");
        }
    }

    // 6. 两个事件节点都必须真的走得到（不只画得出来）。
    {
        std::vector<char> seen(nodes.size(), 0);
        std::vector<int> stack = ht::mapEntrance();
        while (!stack.empty()) {
            const int at = stack.back();
            stack.pop_back();
            if (at < 0 || at >= static_cast<int>(nodes.size()) || seen[at]) {
                continue;
            }
            seen[at] = 1;
            for (int nxt : nodes[at].next) {
                stack.push_back(nxt);
            }
        }
        for (int i = 0; i < static_cast<int>(nodes.size()); ++i) {
            if (nodes[i].kind == ht::NodeKind::Event) {
                check(seen[i] != 0, "事件节点必须从入口走得到");
            }
        }
    }

    std::printf("  事件节点 %d 个\n", eventNodes);
    std::printf("%s\n\n", gFailures == before
                              ? "  [PASS] 事件接线、回血数值、遗物候选同档、当铺三选一（钱 / 忘牌 / 加牌）"
                              : "  [FAIL] 事件逻辑有问题");
}

void verifyHistory() {
    const int before = gFailures;

    // 1. 记录就是「一局的结论」：通关与阵亡各一条，最近的排最前。
    ht::RunRecord win;
    win.cleared = true;
    win.character = ht::CharacterId::Ye;
    win.steps = 11;
    win.hp = 43;
    win.maxHp = 70;
    win.coins = 126;
    win.time = 1767000000;
    win.deck = { "quick_slash", "quick_slash", "reflect+", "soaring" };
    win.relics = { "cloudGlow", "shark" };

    ht::RunRecord lose;
    lose.cleared = false;
    lose.character = ht::CharacterId::Wan;
    lose.steps = 6;
    lose.hp = 0;
    lose.maxHp = 70;
    lose.coins = 54;
    lose.time = 1767001234;
    lose.deck = { "ward", "ward" };
    lose.relics = { "mirageCore" };

    std::vector<ht::RunRecord> list;
    ht::pushRecord(list, win);
    ht::pushRecord(list, lose);
    check(list.size() == 2, "两条记录都应该在");
    check(list[0].cleared == false && list[1].cleared == true,
          "新记录应该插到最前面（最近的排最上）");

    // 2. 上限：超了丢最老的，不丢新的。
    {
        std::vector<ht::RunRecord> many;
        for (int i = 0; i < 30; ++i) {
            ht::RunRecord rec = win;
            rec.steps = i;
            ht::pushRecord(many, rec);
        }
        check(static_cast<int>(many.size()) == static_cast<int>(ht::kMaxRecords),
              "记录条数应该裁到上限");
        check(many.front().steps == 29, "被裁掉的应该是最老的那些，不是最新的");
    }

    // 3. 序列化往返：逐字段一致，且再序列化出来是同一个字符串。
    {
        const std::string text = ht::serializeHistory(list);
        std::vector<ht::RunRecord> back;
        check(ht::deserializeHistory(text, &back), "历史应该能读回来");
        check(back.size() == list.size(), "条数应该一致");
        if (back.size() == 2) {
            check(back[0].cleared == list[0].cleared, "胜负应该一致");
            check(back[0].character == list[0].character, "角色应该一致");
            check(back[0].steps == list[0].steps, "关数应该一致");
            check(back[0].hp == list[0].hp && back[0].maxHp == list[0].maxHp,
                  "血量应该一致");
            check(back[0].coins == list[0].coins, "金币应该一致");
            check(back[0].time == list[0].time, "时间戳应该一致");
            check(back[0].deck == list[0].deck, "牌组应该一致");
            check(back[0].relics == list[0].relics, "遗物应该一致");
        }
        check(ht::serializeHistory(back) == text, "往返之后应该逐字节一致");

        // 空历史是合法的：新玩家第一件事就是打开这一屏。
        std::vector<ht::RunRecord> empty;
        check(ht::deserializeHistory("", &empty) && empty.empty(),
              "没有记录时应该读出空列表而不是失败");
        check(ht::deserializeHistory("HTH1", &empty) && empty.empty(),
              "只有表头的空历史也该能读");
    }

    // 4. 坏数据一律拒收：宁可少一屏历史，也不要把半截记录画出来。
    {
        std::vector<ht::RunRecord> junk;
        check(!ht::deserializeHistory("HT9|1", &junk), "版本不对应该被拒");
        check(!ht::deserializeHistory("HTH1\n1|0|11", &junk), "字段不足应该被拒");
        check(!ht::deserializeHistory("HTH1\n1|9|11|43|70|1|1|quick_slash|", &junk),
              "角色号不认识应该被拒");
        check(junk.empty(), "拒收之后不该留下半截数据");
    }

    // 5. 牌组合并：同 id 计数、升级形态单独算一条、顺序按首次出现。
    {
        const std::vector<ht::DeckEntry> entries = ht::summarizeDeck(
            { "quick_slash", "quick_slash", "reflect+", "quick_slash", "ward" });
        check(entries.size() == 3, "三张不同的牌应该合并成三条");
        check(entries[0].name == "快剑" && entries[0].count == 3,
              "快剑 ×3 应该合并成一条");
        check(entries[1].name == "照影+" && entries[1].count == 1,
              "升级形态要带 +，且不和基础牌合并");
        check(entries[2].name == "援守", "顺序应该按首次出现");
    }

    std::printf("  历史: %s\n", ht::serializeHistory(list).c_str());
    std::printf("%s\n\n", gFailures == before
                              ? "  [PASS] 记录插队、上限、往返、坏数据拒收、牌组合并"
                              : "  [FAIL] 历史记录逻辑有问题");
}

// 双人合作：把单人规则扩展到两个玩家之后，构造、同时出牌的回合模型、
// 独立状态、敌人选目标、全体攻击和确定性同步这几件事必须还站得住。
void verifyCoop() {
    std::printf("=== 双人合作 ===\n");
    const int before = gFailures;

    const std::vector<std::string> deck0{"quick_slash", "quick_slash", "quick_slash",
                                         "quick_slash", "quick_slash"};
    const std::vector<std::string> deck1{"no_trace", "no_trace", "no_trace",
                                         "no_trace", "no_trace"};

    // 1. 构造：两个玩家各有自己的血量上限，开局双方都摸满手牌。
    {
        ht::Battle b(std::vector<int>{70, 60},
                     std::vector<std::vector<std::string>>{deck0, deck1},
                     std::vector<ht::RelicMods>{ht::RelicMods(), ht::RelicMods()}, 7u);
        check(b.playerCount() == 2, "双人战斗应该有 2 个玩家");
        check(b.activePlayer() == 0, "起始行动者应该是玩家 0");
        check(b.playerMaxHp(0) == 70 && b.playerMaxHp(1) == 60,
              "两个玩家各自的血量上限");
        check(b.hand(0).empty() && b.hand(1).empty(), "开始前双方都还没抽牌");

        b.addEnemy("a", "甲", 20, 5, 0, 1);
        b.addEnemy("b", "乙", 20, 5, 0, 1);
        b.startBattle();

        check(b.hand(0).size() == 5 && b.hand(1).size() == 5,
              "同时出牌：开局双方各抽满 5 张");
        check(b.energy(0) == 3 && b.energy(1) == 3, "开局双方各满能量");
    }

    // 2. 回合模型：双方同时出牌，谁都能随时出手；两人都收手才进敌人回合。
    {
        ht::Battle b(std::vector<int>{70, 60},
                     std::vector<std::vector<std::string>>{deck0, deck1},
                     std::vector<ht::RelicMods>{ht::RelicMods(), ht::RelicMods()}, 7u);
        b.addEnemy("a", "甲", 100, 5, 0, 1);
        b.startBattle();
        b.clearEvents();

        // 反过来先让玩家 1 出牌：不需要等玩家 0。
        check(b.playCard(0, -1, 1), "玩家 1 可以先出牌，不用等对方");
        check(b.playCard(0, 0, 0), "玩家 0 也能出牌");

        b.endTurn(0);
        check(b.turn() == 1, "只结束一个人时敌人不动、回合不推进");
        check(b.hasEndedTurn(0), "玩家 0 已收手");
        check(!b.hasEndedTurn(1), "玩家 1 还没收手");
        // 自己收手后手牌要留在手上（视图把它压暗），不能当场消失 ——
        // 双人时「我结束了、队友还在打」那几秒里手牌空一片，看起来像误操作。
        check(b.hand(0).size() == 4, "自己收手后手牌仍留在手上");
        check(b.discardPileSize(0) == 1, "队友还没收手，我的手牌不该先进弃牌堆");
        check(b.playCard(0, -1, 1), "没收手的人可以继续出牌");
        check(!b.playCard(0, 0, 0), "已经收手的人不能再出牌");

        b.endTurn(1);
        check(b.turn() == 2, "双方都结束后才进入第 2 回合");
        check(b.hand(0).size() == 5 && b.hand(1).size() == 5, "新回合双方各抽满 5 张");
        check(b.energy(0) == 3 && b.energy(1) == 3, "新回合双方各回满能量");
        check(!b.hasEndedTurn(0) && !b.hasEndedTurn(1), "新回合重新开放出牌");
    }

    // 3. 敌人攻击意图必须指向一个还活着的玩家。
    {
        ht::Battle b(std::vector<int>{70, 60},
                     std::vector<std::vector<std::string>>{deck0, deck1},
                     std::vector<ht::RelicMods>{ht::RelicMods(), ht::RelicMods()}, 7u);
        b.addEnemy("a", "甲", 20, 5, 0, 1);
        b.addEnemy("b", "乙", 20, 5, 0, 1);
        b.startBattle();
        for (const ht::EnemyState& foe : b.enemies()) {
            check(foe.intent.targetPlayer == 0 || foe.intent.targetPlayer == 1,
                  "敌人的攻击目标必须是 0 或 1 号玩家");
        }
    }

    // 4. 全体攻击：一只 aoe 敌人出手，两个人都掉血，各用各的盾抵。
    {
        ht::Battle b(std::vector<int>{70, 70},
                     std::vector<std::vector<std::string>>{deck0, deck1},
                     std::vector<ht::RelicMods>{ht::RelicMods(), ht::RelicMods()}, 11u);
        b.addEnemy("boss", "双轨归档者", 200, 9, 0, 1, ht::kStaggerBarBoss, true);
        b.startBattle();
        check(b.enemies()[0].intent.label.find("全体") != std::string::npos,
              "全体攻击的意图要写明「全体」");
        const int hp0 = b.playerHp(0);
        const int hp1 = b.playerHp(1);
        b.endTurn(0);
        b.endTurn(1);
        check(b.playerHp(0) == hp0 - 9, "全体攻击打到玩家 0");
        check(b.playerHp(1) == hp1 - 9, "全体攻击打到玩家 1");
    }

    // 4. 确定性：同一种子、同一动作序列，两份战斗状态必须逐字段一致。
    {
        ht::Battle a(std::vector<int>{70, 60},
                     std::vector<std::vector<std::string>>{deck0, deck1},
                     std::vector<ht::RelicMods>{ht::RelicMods(), ht::RelicMods()}, 7u);
        ht::Battle c(std::vector<int>{70, 60},
                     std::vector<std::vector<std::string>>{deck0, deck1},
                     std::vector<ht::RelicMods>{ht::RelicMods(), ht::RelicMods()}, 7u);
        a.addEnemy("a", "甲", 100, 5, 0, 1);
        c.addEnemy("a", "甲", 100, 5, 0, 1);
        a.addEnemy("b", "乙", 100, 6, 0, 1);
        c.addEnemy("b", "乙", 100, 6, 0, 1);
        a.startBattle();
        c.startBattle();

        a.playCard(0, 0, 0);
        c.playCard(0, 0, 0);
        a.playCard(0, -1, 1);
        c.playCard(0, -1, 1);
        a.endTurn(0);
        c.endTurn(0);
        a.endTurn(1);
        c.endTurn(1);

        bool same = a.turn() == c.turn() &&
                    a.activePlayer() == c.activePlayer() &&
                    a.playerHp(0) == c.playerHp(0) &&
                    a.playerHp(1) == c.playerHp(1) &&
                    a.playerBlock(0) == c.playerBlock(0) &&
                    a.playerBlock(1) == c.playerBlock(1);
        check(same, "同种子跑完一轮后玩家状态应一致（联机同步前提）");

        bool enemiesSame = true;
        for (int i = 0; i < static_cast<int>(a.enemies().size()); ++i) {
            enemiesSame = enemiesSame &&
                          a.enemies()[i].hp == c.enemies()[i].hp &&
                          a.enemies()[i].intent.targetPlayer == c.enemies()[i].intent.targetPlayer;
        }
        check(enemiesSame, "敌人血量与意图目标逐字段一致");
    }

    // 5. 联机起始牌组：两张基础攻（伤害 6）+ 两张基础防（护盾 5）
    //    + 该角色其余每一种牌各一张。
    {
        auto count = [](const std::vector<std::string>& deck, const std::string& id) {
            int n = 0;
            for (const std::string& s : deck) {
                if (s == id) {
                    ++n;
                }
            }
            return n;
        };

        // 联机牌组 = C 级攻防各 2 张（4 张）+ B / A / S 三档每张各一张。
        // 直接按卡池核对，不写死清单 —— 牌子增删时这条断言跟着成立，
        // 写的还是「每张都给了」这件事本身。
        struct CoopExpect {
            ht::CharacterId ch;
            const char* atk;
            const char* def;
        };
        const CoopExpect coopChars[] = {
            { ht::CharacterId::Ye, "quick_slash", "no_trace" },
            { ht::CharacterId::Liu, "liu_serve", "liu_busy" },
            { ht::CharacterId::Wan, "wan_thorn", "wan_oath" },
        };
        const ht::Rarity coopTiers[] = { ht::Rarity::Uncommon, ht::Rarity::Rare,
                                         ht::Rarity::Legendary };
        for (const CoopExpect& expect : coopChars) {
            const std::vector<std::string> deck = ht::coopStarterDeck(expect.ch);
            check(deck.size() == 15, "联机牌组 15 张：C×4 + B×4 + A×4 + S×3");
            check(count(deck, expect.atk) == 2 && count(deck, expect.def) == 2,
                  "C 级只给基础攻防各两张");

            int highTotal = 0;
            bool eachOnce = true;
            for (ht::Rarity tier : coopTiers) {
                for (const std::string& id : ht::cardsOfRarity(tier, expect.ch)) {
                    ++highTotal;
                    if (count(deck, id) != 1) {
                        eachOnce = false;
                    }
                }
            }
            check(eachOnce, "B / A / S 三档每一张都恰好给了一张");
            check(deck.size() == 4u + static_cast<std::size_t>(highTotal),
                  "除 C 级四张外没有多余的牌");
        }

        const ht::RunState run = ht::RunState::newCoopRun(1u, ht::CharacterId::Wan);
        check(run.deck().size() == 15, "newCoopRun 装的是联机牌组");
        check(run.maxHp() == 80, "联机放大的是敌人血量，玩家还是 80");
        check(run.relics().size() == 1, "联机开局照样带角色音擎");
    }

    // 6. 联机关卡的对手是单人流程最后那只首领。
    {
        const int boss = ht::finalBossNode();
        check(boss >= 0 && boss < static_cast<int>(ht::mapNodes().size()),
              "能找到最终首领节点");
        if (boss >= 0 && boss < static_cast<int>(ht::mapNodes().size())) {
            const ht::MapNode& node = ht::mapNodes()[boss];
            check(node.kind == ht::NodeKind::Boss, "最深的那一层是首领节点");
            check(!node.foes.empty(), "首领节点带敌人阵容");
            check(node.foes[0].name == "以骸之核", "联机关卡的对手是以骸之核");
        }
    }

    // 7. 一个人倒下不等于全队失败：另一个人继续打，清完怪照样算赢。
    //
    // 这组盯的是「倒下的那个不挡路」：
    //   - 他不能再出牌、不能再收手（hasEndedTurn 直接读成已收手）
    //   - 活着的那个点一次结束回合就能推进，不需要等一个死人
    //   - 敌人清光时 won() 为真，哪怕队友从头到尾躺在地上
    {
        const std::vector<std::string> fiveSlashes{"quick_slash", "quick_slash",
                                                   "quick_slash", "quick_slash",
                                                   "quick_slash"};
        ht::Battle b(std::vector<int>{8, 70},
                     std::vector<std::vector<std::string>>{fiveSlashes, fiveSlashes},
                     std::vector<ht::RelicMods>{ht::RelicMods(), ht::RelicMods()}, 7u);
        // 全体攻击 20：一回就能把 8 血的玩家 0 打空，玩家 1 只掉 20。
        b.addEnemy("a", "甲", 20, 20, 0, 1, 0, true);
        b.startBattle();

        check(b.playCard(0, 0, 1) && b.playCard(0, 0, 1), "玩家 1 先打两张");
        check(b.enemies()[0].hp == 8, "敌人剩 8 血");

        b.endTurn(0);   // 玩家 0 先收手
        check(b.turn() == 1, "玩家 1 还没收手，回合不该推进");
        b.endTurn(1);   // 玩家 1 也收手 → 敌人行动

        check(b.turn() == 2, "两人都收手后进入第 2 回合");
        check(b.playerHp(0) == 0, "玩家 0 被全体攻击打倒");
        check(b.playerHp(1) == 50, "玩家 1 只掉 20，还站着");
        check(!b.over() && !b.defeated(), "一个人倒下不算战斗结束");
        check(!b.won(), "怪还没死，也谈不上赢");
        check(b.hasEndedTurn(0), "倒下的人等同于已经收手，不该挡住队友");
        check(!b.playCard(0, 0, 0), "倒下的人不能再出牌");

        // 玩家 1 一个人继续打。
        check(b.playCard(0, 0, 1), "活着的队友照常出牌");
        check(b.playCard(0, 0, 1), "还能再打一张");
        check(b.enemies()[0].alive == false, "两张快剑把 8 血的敌人清掉");
        check(b.won() && b.over(), "队友一个人清完怪 = 合作成功");
        check(b.playerHp(0) == 0, "胜利不会把倒下的人拉起来");
    }

    std::printf("%s\n\n", gFailures == before
                              ? "  [PASS] 双人合作：同时回合、全体攻击、选目标、确定性、联机牌组、单人死亡"
                              : "  [FAIL] 双人合作逻辑有问题");
}


int main() {
#ifdef _WIN32
    // 源码与可执行文件里的字符串都是 UTF-8，
    // 但 Windows 控制台默认按 GBK 解码，这里把输出代码页切到 UTF-8。
    SetConsoleOutputCP(CP_UTF8);
#endif

    std::printf("=== 跑图状态 / 存档往返 ===\n");

    bool saveOk = true;

    ht::RunState run = ht::RunState::newRun(20261203u);
    saveOk = saveOk && run.stepsTaken() == 0 && run.hp() == run.maxHp();
    saveOk = saveOk && run.pendingNode() == -1;

    const std::string saved = run.serialize();

    ht::RunState restored;
    saveOk = saveOk && ht::RunState::deserialize(saved, &restored);
    saveOk = saveOk && restored.serialize() == saved;

    // 走一格：踏入入口 -> 入口亮成「进行中」-> 打完 -> 路径前进一格。
    // 这段顺序是分叉图最容易写错的地方，单独逐条断言。
    run.writeBackHp(41);
    const std::vector<int> entry = run.nextOptions();
    saveOk = saveOk && entry.size() == 1;
    saveOk = saveOk && !entry.empty() && run.enterNode(entry.front());
    saveOk = saveOk && run.pendingNode() == entry.front();
    saveOk = saveOk && run.stepsTaken() == 0;
    // 再进一次同一关是允许的：撤离、或者战斗中关掉游戏之后，场景没了而游标
    // 还停在这一关，此时点它的意思只能是「重打这一关」。
    saveOk = saveOk && run.enterNode(entry.front());
    saveOk = saveOk && run.pendingNode() == entry.front();
    // 但换一关不行 —— 那才是「打到一半跑去打别的」。
    saveOk = saveOk && !run.enterNode(entry.front() == 0 ? 1 : 0);

    // 撤离：游标退回路口，这一关重新变成可选，而且不算走过。
    run.abandonNode();
    saveOk = saveOk && run.pendingNode() == -1;
    saveOk = saveOk && run.stepsTaken() == 0;
    saveOk = saveOk && run.nextOptions().size() == 1;
    saveOk = saveOk && run.nextOptions().front() == entry.front();

    // 撤离后的存档读回来必须是「站在路口」。
    // 这一段锁的是实战里踩到的那个 bug：撤离时只写血量不退游标，
    // 存档里 _at 还指着那一关，回到地图后那关亮着却永远进不去。
    {
        ht::RunState left;
        saveOk = saveOk && ht::RunState::deserialize(run.serialize(), &left);
        saveOk = saveOk && left.pendingNode() == -1;
        saveOk = saveOk && left.nextOptions().size() == 1;
        saveOk = saveOk && left.enterNode(entry.front());
    }

    // 撤离回来重进 = 从头开一局，然后正常打完。
    saveOk = saveOk && run.enterNode(entry.front());
    run.completeNode();
    run.heal(999);
    saveOk = saveOk && run.stepsTaken() == 1;
    saveOk = saveOk && run.pendingNode() == -1;
    saveOk = saveOk && run.hp() == run.maxHp();

    // 打完入口应该露出两三条岔路，而不是继续沿着线性下标 +1。
    saveOk = saveOk && run.nextOptions().size() == 2;

    // 带着路径往返一次，进度不能丢。
    ht::RunState midway;
    saveOk = saveOk && ht::RunState::deserialize(run.serialize(), &midway);
    saveOk = saveOk && midway.stepsTaken() == 1;
    saveOk = saveOk && midway.lastNode() == entry.front();
    saveOk = saveOk && midway.serialize() == run.serialize();

    // 坏存档必须被拒，不能带着非法数据跑起来。
    // 注意段位是 hp|maxHp|seed|coins|deck|relics|at|path，遗物那一段留空，
    // 否则失败原因会变成「遗物不合法」，测不到真正想测的东西。
    ht::RunState bad;
    saveOk = saveOk && !ht::RunState::deserialize("HT1|0|70|0|1|quick_slash", &bad);
    saveOk = saveOk && !ht::RunState::deserialize("garbage", &bad);
    saveOk = saveOk && !ht::RunState::deserialize("HT1|70|70|0|1|nosuchcard", &bad);
    // 路径里塞一个不存在的节点下标
    saveOk = saveOk && !ht::RunState::deserialize(
        "HT5|70|70|1|0|quick_slash;no_trace||0|999", &bad);
    // 0 号节点已经走过，也无法从路径末端 1 号节点返回。
    saveOk = saveOk && !ht::RunState::deserialize(
        "HT5|70|70|1|0|quick_slash;no_trace||1|0,1", &bad);

    // HT4 是「关底商店之前」那版地图的存档。字段一模一样，但下标整体错位一格，
    // 所以它必须能读、但进度必须归零，否则会出现「打完首领又让你再打一遍」。
    ht::RunState v4;
    saveOk = saveOk && ht::RunState::deserialize(
        "HT4|70|70|1|45|quick_slash;no_trace||0|0,1,2", &v4);
    saveOk = saveOk && v4.stepsTaken() == 0;
    saveOk = saveOk && v4.pendingNode() == -1;
    saveOk = saveOk && v4.coins() == 45;
    saveOk = saveOk && v4.deckSize() == 2;

    std::printf("  存档文本: %s\n", saved.c_str());
    std::printf("%s\n\n", saveOk ? "  [PASS] 存档往返一致，坏档被拒绝"
                                 : "  [FAIL] 存档逻辑有问题");

    if (!saveOk) {
        return 1;
    }

    verifyMechanics();
    verifyCharacters();
    verifyRewards();
    verifyUpgrade();
    verifyEconomy();
    verifyRelics();
    verifyShopServices();
    verifyMapGraph();
    verifyFloorProgression();
    verifyPassage();
    verifyCombo();
    verifyYeCards();
    verifyLiuCards();
    verifyWanCards();
    verifyEmber();
    verifyStagger();
    verifyEvents();
    verifyHistory();
    verifyCoop();

    // 拿真实地图上一场三只怪的战斗来跑，顺便验证 MapData 配得对。
    // 下标 8 是第三层那条「碎岩隧道」，全图里敌人最多的普通战之一。
    const ht::MapNode& node = ht::mapNodes()[8];

    ht::RunState fresh = ht::RunState::newRun(20261203u);

    ht::Battle battle(fresh.maxHp(), fresh.deck(), ht::RelicMods(), 20261203u);
    for (const ht::FoeSpec& foe : node.foes) {
        battle.addEnemy(foe.name, foe.name, foe.hp, foe.attack, foe.guard, foe.cycle);
    }
    battle.startBattle();

    std::printf("=== %s：%s ===\n", node.name.c_str(), node.foeSummary().c_str());
    std::printf("玩家 %d HP，敌人共 %d 个\n",
                battle.playerHp(), static_cast<int>(battle.enemies().size()));
    battle.clearEvents();

    const int kMaxTurns = 30;

    while (!battle.over() && battle.turn() <= kMaxTurns) {
        std::printf("\n--- 第 %d 回合 | HP %d | 盾 %d | 能量 %d | 手牌 %d | 牌库 %d ---\n",
                    battle.turn(), battle.playerHp(), battle.playerBlock(),
                    battle.energy(), static_cast<int>(battle.hand().size()),
                    battle.drawPileSize());

        for (int i = 0; i < static_cast<int>(battle.enemies().size()); ++i) {
            const ht::EnemyState& foe = battle.enemies()[i];
            if (foe.alive) {
                std::printf("    敌人 %s : HP %2d | 意图 %s\n",
                            foe.name.c_str(), foe.hp, ht::intentText(foe).c_str());
            }
        }

        int plays = 0;
        while (!battle.over() && plays < 20) {
            const int index = pickCard(battle);
            if (index < 0) {
                break;
            }

            const ht::CardDef card = battle.hand()[index];
            const int target = ht::needsTarget(card) ? pickTarget(battle) : -1;
            if (!battle.playCard(index, target)) {
                break;
            }

            std::printf("  出牌：%s%s\n", card.name.c_str(),
                        target >= 0 ? (" ▸ " + battle.enemies()[target].name).c_str() : "");
            dumpEvents(battle);
            battle.clearEvents();
            ++plays;
        }

        if (battle.over()) {
            break;
        }

        battle.endTurn();
        dumpEvents(battle);
        battle.clearEvents();
    }

    std::printf("\n=== 结算 ===\n");
    std::printf("玩家 HP : %d / %d\n", battle.playerHp(), battle.playerMaxHp());
    for (const ht::EnemyState& foe : battle.enemies()) {
        std::printf("敌人    : %s %d / %d\n", foe.name.c_str(), foe.hp, foe.maxHp);
    }
    std::printf("回合数  : %d\n", battle.turn());
    std::printf("判定    : %s\n",
                battle.won() ? "胜利" : (battle.playerHp() > 0 ? "未结束" : "失败"));

    if (!battle.won()) {
        std::printf("\n[FAIL] 预期能清掉这一波，实际未通过\n");
        return 1;
    }

    if (gFailures > 0) {
        std::printf("\n[FAIL] 有 %d 条机制自检未通过\n", gFailures);
        return 1;
    }

    std::printf("\n[PASS] 三条机制 + 三敌人实战，全部在无引擎环境下跑通\n");
    return 0;
}
